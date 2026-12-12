// End-to-end check: two isolated Qt processes, the real Go binary, a loopback-only upstream.
const fs = require('node:fs/promises');
const http = require('node:http');
const path = require('node:path');
const os = require('node:os');
const assert = require('node:assert/strict');
const {spawn, execFileSync} = require('node:child_process');
const {session, delay} = require('./session.cjs');

(async () => {
  const service = path.resolve(__dirname, '../../server/dist/radar-server.exe');
  const dir = await fs.mkdtemp(path.join(os.tmpdir(), 'radar-e2e-'));
  let lists = 0, reads = 0, unexpected = 0;
  const source = http.createServer((req, res) => {
    const url = new URL(req.url, 'http://127.0.0.1');
    let data;
    if (req.method !== 'GET' || req.headers['x-api-key'] !== 'fixture-admin') {
      unexpected++; res.writeHead(403); res.end(); return;
    }
    if (url.pathname === '/api/v1/admin/accounts') {
      lists++;
      data = {total:3, items:['prolite','chatgpt_pro','team'].map((plan_type,i)=>({
        id:i+1, name:['North','Studio','Lab'][i], platform:'openai', type:'oauth', status:'active',
        credentials:{plan_type,subscription_expires_at:'2027-01-01T08:43:16Z',access_token:'hidden-upstream-token'},
        extra:{privacy_mode:i!==0?'training_off':'',codex_reset_credit_snapshot:{available_count:1,credits:[{expires_at:'2027-01-16T05:51:24Z'}]}}, concurrency:15, current_concurrency:6
      }))};
    } else if (/^\/api\/v1\/admin\/accounts\/[123]\/usage$/.test(url.pathname)) {
      reads++;
      data = {five_hour:{utilization:4,remaining_seconds:1234,window_stats:{requests:17,tokens:23178,cost:0.812}},
        seven_day:{utilization:lists,remaining_seconds:602000,window_stats:{requests:234,tokens:16500000,cost:18.6006,user_cost:18.6}}};
    } else { unexpected++; res.writeHead(404); res.end(); return; }
    res.end(JSON.stringify({code:0,data}));
  });
  await new Promise(resolve=>source.listen(0,'127.0.0.1',resolve));
  const env = {...process.env, RADAR_LISTEN:'127.0.0.1:0',RADAR_DATA_DIR:dir,
    SUB2API_URL:'http://127.0.0.1:'+source.address().port,SUB2API_ADMIN_KEY:'fixture-admin',RADAR_INTERVAL:'5s'};
  const viewer = (...args) => execFileSync(service,['viewer',...args],{env,windowsHide:true,encoding:'utf8'});
  const clients = [];
  let child;
  try {
    const passwords = ['1,2,3','2'].map((scope,i)=>viewer('add','reader'+i,scope).trim().split(' ').at(-1));
    child = spawn(service,[],{env,windowsHide:true});
    let logs='';
    child.stderr.on('data',b=>{logs+=b;});
    for(let i=0;i<100 && !/127\.0\.0\.1:(\d+)/.test(logs);i++) await delay(50);
    const server = 'http://'+logs.match(/127\.0\.0\.1:\d+/)[0];
    for(let i=0;i<2;i++) {
      const app=await session('Qt',{label:'viewer',exe:process.env.RADAR_QT_EXE,settings:{demo:false,showConcurrency:true}});
      clients.push(app);
      const login=await app.request('login',{server,username:'reader'+i,password:passwords[i]});
      assert(login.ok,login.error);
      const snapshot=await app.request('snapshot');
      assert.deepEqual(snapshot.quotas.map(a=>a.id),i===0?[1,2,3]:[2]);
      assert.equal(snapshot.quotas[0].seven.stats.tokens,16500000);
      assert(!JSON.stringify(snapshot).includes('hidden-upstream-token'));
      await app.request('show',{surface:'detail'});
    }
    const first=clients[0];
    await delay(100);
    const shot=await first.request('capture',{surface:'detail',name:'viewer.png'});
    const out=path.resolve(__dirname,'../artifacts/screenshots');
    await fs.mkdir(out,{recursive:true});
    await fs.copyFile(shot,path.join(out,'radar-server-detail.png'));
    await first.request('settings',{patch:{selectedIds:[1,3]}});
    await first.request('show',{surface:'settings'});
    await first.native({action:'tab',index:4});
    await first.request('hide',{surface:'settings'});
    assert.equal(lists,1);
    assert.equal(reads,3);
    console.log('PASS two Qt viewers, independent scopes, three usage reads, no collection on login / detail / selection');
    const waitFor = async predicate => {
      for(let i=0;i<80;i++){if(await predicate())return;await delay(120);}
      throw Error('Timed out waiting for server update');
    };
    await waitFor(async()=> (await first.request('snapshot')).quotas[0].seven.used===2);
    const [a,b] = await Promise.all(clients.map(c=>c.request('snapshot')));
    assert.equal(a.lastRefresh,b.lastRefresh);
    assert.deepEqual(a.quotas.map(q=>q.id),[1,3]);
    assert.equal(b.quotas[0].seven.used,2);
    assert.equal(reads,6);
    viewer('remove','reader1');
    await waitFor(async()=> (await clients[1].request('snapshot')).connection.status==='error');
    assert.equal((await clients[1].request('snapshot')).quotas.length,0);
    assert.equal(unexpected,0);
    console.log('PASS scheduled changes delivered to both viewers, revocation clears data; no upstream mutations');
  } finally {
    await Promise.allSettled(clients.map(app=>app.stop()));
    if(child && child.exitCode===null)child.kill();
    source.closeAllConnections();
    source.close();
  }
})().catch(e=>{console.error(e);process.exitCode=1;});

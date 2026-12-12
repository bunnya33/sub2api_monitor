// Local application IPC and HTTP fixtures only. Never calls the quota reset endpoint.
const fs = require('node:fs/promises');
const path = require('node:path');
const os = require('node:os');
const http = require('node:http');
const assert = require('node:assert/strict');
const { spawn } = require('node:child_process');
const delay = ms => new Promise(resolve => setTimeout(resolve, ms));

(async () => {
  const root = path.resolve(__dirname, '..');
  const executable = process.env.RADAR_QT_EXE || path.join(root, 'build/Release/sub2api_radar_qt.exe');
  const directory = await fs.mkdtemp(path.join(os.tmpdir(), 'radar-qt-smoke-'));
  await fs.writeFile(path.join(directory, 'settings.json'), JSON.stringify({ settings: {demo:true,autoStart:false,fadeInactive:false,autoRefresh:false},paletteVersion:2,layoutVersion:3 }));
  let sequence = 0, output = '', resetRequests = 0;
  const child = spawn(executable, [], { cwd: path.dirname(executable), windowsHide: true, env: {...process.env, RADAR_DATA_DIR:directory, RADAR_TEST_MODE:'1'} });
  child.stdout.on('data', b => { output += b; }); child.stderr.on('data', b => { output += b; });
  const exit = new Promise(resolve => child.once('exit', resolve));
  const server = http.createServer(async (request, response) => {
    const url = new URL(request.url, 'http://127.0.0.1'); let data;
    if (url.pathname.includes('reset-quota')) { resetRequests++; response.writeHead(500); response.end(); return; }
    if (url.pathname.endsWith('/viewer/login')) data={role:'viewer',token:'native-fixture-token'};
    else if (url.pathname.endsWith('/viewer/snapshot')) {
      if (url.searchParams.get('after')) return; // Isolated long poll, cancelled by logout.
      assert.equal(request.headers.authorization, 'Bearer native-fixture-token');
      data={revision:'one',intervalSeconds:60,updatedAt:1780000000000,accounts:Array.from({length:4},(_,i)=>({
        id:i+1,name:'Fixture '+(i+1),platform:'openai',type:'oauth',status:'active',plan_type:i<2?'team':'plus',
        concurrency:10,current_concurrency:i===0?1:0,five_hour:{utilization:i===0?4:0},seven_day:{utilization:15},
        resetCredits:{available:0}
      }))};
    } else if (url.pathname.endsWith('/viewer/logout')) data={ok:true};
    else { response.writeHead(404); response.end('{}'); return; }
    response.setHeader('Content-Type','application/json');response.end(JSON.stringify(data));
  });
  await new Promise(resolve => server.listen(0,'127.0.0.1',resolve));
  async function request(action, args={}) {
    const id = `${++sequence}`;
    await fs.writeFile(path.join(directory,'request.tmp'),JSON.stringify({id,action,...args}));
    for(let attempt=0;;attempt++) {
      try { await fs.rename(path.join(directory,'request.tmp'),path.join(directory,'request.json'));break; }
      catch(error) { if(!['EPERM','EBUSY','EACCES'].includes(error.code)||attempt>=40)throw error;await delay(25); }
    }
    const deadline=Date.now()+20000;
    while(Date.now()<deadline) {
      if (child.exitCode!==null) throw new Error(`Application exited: ${child.exitCode}\n${output}`);
      try { const result=JSON.parse(await fs.readFile(path.join(directory,'response.json'),'utf8'));if(result.id===id){assert.equal(result.ok,true,result.error);return result.value;} }catch(error){if(!['ENOENT','EBUSY','EPERM','EACCES'].includes(error.code)&&!(error instanceof SyntaxError))throw error;}
      await delay(60);
    }
    throw new Error(`Timed out: ${action}\n${output}`);
  }
  const native = args=>request('native',{args});
  const settings = async patch=>assert.equal((await request('settings',{patch})).ok,true);
  async function inspect(){await delay(160);return native({action:'inspect'});}
  function separate(a,b){return a.x+a.width<=b.x||b.x+b.width<=a.x||a.y+a.height<=b.y||b.y+b.height<=a.y;}
  try {
    let state=await request('snapshot'); assert.equal(state.quotas.length,2);
    let windows=await inspect();assert.equal(windows.floating.visible,true);assert.equal(windows.floating.topmost,true);
    const scale=windows.floating.dpi/96;
    await settings({barWidth:31,nameWidth:17,concurrencyWidth:30,showConcurrency:true});
    windows=await inspect();assert.equal(windows.floating.width,Math.round(141*scale));
    await settings({aggregateAccounts:true}); windows=await inspect();assert.equal(windows.floating.height,Math.round(36*scale));
    console.log('PASS floating size, names, merged pool and concurrency layout');

    await request('show',{surface:'detail'}); windows=await inspect();assert.equal(windows.detail.visible,true);assert.equal(windows.detail.topmost,true);assert(separate(windows.floating,windows.detail));
    const foreground=windows.foreground;
    for (const surface of ['floating','detail']) {
      await native({action:'demote',surface});
      const deadline = Date.now()+2000;
      do {
        windows = await inspect();
        assert.equal(windows.foreground,foreground);
      } while (!windows[surface].topmost && Date.now()<deadline);
      assert.equal(windows[surface].topmost,true, surface+' did not recover topmost');
    }
    assert.equal(windows.foreground,foreground);
    await native({action:'place',x:40000,y:40000,edge:'right'});windows=await inspect();assert(separate(windows.floating,windows.detail));
    console.log('PASS detail avoids floating at screen corner; both recover topmost without activation');

    await settings({showConcurrency:false,barWidth:1,nameWidth:1,topWidth:1,sideWidth:1,concurrencyWidth:1});
    await settings({topWidth:160});await native({action:'place',x:200,y:40000,edge:'bottom'});windows=await inspect();assert.equal(windows.floating.width,Math.round(160*scale));assert.equal(windows.floating.height,Math.round(32*scale));
    for(let i=0;i<3;i++){await request('show',{surface:'settings'});windows=await inspect();assert(windows.settings.visible);await request('hide',{surface:'settings'});}
    await request('show',{surface:'about'});windows=await inspect();assert(windows.about.visible);await request('hide',{surface:'about'});
    console.log('PASS positive pixel widths, dock dimensions, repeated settings and about windows');

    for(let i=0;i<3;i++){
      await native({action:'menu'});windows=await inspect();assert(windows.menu);assert.deepEqual(windows.menuItems.map(m=>m.label),['隐藏浮球','设置','','检查更新…','关于 Sub2API Radar','','退出']);
      await native({action:'closeMenu'});windows=await inspect();assert.equal(windows.menu,false);
    }
    console.log('PASS repeatable native tray menus with current labels/order and dismissal');

    const login=await request('login',{server:`http://127.0.0.1:${server.address().port}`,username:'fixture',password:'fixture-only'});assert.equal(login.ok,true,login.error);
    await settings({selectedIds:[1,2,3,4],aggregateAccounts:true});state=await request('snapshot');assert.equal(state.connection.status,'connected');assert.equal(state.quotas.length,4);assert.deepEqual(state.quotas.map(q=>q.five.used),[4,0,0,0]);
    const ciphertext=await fs.readFile(path.join(directory,'viewer.dpapi'));assert(!ciphertext.includes(Buffer.from('native-fixture-token')));
    const configuration=await fs.readFile(path.join(directory,'settings.json'),'utf8');assert(!configuration.includes('fixture-only'));assert(!configuration.includes('native-fixture-token'));
    await request('logout');assert.equal(await fs.stat(path.join(directory,'viewer.dpapi')).then(()=>true,()=>false),false);
    assert.equal(resetRequests,0);
    assert(!/Unhandled|Exception|QtFatalMsg/.test(output),output);
    console.log('PASS read-only viewer login, four account snapshot, Windows DPAPI vault and logout; zero reset requests');
    await fs.writeFile(path.join(directory,'request.json'),JSON.stringify({id:'quit',action:'native',args:{action:'quit'}}));
    await Promise.race([exit,delay(5000).then(()=>{throw new Error('Exit timeout');})]);
    console.log(`Native smoke passed. Isolated test data: ${directory}`);
  } finally {server.close();if(child.exitCode===null)child.kill();}
})().catch(error=>{console.error(error);process.exitCode=1;});

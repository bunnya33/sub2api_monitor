// Isolated demo data only. No real server, reset request, working-set trim or minimization.
const {session,delay}=require('./session.cjs');
const fs=require('node:fs/promises'),path=require('node:path'),crypto=require('node:crypto');
const {execFile}=require('node:child_process'),{promisify}=require('node:util');
const http=require('node:http');
const exec=promisify(execFile),median=ns=>[...ns].sort((a,b)=>a-b)[Math.floor(ns.length/2)];
(async()=>{
 const configPath=process.argv[2];if(!configPath)throw Error('Usage: node qt/tool/measure-optimization.cjs config.json');
 const config=JSON.parse(await fs.readFile(configPath,'utf8'));
 let fixture,resetRequests=0;
 if(config.fixtureAccounts){
  fixture=http.createServer((request,response)=>{
   const url=new URL(request.url,'http://127.0.0.1');let data;
   if(url.pathname.includes('reset-quota')){resetRequests++;response.writeHead(500);response.end();return;}
   if(url.pathname.endsWith('/viewer/login'))data={role:'viewer',token:'memory-fixture-token'};
   else if(url.pathname.endsWith('/viewer/snapshot')){
    if(url.searchParams.has('after')){const timer=setTimeout(()=>response.end('{"unchanged":true}'),20000);response.on('close',()=>clearTimeout(timer));return;}
    data={revision:'one',updatedAt:Date.now(),intervalSeconds:60,accounts:Array.from({length:config.fixtureAccounts},(_,i)=>({id:i+1,name:'测试账号 '+(i+1),platform:'openai',type:'oauth',status:'active',plan_type:i<2?'team':'plus',concurrency:10,current_concurrency:i===0?1:0,five_hour:{utilization:4,remaining_seconds:300},seven_day:{utilization:1,remaining_seconds:80000},resetCredits:{available:0}}))};
   }else if(url.pathname.endsWith('/viewer/logout'))data={ok:true};
   else if(url.pathname.endsWith('/auth/login'))data={access_token:'memory-fixture-access',refresh_token:'memory-fixture-refresh',expires_in:3600};
   else if(url.pathname.endsWith('/auth/me'))data={role:'admin',email:'memory@example.invalid'};
   else if(url.pathname.endsWith('/admin/accounts'))data={total:config.fixtureAccounts,items:Array.from({length:config.fixtureAccounts},(_,i)=>({id:i+1,name:`测试账号 ${i+1}`,platform:'openai',type:'oauth',status:'active',credentials:{plan_type:i<2?'team':'plus'},concurrency:10,current_concurrency:i===0?1:0}))};
   else if(/\/accounts\/\d+\/usage$/.test(url.pathname))data={five_hour:{utilization:4,remaining_seconds:300},seven_day:{utilization:1,remaining_seconds:80000}};
   else if(url.pathname.endsWith('/quota'))data={rate_limit_reset_credits:{available_count:0,credits:[]}};
   else {response.writeHead(404);response.end('{}');return;}
   response.setHeader('Content-Type','application/json');response.end(JSON.stringify(url.pathname.includes('/viewer/')?data:{code:0,data}));
  });
  await new Promise(resolve=>fixture.listen(0,'127.0.0.1',resolve));
  fixture.unref();
 }
 const out=path.resolve(config.output),runs=[],builds={};await fs.mkdir(out,{recursive:true});
 for(const build of config.builds)builds[build.label]={exe:path.resolve(build.exe),env:build.env||{},sha256:crypto.createHash('sha256').update(await fs.readFile(build.exe)).digest('hex')};
 if(config.resume){
  const previous=JSON.parse(await fs.readFile(path.join(out,'raw.json'),'utf8'));
  if(JSON.stringify(previous.builds)!==JSON.stringify(builds))throw Error('Cannot resume measurements of different builds');
  const stages=config.stages||['floating','details-settings','after-hiding'];
  for(const run of previous.runs){
   const group=previous.runs.filter(r=>r.label===run.label&&r.round===run.round);
   // Discard a partial round and repeat it in one new process.
   if(stages.every(stage=>group.some(r=>r.stage===stage)))runs.push(run);
  }
 }
 const machine=JSON.parse((await exec('powershell.exe',['-NoProfile','-Command',"[Console]::OutputEncoding=New-Object System.Text.UTF8Encoding $false;$o=Get-CimInstance Win32_OperatingSystem;[ordered]@{os=$o.Caption;build=$o.BuildNumber;ramBytes=[long]$o.TotalVisibleMemorySize*1024}|ConvertTo-Json -Compress"],{windowsHide:true})).stdout);
 const save=()=>fs.writeFile(path.join(out,'raw.json'),JSON.stringify({date:new Date().toISOString(),machine,config,builds,runs},null,2));
 for(let round=1;round<=(config.rounds||3);round++)for(const build of round%2?config.builds:[...config.builds].reverse()){
  if(runs.some(r=>r.round===round&&r.label===build.label)){console.log(`Resume: ${build.label} round ${round} already complete`);continue;}
  const app=await session('Qt',{exe:builds[build.label].exe,label:'memory-'+build.label,env:build.env,
   settings:config.fixtureAccounts?{demo:false,selectedIds:Array.from({length:config.fixtureAccounts},(_,i)=>i+1),showConcurrency:true}:undefined});
  try{
   if(fixture){const login=await app.request('login',{server:`http://127.0.0.1:${fixture.address().port}`,username:'fixture',email:'memory@example.invalid',password:'fixture-only'});if(!login.ok)throw Error(login.error);}
   for(const stage of config.stages||['floating','details-settings','after-hiding']){
   if(stage==='details-settings'){await app.request('show',{surface:'settings'});await app.request('show',{surface:'detail'});}
   if(stage==='after-hiding'){
    // Visit all five settings tabs, so retained widget trees are included.
    for(let index=0;index<5;index++)await app.native({action:'tab',index});
    await app.request('show',{surface:'about'});await app.request('show',{surface:'snap-preview'});
    for(const surface of ['snap-preview','about','settings','detail'])await app.request('hide',{surface});
   }
   if(stage==='after-cycles'){
    for(let cycle=0;cycle<(config.cycles||40);cycle++){
     await app.request('show',{surface:'settings'});await app.native({action:'tab',index:cycle%5});
     await app.request('show',{surface:'detail'});
     const windows=await app.native({action:'inspect'});
     if(!windows.settings.visible||!windows.detail.visible||!windows.detail.topmost)throw Error('Window failed to restore during stress cycle '+cycle);
     await app.request('hide',{surface:'detail'});await app.request('hide',{surface:'settings'});
     // Exercise both quick reopen and full native-resource/page reconstruction.
     if(cycle%5===4)await delay(1800);
     await app.request('refresh');
    }
   }
   await delay(config.settleMilliseconds||4000);
   const inspection=await app.native({action:'inspect'}),visible=Object.entries(inspection).filter(([,v])=>v?.visible===true).map(([k])=>k).sort();
   const expected=(stage==='details-settings'?['floating','settings','detail']:['floating']).sort();
   if(JSON.stringify(visible)!==JSON.stringify(expected))throw Error('Unexpected visible windows: '+JSON.stringify(inspection));
   const samples=JSON.parse((await exec('powershell.exe',['-NoProfile','-File',path.join(__dirname,'sample-footprint.ps1'),'-ProcessId',String(app.child.pid),'-Count',String(config.samples||7)],{windowsHide:true})).stdout);
   const result={label:build.label,round,stage,pid:app.child.pid,inspection,samples};runs.push(result);await save();
   console.log(`${build.label} round ${round} ${stage}: private working set ${(median(samples.map(s=>s.privateWorkingSetBytes))/1048576).toFixed(2)} MiB; private commit ${(median(samples.map(s=>s.privateBytes))/1048576).toFixed(2)} MiB`);
  }}finally{await app.stop();}
 }
 if(fixture)fixture.close();if(resetRequests)throw Error('Unexpected reset request');
 const summary=[];for(const build of config.builds)for(const stage of config.stages||['floating','details-settings','after-hiding']){
  const rows=runs.filter(r=>r.label===build.label&&r.stage===stage),entry={label:build.label,stage,rounds:rows.length};
  for(const key of ['privateWorkingSetBytes','workingSetBytes','privateBytes']){const medians=rows.map(r=>median(r.samples.map(s=>s[key]))/1048576);entry[key.replace('Bytes','MiB')]=median(medians);entry[key+'RunMedians']=medians;}
  summary.push(entry);
 }
 await fs.writeFile(path.join(out,'summary.json'),JSON.stringify({machine,builds,summary},null,2));console.log(JSON.stringify(summary,null,2));
})().catch(e=>{console.error(e);process.exitCode=1;});

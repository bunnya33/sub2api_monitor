const fs=require('node:fs/promises'),path=require('node:path'),os=require('node:os');
const {spawn}=require('node:child_process');
const delay=ms=>new Promise(r=>setTimeout(r,ms));
async function session(kind='Qt',options={}){
 const root=path.resolve(__dirname,'../..'), exe=options.exe||path.join(root,kind==='Qt'?'qt/build/Release/sub2api_radar_qt.exe':'flutter/build/windows/x64/runner/Release/sub2api_radar_flutter.exe');
 const directory=await fs.mkdtemp(path.join(os.tmpdir(),`radar-${kind.toLowerCase()}-${options.label||'qa'}-`));
 await fs.writeFile(path.join(directory,'settings.json'),JSON.stringify({settings:{demo:true,autoStart:false,autoRefresh:false,fadeInactive:false,...options.settings},paletteVersion:2,layoutVersion:3,position:{x:80,y:100,edge:null}}));
 const child=spawn(exe,[],{cwd:path.dirname(exe),windowsHide:true,env:{...process.env,RADAR_TEST_MODE:'1',RADAR_DATA_DIR:directory,...options.env}});let output='',sequence=0;
 child.stdout.on('data',b=>output+=b);child.stderr.on('data',b=>output+=b);
 const exited=new Promise(resolve=>child.once('exit',resolve));
 async function request(action,args={}){const id=String(++sequence);await fs.writeFile(path.join(directory,'request.tmp'),JSON.stringify({id,action,...args}));for(let attempt=0;;attempt++){try{await fs.rename(path.join(directory,'request.tmp'),path.join(directory,'request.json'));break;}catch(e){if(!['EPERM','EBUSY','EACCES'].includes(e.code)||attempt>40)throw e;await delay(25);}}const deadline=Date.now()+25000;while(Date.now()<deadline){if(child.exitCode!==null)throw Error(`App exited ${child.exitCode}: ${output}`);try{const r=JSON.parse(await fs.readFile(path.join(directory,'response.json'),'utf8'));if(r.id===id){if(!r.ok)throw Error(r.error);return r.value;}}catch(e){if(!['ENOENT','EBUSY','EPERM','EACCES'].includes(e.code)&&!(e instanceof SyntaxError))throw e;}await delay(40);}throw Error(`Timeout ${action}: ${output}`);}
 const reliableRequest=async (action,args={})=>{
  try{return await request(action,args);}
  catch(error){
   // Older baseline builds do not retry a Windows-blocked response-file rename.
   // Repeat only idempotent inspection/placement/tab operations, never clicks,
   // mutations, menu activation, login, resets or installation.
   const safe=['snapshot','show','hide','capture'].includes(action)||
    action==='native'&&['inspect','place','tab','closeMenu'].includes(args.args?.action);
   if(!String(error).startsWith('Error: Timeout ')||!safe)throw error;
   return request(action,args);
  }
 };
 const native=args=>reliableRequest('native',{args});
 async function stop(){if(child.exitCode===null){try{await native({action:'quit'});}catch{}await Promise.race([exited,delay(2000)]);if(child.exitCode===null)child.kill();}}
 await request('snapshot');return {kind,exe,directory,child,exited,request:reliableRequest,native,stop,get output(){return output;}};
}
module.exports={session,delay};

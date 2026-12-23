'use strict';
const fs=require('node:fs'),os=require('node:os'),path=require('node:path'),assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process'),base=require('./OpenProcedureFixture.cjs');
// Call the public cellSysutil import from an authored guest. The host chooses
// only a virtual profile; the guest sees an integer, never any host locale.
function fixture(){
 const b=base('packed-low'),w=(a,v)=>b.writeUInt32BE(v>>>0,a);
 w(0x584,1);w(0x5d0,0x40e895d3);b.fill(0,0x400,0x500);let at=0x400;
 const op=x=>{w(at,x);at+=4;},li=(r,v)=>op(0x38000000|r<<21|(v&65535));
 const neq=()=>op(0x40820000|((0x4e0-at)&0xfffc));
 const query=()=>{li(3,0x111);op(0x389f0080);op(0x48000001|((0x540-at)&0x03fffffc));op(0x28030000);neq();};
 const exit=()=>{li(11,3);op(0x44000002);};
 op(0x3fe00002);li(27,0);li(6,0x55);op(0x7cc903a6);op(0x3b7b0001);op(0x4200fffc); // native hot control
 op(0x937f0080);query();op(0x839f0080); // reported value, not the old sentinel
 op(0x937f0080);query();op(0x807f0080);op(0x7c03e000);neq(); // cmpw r3,r28
 op(0x38630040);exit();assert.ok(at<=0x4e0);at=0x4e0;li(3,255);exit();return b;
}
const [exe]=process.argv.slice(2),dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-guest-lang-')),file=path.join(dir,'profile.elf');
// No inherited locale or account settings. Windows may need its loader path.
const env=process.platform==='win32'&&process.env.SystemRoot?{SystemRoot:process.env.SystemRoot}:{};
try{
 fs.writeFileSync(file,fixture());const wrong=[];
 const cases=[[undefined,1],['',1],['unknown',1],['ja',0],['en-US',1],['fr',2],['es',3],
  ['de',4],['it',5],['nl',6],['pt-PT',7],['ru',8],['ko',9],['zh-Hant',10],['zh-Hans',11],
  ['fi',12],['sv',13],['da',14],['no',15],['pl',16],['pt-BR',17],['en-GB',18],['tr',19],
  ['ru-RU',8],['zh-CN',11],['zh-TW',10],['pt',7],['en',1],['EN-gb',18]];
 for(const [tag,id] of cases)for(const jit of ['0','1']){
   const runenv={...env,NOVA_JIT:jit,NOVA_JIT_STATS:'1'};if(tag!==undefined)runenv.NOVA_LANG=tag;
   const r=spawnSync(exe,['--elf',file],{env:runenv,encoding:'utf8',timeout:10000});assert.ifError(r.error);
   const status=Number(/^PPU exit: (\d+)\r?$/m.exec(r.stdout)?.[1]);
   const n=Number(/PPU native instructions: (\d+);/.exec(r.stderr)?.[1]);
   if(r.status!==0||status!==64+id||!Number.isFinite(n)||(jit==='0'&&n!==0)||
       (process.arch==='x64'&&['linux','win32'].includes(process.platform)&&jit==='1'&&n===0))
     wrong.push({tag,jit,host:r.status,expected:id,actual:status-64,native:n});
 }
 assert.deepEqual(wrong,[]);console.log(cases.length+' local language selections passed twice in interpreter and JIT');
}finally{if(fs.existsSync(file))fs.unlinkSync(file);fs.rmdirSync(dir);}

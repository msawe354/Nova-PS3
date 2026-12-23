'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {spawnSync}=require('node:child_process');
const [exe]=process.argv.slice(2),dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-open-callback-'));
const env={...process.env};for(const k of Object.keys(env))if(/^NOVA_/i.test(k))delete env[k];
const fixture=require('./OpenProcedureFixture.cjs');

try{
 const results=[];
 for(const mode of ['packed-low','packed-high','raw-low','raw-high','misaligned','outside-text','half-filled','not-opd','guest-mutates']){
   const good=mode.startsWith('packed')||mode.startsWith('raw'),file=path.join(dir,mode+'.elf');fs.writeFileSync(file,fixture(mode));
   try{for(const jit of ['0','1']){
     const r=spawnSync(exe,['--elf',file],{env:{...env,NOVA_JIT:jit,NOVA_JIT_STATS:'1'},encoding:'utf8',timeout:10000});
     assert.ifError(r.error);assert.equal(r.status,0,r.stdout+r.stderr);
     const status=/^PPU exit: (\d+)\r?$/m.exec(r.stdout)?.[1];
     const native=/PPU native instructions: (\d+);/.exec(r.stderr)?.[1];assert.notEqual(native,undefined);
     if(jit==='0')assert.equal(native,'0');
     console.log(mode,'JIT='+jit,'guest='+status,'native='+native);
     if(status!==String(good?42:35)) results.push(mode+'/jit'+jit+': '+status);
   }}finally{fs.unlinkSync(file);}
 }
 assert.deepEqual(results,[]);
}finally{fs.rmdirSync(dir);}

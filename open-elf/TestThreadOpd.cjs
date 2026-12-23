'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {spawnSync}=require('node:child_process');
const base=require('./OpenProcedureFixture.cjs');
const [exe]=process.argv.slice(2),dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-open-thread-opd-'));
const env={...process.env};for(const k of Object.keys(env))if(/^NOVA_/i.test(k))delete env[k];
// Same public PSL1GHT descriptor layout, but this time the writer is a new
// PPU thread with its own stack and TOC. The caller really joins via LV2 44.
function fixture(mode){
 const b=base(mode),w=(i,v)=>b.writeUInt32BE(v>>>0,i);
 const data=0x20000,high=0x11200000;
 b.fill(0,0x400,0x500);b.fill(0,0x5c0,0x5d0);b.write('sysPrxForUser',0x5c0);
 w(0x584,1);w(0x5d0,0x24a1ea07);
 w(0x8b0,101);w(0x8b4,123);
 // Expand the file-backed high text to hold a genuine worker exit.
 const ph=64+5*56;w(ph+36,20);w(ph+44,20);
 if(mode==='outside-text')w(0x824,high+20);
 for(const off of [0x500,0x900])
   [0x90620000,0x90420004,0x3860002a,0x39600029,0x44000002].forEach((v,i)=>w(off+4*i,v));
 let at=0x400;const emit=x=>{w(at,x);at+=4;};
 const li=(r,n)=>emit(0x38000000|r<<21|(n&65535));
 const lw=(r,off)=>emit(0x80000000|r<<21|31<<16|(off&65535));
 const ptr=(r,off)=>emit(0x38000000|r<<21|31<<16|off);
 const neq=dest=>emit(0x40820000|((dest-at)&0xfffc));
 const check=(r,v)=>{emit(0x28000000|(r<<16)|v);neq(0x520);};
 const sc=n=>{li(11,n);emit(0x44000002);};
 const stop=n=>{li(3,n);sc(3);};
 const remaining=()=>{ptr(3,0xc0);sc(352);lw(9,0xc4);emit(0x7c09e000);neq(0x520);};
 emit(0x3fe00002);lw(9,0x80);check(9,0);ptr(3,0xc0);sc(352);lw(28,0xc4);
 li(27,0);li(6,0x55);emit(0x7cc903a6);emit(0x3b7b0001);emit(0x4200fffc);
 if(mode==='guest-mutates'){li(9,7);emit(0x90000000|9<<21|31<<16|0x2c);}
 ptr(3,0xb0);ptr(4,0x30);emit(0x7c000378|27<<21|5<<16|27<<11);
 li(6,1001);li(7,0x4000);li(8,1);li(9,0);
 emit(0x48000001|((0x540-at)&0x03fffffc));emit(0x28030000);neq(0x6a0);
 lw(3,0xb4);ptr(4,0xb8);sc(44);check(3,0);
 lw(9,0x80);check(9,0x55);lw(9,0x84);ptr(10,0x80);emit(0x7c095000);neq(0x520);
 lw(9,0xbc);check(9,42);remaining();
 if(mode.startsWith('raw-')){lw(9,0x30);check(9,0);lw(9,0x34);check(9,0);}
 stop(42);assert.ok(at<=0x500);
 at=0x520;stop(36);
 // Failure must be a guest result, not a host exception or accidental thread.
 at=0x6a0;remaining();lw(9,0xb0);check(9,101);lw(9,0xb4);check(9,123);lw(9,0x80);check(9,0);stop(35);
 return b;
}
try{
 const fails=[];
 for(const mode of ['packed-low','packed-high','raw-low','raw-high','misaligned','outside-text','half-filled','not-opd','guest-mutates']){
   const good=mode.startsWith('packed')||mode.startsWith('raw'),file=path.join(dir,mode+'.elf');fs.writeFileSync(file,fixture(mode));
   try{for(const jit of ['0','1']){
     const r=spawnSync(exe,['--elf',file],{env:{...env,NOVA_JIT:jit,NOVA_JIT_STATS:'1'},encoding:'utf8',timeout:10000});
     assert.ifError(r.error);const status=/^PPU exit: (\d+)\r?$/m.exec(r.stdout)?.[1];
     const native=/PPU native instructions: (\d+);/.exec(r.stderr)?.[1];if(jit==='0')assert.equal(native,'0');
     console.log(mode,'JIT='+jit,'host='+r.status,'guest='+status,'native='+native);
     if(r.status!==0 || status!==String(good?42:35))fails.push(mode+'/jit'+jit+': '+r.stderr.trim());
   }}finally{fs.unlinkSync(file);}
 }
 assert.deepEqual(fails,[]);
}finally{fs.rmdirSync(dir);}

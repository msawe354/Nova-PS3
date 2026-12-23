'use strict';
// Self-authored plain PPC64 guest. Only the guest dialog, callback and worker
// can publish the object; the test host does not fill in a pointer or inject an event.
const assert=require('node:assert/strict'),fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {spawnSync}=require('node:child_process'),base=require('./OpenProcedureFixture.cjs');
const data=0x20000,main=0x30000,highText=0x11200000,highData=0x14000000,lowData=0x40000,stub=0x10140;
function fixture(mode) {
 const out=mode==='low'?lowData:highData, infoHigh=mode==='high-info'||mode==='high-both'||mode==='short-info';
 const allocOut=mode==='high-info'||mode==='short-info'?data+0xd0:out+0x20;
 const infoOut=mode==='short-info'?out+0x7c:infoHigh?out+0x40:data+0xc0;
 const b=Buffer.alloc(0x2200),w=(a,v)=>b.writeUInt32BE(v>>>0,a);base('raw-high').copy(b);
 const ph=(i,flags,off,va,n)=>{const h=64+56*i;w(h,1);w(h+4,flags);w(h+12,off);w(h+20,va);w(h+36,n);w(h+44,n);};
 w(56,0x080040);ph(5,5,0x1000,highText,0x300);ph(6,mode==='readonly'?4:6,0x1300,out,0x80);ph(7,5,0x1400,main,0x700);
 w(0x780,main);w(0x784,main);w(0xb00+128+36,48); // two loader-indexed raw .opd records
 w(0x824,highText);w(0x82c,data);w(0x83c,highText+0x180);w(0x844,out); // distinct TOCs
 w(0x137c,0x1234);  // untouched guard when an 8-byte output doesn't fit
 b.fill(0,0x550,0x600);w(0x678,0x10150);w(0x67c,0x101a8);
 for(const [p,n,name,nids,slots] of [[0x550,3,0x101b0,0x101d0,data],[0x57c,1,0x101c0,0x101e0,data+12]]){
   w(p,0x2c000001);w(p+4,n);w(p+16,name);w(p+20,nids);w(p+24,slots);
 }
 b.write('cellSysutil',0x5b0);b.write('sysPrxForUser',0x5c0);
 [0x9d98afa0,0x3e22cb4b,0x189a74da].forEach((v,i)=>w(0x5d0+4*i,v));
 w(0x5e0,0x24a1ea07);w(0x80c,stub+12);w(0x54c,0x4e800020);
 let pc,offset;const labels=new Map(),fix=[];
 const segment=(va,off)=>{pc=va;offset=off-va;},emit=x=>{w(pc+offset,x);pc+=4;};
 const label=n=>labels.set(n,pc),branch=(op,to)=>{fix.push([pc,pc+offset,op,to]);emit(0);};
 const li=(r,v)=>emit(0x38000000|r<<21|(v&65535)),imm=(r,v)=>{emit(0x3c000000|r<<21|(v>>>16));emit(0x60000000|r<<21|r<<16|(v&65535));};
 const addi=(r,a,n)=>emit(0x38000000|r<<21|a<<16|(n&65535));
 const lw=(r,a,n)=>emit(0x80000000|r<<21|a<<16|n),sw=(r,a,n)=>emit(0x90000000|r<<21|a<<16|n);
 const cmp=(r,v)=>emit(0x28000000|r<<16|v),eqreg=(a,b)=>emit(0x7c000000|a<<16|b<<11);
 const check=(r,v,fail)=>{cmp(r,v);branch(0x40820000,fail);},zero=(r,fail)=>check(r,0,fail);
 const sc=n=>{li(11,n);emit(0x44000002);},call=i=>{imm(12,stub+i*4);emit(0x7d8903a6);emit(0x4e800421);};
 const exit=n=>{li(3,n);sc(3);},done=n=>{li(3,n);sc(41);};
 segment(main,0x1400);imm(31,data);imm(30,allocOut);lw(9,30,0);zero(9,'wrong');
 li(27,0);li(6,0x55);emit(0x7cc903a6);emit(0x3b7b0001);emit(0x4200fffc);
 addi(3,31,0xa0);sc(352);zero(3,'wrong');lw(29,31,0xa4); // free memory before callback
 li(3,0);addi(4,31,0x30);emit(0x7f65db78);call(0);zero(3,'reg-failed');
 li(3,1);li(4,0);li(5,0);li(6,0);call(1);zero(3,'wrong');
 if(mode!=='no-poll'){call(2);zero(3,'wrong');}
 lw(9,31,0x90);
 if(mode==='no-poll'){zero(9,'wrong');lw(9,30,0);zero(9,'wrong');exit(39);}
 check(9,0x121,'wrong');lw(9,31,0x94);check(9,0x55,'wrong');
 lw(9,31,0x98);zero(9,'create-failed');lw(9,31,0x9c);zero(9,'wrong');
 lw(28,31,0xbc);cmp(28,42);branch(0x40820000,'not-initialized');
 // Never dereference the slot until the *guest worker* has succeeded.
 lw(3,30,0);cmp(3,0);branch(0x41820000,'wrong');lw(9,3,0x10);check(9,0x55,'wrong');
 lw(9,3,0x14);imm(10,out);eqreg(9,10);branch(0x40820000,'wrong');sc(349);zero(3,'wrong');
 label('quota');addi(3,31,0xa0);sc(352);zero(3,'wrong');lw(9,31,0xa4);eqreg(9,29);branch(0x40820000,'wrong');
 for(const n of [0x30,0x34,0x48,0x4c]){lw(9,31,n);zero(9,'wrong');}
 emit(0x7f83e378);sc(3); // exit with checked worker status, not forced success
 label('not-initialized');lw(9,30,0);zero(9,'wrong');imm(10,out+0x7c);lw(9,10,0);check(9,0x1234,'wrong');
 branch(0x48000000,'quota');
 label('reg-failed');exit(35);label('create-failed');exit(37);label('wrong');exit(36);
 assert.ok(pc<=main+0x700);
 // DRAW_BEGIN on the polling PPU. Preserve the return trampoline over thread_create.
 segment(highText,0x1000);emit(0x7c0802a6);emit(0xf8010010);sw(3,2,0x90);sw(5,2,0x94);
 addi(3,2,0xb0);addi(4,2,0x48);li(6,1001);li(7,0x4000);li(8,1);li(9,0);call(3);sw(3,2,0x98);
 cmp(3,0);branch(0x40820000,'cb-return');lw(3,2,0xb4);addi(4,2,0xb8);sc(44);sw(3,2,0x9c);
 label('cb-return');emit(0xe8010010);emit(0x7c0803a6);emit(0x4e800020);assert.ok(pc<=highText+0x180);
 // Worker calls the ordinary LV2 memory APIs. On an ABI error it leaves the
 // slot alone and returns a distinct status for the joiner to inspect.
 segment(highText+0x180,0x1180);emit(0x7c791b78); // mr r25,r3 (callback's userdata)
 imm(3,infoOut);sc(352);cmp(3,0);branch(0x40820000,'info-error');
 imm(8,infoOut);lw(9,8,0);cmp(9,0);branch(0x41820000,'worker-wrong');
 lw(9,8,4);cmp(9,0);branch(0x41820000,'worker-wrong');
 imm(3,65536);li(4,0x200);imm(5,allocOut);sc(348);cmp(3,0);branch(0x40820000,'alloc-error');
 imm(8,allocOut);lw(9,8,0);lw(10,9,0x10);zero(10,'worker-wrong');sw(25,9,0x10);sw(2,9,0x14);done(42);
 for(const [name,status] of [['alloc-error',45],['info-error',46]]){
   label(name);imm(8,0x8001000d);eqreg(3,8);branch(0x40820000,'worker-wrong');done(status);
 }
 label('worker-wrong');done(34);assert.ok(pc<=highText+0x300);
 for(const [from,at,op,to] of fix){assert.ok(labels.has(to));const d=labels.get(to)-from;assert.ok(d>=-32768&&d<=32764&&! (d&3));w(at,op|(d&(op===0x48000000?0x03fffffc:0xfffc)));}
 return b;
}
// Export only the authored demo on explicit request; never replace an existing file.
if(process.argv[2]==='--emit-demo'){
 assert.ok(process.argv.length===4,'usage: --emit-demo NEW.elf');
 fs.writeFileSync(process.argv[3],fixture('high-both'),{flag:'wx'});process.exit(0);
}
const [exe]=process.argv.slice(2),dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-open-worker-memory-'));
const env={...process.env};for(const k of Object.keys(env))if(/^NOVA_/i.test(k))delete env[k];
try{
 const failures=[];
 for(const [mode,expected] of Object.entries({low:42,'high-alloc':42,'high-info':42,'high-both':42,'no-poll':39,readonly:45,'short-info':46})){
   const file=path.join(dir,mode+'.elf');fs.writeFileSync(file,fixture(mode));
   try{for(const jit of ['0','1']){
     const r=spawnSync(exe,['--elf',file],{env:{...env,NOVA_JIT:jit,NOVA_JIT_STATS:'1'},encoding:'utf8',timeout:15000});
     assert.ifError(r.error);
     const guest=/^PPU exit: (\d+)\r?$/m.exec(r.stdout)?.[1],native=/PPU native instructions: (\d+);/.exec(r.stderr)?.[1];
     const n=Number(native),nativeHost=process.arch==='x64'&&['linux','win32'].includes(process.platform);
     console.log(mode,'JIT='+jit,'host='+r.status,'guest='+guest,'native='+native);
     if(!Number.isFinite(n)||(jit==='0'&&n!==0)||(nativeHost&&jit==='1'&&n===0)||r.status!==0||guest!==String(expected))
       failures.push(mode+'/jit'+jit+': '+r.stdout.trim()+' '+r.stderr.trim());
   }}finally{fs.unlinkSync(file);}
 }
 assert.deepEqual(failures,[]);
}finally{fs.rmdirSync(dir);}

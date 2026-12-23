'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {spawnSync}=require('node:child_process');
const [exe]=process.argv.slice(2),dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-open-callback-'));
const env={...process.env};for(const k of Object.keys(env))if(/^NOVA_/i.test(k))delete env[k];
// Self-authored PSL1GHT-shaped ELF. A real headless guest dialog queues DRAW_BEGIN;
// the callback, not the harness, initializes the three guest output words.
function fixture(mode){
 const b=Buffer.alloc(4096),w=(a,v)=>b.writeUInt32BE(v>>>0,a);
 const code=0x10000,data=0x20000,crt=0x10000000,high=0x11200000;
 const packed=mode==='packed-low'||mode==='packed-high',cb=mode.endsWith('-low')?code+0x100:high;
 const toc=data+0x80,opd=data+0x20,sh=0xb00;
 w(0,0x7f454c46);w(4,0x02020100);w(16,0x20015);w(20,1);
 w(28,crt);w(36,64);w(44,sh);w(52,0x400038);w(56,0x060040);w(60,0x30001);
 function ph(i,type,flags,off,va,len){const h=64+i*56;w(h,type);w(h+4,flags);w(h+12,off);w(h+20,va);w(h+36,len);w(h+44,len);}
 ph(0,1,5,0x400,code,0x300);ph(1,1,6,0x800,data,0x100);ph(2,1,4,0x780,crt,24);
 ph(3,0x60000001,0,0x600,code+0x200,32);ph(4,0x60000002,0,0x660,code+0x260,32);
 ph(5,1,5,0x900,high,16);
 w(0x780,code);w(0x784,code);
 w(0x600,32);w(0x604,0x13bcc5f6);w(0x608,0x9000);w(0x614,0x40000);
 w(0x660,32);w(0x664,0x1b434cec);w(0x678,code+0x180);w(0x67c,code+0x1ac);
 w(0x580,0x2c000001);w(0x584,3);w(0x590,code+0x1c0);w(0x594,code+0x1d0);w(0x598,data);
 b.write('cellSysutil',0x5c0);
 [0x9d98afa0,0x3e22cb4b,0x189a74da].forEach((nid,i)=>{
   w(0x5d0+i*4,nid);w(0x800+i*4,code+0x140+4*i);w(0x540+i*4,0x4e800020);
 });
 w(0x824,cb+(mode==='misaligned'?2:mode==='outside-text'?16:0));w(0x82c,toc);
 if(packed){w(0x830,cb);w(0x834,toc);}
 if(mode==='half-filled')w(0x834,7);
 b.write('\0.shstrtab\0'+(mode==='not-opd'?'.bad':'.opd')+'\0',0xa00,'ascii');
 w(sh+64,1);w(sh+68,3);w(sh+64+28,0xa00);w(sh+64+36,16);
 const h=sh+128;w(h,11);w(h+4,1);w(h+12,3);w(h+20,opd);w(h+28,0x820);w(h+36,24);w(h+52,8);
 for(const off of [0x500,0x900]) [0x90620000,0x90a20004,0x90420008,0x4e800020].forEach((i,n)=>w(off+4*n,i));
 let at=0x400;
 const emit=x=>{w(at,x);at+=4;},li=(r,v)=>emit(0x38000000|r<<21|(v&65535));
 const imm=(r,v)=>{emit(0x3c000000|r<<21|(v>>>16));emit(0x60000000|r<<21|r<<16|(v&65535));};
 const call=i=>emit(0x48000001|((0x540+4*i-at)&0x03fffffc));
 const neq=to=>emit(0x40820000|((to-at)&0xfffc));
 const check=(r,v,fail)=>{emit(0x6c000000|r<<21|12<<16|(v>>>16));emit(0x280c0000|(v&65535));neq(fail);};
 const lw=(r,off,ra)=>emit(0x80000000|r<<21|ra<<16|(off&65535));
 const stop=n=>{li(3,n);li(11,3);emit(0x44000002);};
 const regfail=0x510,wrong=0x520;
 // The userdata is computed in a real hot guest loop, including on native JIT hosts.
 li(27,0);li(6,0x55);emit(0x7cc903a6);emit(0x3b7b0001);emit(0x4200fffc); // mtctr; addi; bdnz
 imm(8,data);lw(9,0x80,8);check(9,0,wrong);
 if(mode==='guest-mutates'){li(9,7);emit(0x9128002c);} // stw r9,0x2c(r8): native TOC changes after loading
 li(3,0);imm(4,opd+16);emit(0x7c000378|(27<<21)|(5<<16)|(27<<11));call(0);check(3,0,regfail);
 // Enqueue through the actual guest API, without injecting a host event.
 li(3,1);li(4,0);li(5,0);li(6,0);call(1);check(3,0,wrong);
 call(2);check(3,0,wrong);imm(8,data);
 [[0x80,0x121],[0x84,0x55],[0x88,toc],[0x30,packed?cb:0],[0x34,packed?toc:0]].forEach(([off,v])=>{lw(9,off,8);check(9,v,wrong);});
 stop(42);assert.ok(at<=0x500,'fixture overlaps callback');
 at=regfail;stop(35);at=wrong;stop(36);
 return b;
}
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

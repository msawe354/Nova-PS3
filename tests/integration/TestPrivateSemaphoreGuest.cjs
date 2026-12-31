'use strict';
// Original PPC64 ELF: six public semaphore syscalls through the actual CPU entry point.
const fs=require('node:fs'),os=require('node:os'),path=require('node:path'),assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process');
const dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-sem-')),exe=process.argv[2];
try {
    const b=Buffer.alloc(0x1600),base=0x10000;let pc=0x100;
    const u16=(a,x)=>b.writeUInt16BE(x,a),u32=(a,x)=>b.writeUInt32BE(x>>>0,a),u64=(a,x)=>b.writeBigUInt64BE(BigInt(x),a);
    b.set([127,69,76,70,2,2,1]);u16(16,2);u16(18,21);u32(20,1);u64(24,base+pc);u64(32,64);
    u16(52,64);u16(54,56);u16(56,2);u32(64,1);u32(68,7);u64(80,base);u64(88,base);
    u64(96,b.length);u64(104,0x2000);u64(112,0x1000);
    // One static import: the open PPU-thread creation entry, not a host callback.
    u32(120,0x60000002);u64(136,base+0x900);u64(160,32);
    u32(0x900,32);u32(0x904,0x1b434cec);u32(0x918,base+0x940);u32(0x91c,base+0x96c);
    u32(0x940,0x2c000001);u32(0x944,1);u32(0x950,base+0x980);u32(0x954,base+0x9a0);u32(0x958,base+0x9b0);
    b.write('sysPrxForUser',0x980);u32(0x9a0,0x24a1ea07);u32(0x9b0,base+0x8c0);u32(0x8c0,0x4e800020);
    u32(0x790,base+0x800);u32(0x794,0);
    const emit=w=>{u32(pc,w);pc+=4;},imm=(r,v)=>{emit(0x3c000000|(r<<21)|(v>>>16));emit(0x60000000|(r<<21)|(r<<16)|(v&65535));};
    const li=(r,v)=>emit(0x38000000|(r<<21)|(v&65535)),mr=(d,s)=>emit(0x7c000378|(s<<21)|(d<<16)|(s<<11));
    const sc=n=>{li(11,n);emit(0x44000002);};
    const fail=0x680;
    const eq=(r,v)=>{imm(9,v);emit(0x7c000000|(r<<16)|(9<<11));emit(0x40820000|((fail-pc)&65535));};
    const attr=base+0x710,out=base+0x750,count=base+0x758;
    imm(1,base+0x1400);u32(0x710,2);u32(0x714,0x200);
    imm(3,out);imm(4,attr);li(5,0);li(6,2);sc(90);eq(3,0);
    imm(8,out);emit(0x80000000|(28<<21)|(8<<16)); // lwz r28,0(r8)
    mr(3,28);sc(93);eq(3,0x8001000a);
    mr(3,28);li(4,2);sc(94);eq(3,0);
    mr(3,28);imm(4,count);sc(114);eq(3,0);
    imm(8,count);emit(0x80000000|(10<<21)|(8<<16));eq(10,2);
    mr(3,28);li(4,0);sc(92);eq(3,0);
    mr(3,28);sc(93);eq(3,0);
    mr(3,28);li(4,1500);sc(92);eq(3,0x8001000b);
    mr(3,28);li(4,1);sc(94);eq(3,0);
    mr(3,28);sc(93);eq(3,0); // leave zero for the two-PPU exchange
    imm(3,base+0x770);imm(4,base+0x790);mr(5,28);li(6,500);imm(7,65536);li(8,1);li(9,0);
    emit(0x48000001|((0x8c0-pc)&0x03fffffc));eq(3,0);
    mr(3,28);li(4,0);sc(92);eq(3,0); // only the child posts this permit
    imm(8,base+0x770);emit(0x80000000|(3<<21)|(8<<16)|4);imm(4,base+0x780);sc(44);eq(3,0);
    imm(8,base+0x780);emit(0x80000000|(10<<21)|(8<<16)|4);eq(10,57);
    mr(3,28);sc(91);eq(3,0);
    mr(3,28);sc(93);eq(3,0x80010005);
    li(3,42);sc(3);assert.ok(pc<fail);pc=fail;li(3,19);sc(3);
    pc=0x800;li(4,1);sc(94);eq(3,0);li(3,57);sc(41);
    const f=path.join(dir,'private-semaphore.elf');fs.writeFileSync(f,b);
    for(const jit of ['0','1']) {
        const r=spawnSync(exe,['--elf',f],{cwd:dir,env:{...process.env,NOVA_JIT:jit},encoding:'utf8',timeout:15000});
        assert.ifError(r.error);assert.equal(r.status,0,r.stderr);assert.match(r.stdout,/^PPU exit: 42\r?$/m);
    }
    console.log('Private semaphore PPC64 guest: create, post, wait, trywait, finite deadline, two-PPU handoff/join, getvalue, destroy in JIT and interpreter.');
}finally{fs.rmSync(dir,{force:true,recursive:true});}

'use strict';
// Self-authored PPC64 BE guest using the public PSL1GHT sysThreadCreate ABI.
// The guest, not the harness, consumes guest RAM, checks ENOMEM, frees RAM,
// retries creation and joins the initialized child via the production frontend.
const assert = require('node:assert/strict');
const {spawnSync} = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const [exe] = process.argv.slice(2);
const elf = Buffer.alloc(0x1000);
const w = (a,v) => elf.writeUInt32BE(v >>> 0,a);
const start=0x100, child=0x600, fail=0x650, prx=0x700, imp=0x740;
const name=0x800, nids=0x820, table=0x840, stubs=0x860, opd=0x880;
const info=0x900, big=0x910, tid=0x918, ret=0x920;
let pc=start;
function emit(x) { w(pc,x); pc+=4; }
function li(r,n) { emit(0x38000000 | r<<21 | (n&65535)); }
function lw(r,a,b=0) { emit(0x80000000 | r<<21 | b<<16 | (a&65535)); }
function st(r,a,b=0) { emit(0x90000000 | r<<21 | b<<16 | (a&65535)); }
function syscall(n) { li(11,n); emit(0x44000002); }
function call(index) { emit(0x48000001 | ((stubs+4*index-pc)&0x03fffffc)); }
function eq(r,v) {
    emit(0x6c000000 | r<<21 | 12<<16 | (v>>>16)); // xoris r12,r,high
    emit(0x280c0000 | (v&65535));                  // cmplwi r12,low
    emit(0x40820000 | ((fail-pc)&0xfffc));          // bne fail
}
function create() {
    li(3,tid); li(4,opd); li(5,0); li(6,1001); li(7,0x4000); li(8,1); li(9,0); call(1);
}
w(0,0x7f454c46); w(4,0x02020100); w(16,0x00020015); w(20,1);
w(28,start); w(36,64); w(52,0x00400038); w(56,0x00030000);
w(64,1); w(68,7); w(100,elf.length); w(108,elf.length);
w(176,7); w(180,4); w(196,0xa00); w(220,16); w(228,16); // explicit .tbss template
w(120,0x60000002); w(140,prx); w(164,32);
w(prx,32); w(prx+4,0x1b434cec); w(prx+24,imp); w(prx+28,imp+44);
w(imp,0x2c000001); w(imp+4,3); w(imp+16,name); w(imp+20,nids); w(imp+24,table);
elf.write('sysPrxForUser',name);
[0x744680a2,0x24a1ea07,0x13b1aada].forEach((id,i)=>{
    w(nids+4*i,id); w(table+4*i,stubs+4*i); w(stubs+4*i,0x4e800020);
});
w(opd,child); w(tid,0xfedcba98); w(tid+4,0x76765454);
call(0); li(8,17); st(8,-0x7000,13);       // main's private TLS
li(3,info); syscall(352); eq(3,0); lw(3,info+4);
emit(0x3c63ffff);                           // addis r3,r3,-1: leave exactly one 64 KiB granule
li(4,0x200); li(5,big); syscall(348); eq(3,0);
create(); eq(3,0x80010004);                // stack fits, child TLS does not
lw(8,tid); eq(8,0xfedcba98); lw(8,tid+4); eq(8,0x76765454);
li(3,info); syscall(352); eq(3,0); lw(8,info+4); eq(8,65536);
lw(8,-0x7000,13); eq(8,17);                // parent r13 and memory preserved
lw(3,big); syscall(349); eq(3,0);
create(); eq(3,0); lw(3,tid+4); li(4,ret); call(2); eq(3,0);
lw(8,ret+4); eq(8,42); lw(8,-0x7000,13); eq(8,17);
li(3,42); syscall(3);
pc=child; lw(8,-0x7000,13); eq(8,0); li(8,23); st(8,-0x7000,13); li(3,42); syscall(41);
pc=fail; li(3,35); syscall(3);
const dir = fs.mkdtempSync(path.join(os.tmpdir(),'nova-thread-init-'));
try {
    const file = path.join(dir,'thread-init.elf');
    fs.writeFileSync(file,elf);
    const env={...process.env};
    for(const k of Object.keys(env)) if(/^NOVA_/i.test(k)) delete env[k];
    const failures=[];
    for(const jit of ['0','1']) {
        const r=spawnSync(exe,['--elf',file],{encoding:'utf8',timeout:10000,env:{...env,NOVA_JIT:jit}});
        if(r.error || r.status!==0 || !/^PPU exit: 42\r?$/m.test(r.stdout))
            failures.push(`JIT=${jit}, status=${r.status}: ${r.error||''}${r.stdout}${r.stderr}`);
        else console.log(`JIT=${jit}: PPU exit: 42`);
    }
    assert.equal(failures.length,0,failures.join('\n'));
} finally {
    fs.unlinkSync(path.join(dir,'thread-init.elf'));
    fs.rmdirSync(dir);
}

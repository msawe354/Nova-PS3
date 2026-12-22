'use strict';
const assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process');
const env={...process.env};
for(const k of Object.keys(env)) if(/^NOVA_/i.test(k)) delete env[k];
const flags=['--target=powerpc64-none-elf','-mcpu=ppc64','-mabi=elfv2','-ffreestanding','-fno-builtin',
    '-fno-pic','-fno-stack-protector','-fno-vectorize','-fno-slp-vectorize'];
function runner(dir) {return function run(exe,args,extra={},timeout=10000) {
    const r=spawnSync(exe,args,{cwd:dir,env:{...env,...extra},encoding:'utf8',timeout});
    assert.equal(r.error,undefined);assert.equal(r.status,0,r.stderr);
    return r;
};}
module.exports={flags,runner};

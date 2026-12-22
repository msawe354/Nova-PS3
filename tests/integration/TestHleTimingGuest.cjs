'use strict';
const assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process');
const [core,fixture]=process.argv.slice(2);
for(const flag of [undefined,'0','1']) {
    const env={...process.env};
    for(const k of Object.keys(env)) if(/^NOVA_/i.test(k)) delete env[k];
    if(flag!==undefined) env.NOVA_HLE_TIMING=flag;
    const r=spawnSync(core,['--elf',fixture],{env,encoding:'utf8',timeout:5000});
    assert.equal(r.error,undefined);
    assert.equal(r.status,0);assert.match(r.stdout,/^PPU exit: 42\r?$/m);
    const lines=r.stderr.split(/\r?\n/).filter(s=>s.startsWith('NOVA_HLE_TIMING '));
    if(flag!=='1') {assert.deepEqual(lines,[]);continue;}
    assert.equal(lines.length,1);
    const match=/^NOVA_HLE_TIMING calls=(\d+) exceptions=(\d+) inclusive_ns=(\d+) exclusive_ns=(\d+) max_call_ns=(\d+) max_depth=(\d+)$/.exec(lines[0]);
    assert.ok(match);
    const [calls,errors,incl,excl,longest,depth]=match.slice(1).map(BigInt);
    assert.ok(calls>0n);assert.equal(errors,0n);assert.equal(depth,1n);
    assert.equal(excl,incl);assert.ok(longest<=incl);
}

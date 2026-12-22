'use strict';
const assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process');
const [nova,...fixtures]=process.argv.slice(2);
assert.equal(fixtures.length,2);
for(const elf of fixtures) for(const jit of ['0','1']) {
    const env={...process.env,NOVA_JIT:jit,NOVA_FRAME_STATS:'1'};
    for(const key of ['NOVA_WINDOW','NOVA_AUDIO','NOVA_CAPTURE_FRAME','NOVA_CAPTURE_SERIES']) delete env[key];
    const p=spawnSync(nova,['--elf',elf],{env,encoding:'utf8',timeout:10000});
    const out=p.stdout+p.stderr;
    assert.equal(p.error,undefined,out);assert.equal(p.status,0,out);
    assert.match(p.stdout,/^PPU exit: 42\r?$/m,out);
    assert.doesNotMatch(out,/Validation Error|Stopped at PC=/);
    const flips=p.stderr.split(/\r?\n/).filter(l=>l.startsWith('NOVA_FRAME_TICK '));
    assert.equal(flips.length,2,out);
    for(const flip of flips) assert.match(flip,/^NOVA_FRAME_TICK [0-9]+ 1$/);
}
console.log('Open paired and split PPC64 lighting shaders: same two guest draws, pixels and callbacks, JIT off/on.');

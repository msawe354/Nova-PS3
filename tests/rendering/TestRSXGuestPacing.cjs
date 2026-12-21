'use strict';
const assert = require('node:assert/strict');
const {spawnSync} = require('node:child_process');
const {frameMetrics} = require('../../scripts/frame_metrics.cjs');

const [core,paced,immediate,reporter] = process.argv.slice(2);
const env={...process.env,NOVA_FRAME_STATS:'1'};
for (const key of ['NOVA_WINDOW','NOVA_CAPTURE_FRAME','NOVA_CAPTURE_SERIES','NOVA_TRACE','NOVA_AUDIO',
    'NOVA_TRACE_FIFO','NOVA_HLE_PROFILE','NOVA_JIT_STATS','NOVA_JIT']) delete env[key];

function runGuest(file,expected) {
    const r=spawnSync(core,['--elf',file],{env,encoding:'utf8',timeout:25000});
    assert.equal(r.error,undefined);
    assert.equal(r.status,0,r.stderr);
    // nova's outer exit code alone does not describe the guest exit status.
    assert.match(r.stdout,/^PPU exit: 42\r?$/m);
    assert.doesNotMatch(r.stderr,/Validation Error/);
    const ticks=r.stderr.split(/\r?\n/).filter(line=>line.startsWith('NOVA_FRAME_TICK '));
    assert.equal(ticks.length,expected);
    for(let i=0;i<ticks.length;i++)
        assert.match(ticks[i],new RegExp(`^NOVA_FRAME_TICK [0-9]+ ${1-i%2}$`));
    return ticks;
}
function checkCadence(data) {
    assert.equal(data.status,'measured');
    assert.equal(data.warmupSeconds,1);
    assert.equal(data.sampleSeconds,4);
    // Tolerate missed vblanks on shared hosts. This is not an FPS target test.
    assert.ok(data.guestFlipRateHz>=30 && data.guestFlipRateHz<=63,JSON.stringify(data));
    assert.ok(Math.abs(data.flips-2*data.drawFlips)<=1,JSON.stringify(data));
    assert.ok(data.drawFlipIntervalCount>=58,JSON.stringify(data));
    assert.ok(data.drawFlipIntervalP50Ms>=23 && data.drawFlipIntervalP50Ms<=76,JSON.stringify(data));
    assert.ok(data.drawFlipIntervalP50Ms<=data.drawFlipIntervalP95Ms);
    assert.ok(data.drawFlipIntervalP95Ms<=data.drawFlipIntervalP99Ms);
    assert.ok(data.drawFlipIntervalP99Ms<=250,JSON.stringify(data));
}

const fast=runGuest(immediate,8);
const fastMetrics=frameMetrics(0,1);
for(const tick of fast) fastMetrics.tick(tick);
if(!fastMetrics.covered()) {
    assert.equal(fastMetrics.summary().status,'incomplete-window');
    assert.equal(fastMetrics.summary().drawFlipRateHz,null);
}
const ticks=runGuest(paced,360);
const captured=frameMetrics(1,4);
for(const tick of ticks) assert.ok(captured.tick(tick));
checkCadence(captured.summary());
const r=spawnSync(process.execPath,[reporter,paced,'1','4',core],{env,encoding:'utf8',timeout:13000});
assert.equal(r.error,undefined);
assert.equal(r.status,0,r.stderr || r.stdout);
const data=JSON.parse(r.stdout);
checkCadence(data);
assert.equal(data.stop,'sample-finished');
assert.ok(!r.stdout.includes('rsx-paced-fixture'));
console.log(JSON.stringify({
    workload:'original PPC64 synthetic, no game; 128x72, one draw every two VSYNC flips',
    immediate:{flips:8,drawFlips:4}, finitePaced:{flips:360,drawFlips:180}, sample:data
}));

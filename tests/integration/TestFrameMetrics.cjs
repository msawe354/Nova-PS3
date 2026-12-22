'use strict';
const assert = require('node:assert/strict');
const {frameMetrics} = require('../../scripts/frame_metrics.cjs');
const feed = (m, times) => times.forEach(([us,draw])=>{
    assert.equal(m.tick(`NOVA_FRAME_TICK ${us} ${draw}`),true);
});
const m=frameMetrics(1,1);
assert.equal(m.tick('vulkan draw vertices=666 textured=1'),false);
feed(m,[[100,1],[999999,1],[1000100,0],[1010100,1],[1040100,0],[1043433,1],[1076766,1]]);
assert.equal(m.summary().status,'incomplete-window');
assert.equal(m.summary().drawFlipRateHz,null);
assert.equal(m.summary().drawFlipIntervalCount,null);
feed(m,[[2000100,1]]);
assert.equal(m.summary().status,'measured');
assert.equal(m.summary().drawFlips,3);
assert.equal(m.summary().drawFlipIntervalCount,2);
assert.equal(m.summary().flips,5);
assert.equal(m.summary().drawFlipRateHz,3);
assert.equal(m.summary().drawFlipIntervalP95Ms,33.333);
assert.equal(m.summary().trailingWithoutDrawMs,923.334);
const duplicate=frameMetrics(0,2);
feed(duplicate,[[401,0],[402,0],[2000401,0]]);
assert.equal(duplicate.summary().status,'no-draw-flips');
assert.equal(duplicate.summary().guestFlipRateHz,1);
assert.equal(duplicate.summary().drawFlipRateHz,0);
assert.equal(duplicate.summary().drawFlipIntervalP95Ms,null);
assert.equal(duplicate.summary().drawFlipIntervalCount,0);
const disorder=frameMetrics(0,1);
feed(disorder,[[300,1],[299,0],[1000300,1]]);
assert.equal(disorder.summary().status,'invalid-telemetry');
assert.equal(disorder.summary().drawFlipRateHz,null);
assert.equal(frameMetrics(0,1).summary().status,'no-flips');

// A reserved-but-corrupt tick must not disappear into unrelated process logs.
for(const broken of ['NOVA_FRAME_TICK','NOVA_FRAME_TICK 17 2','NOVA_FRAME_TICK -1 0',
    'NOVA_FRAME_TICK 12345678901234567 0','NOVA_FRAME_TICK\t40 1','NOVA_FRAME_TICK 10 1 trailing']) {
    for(const beforeValid of [false,true]) {
        const tracker=frameMetrics(0,1);
        if(!beforeValid) feed(tracker,[[0,1]]);
        assert.equal(tracker.tick(broken),true);
        assert.equal(tracker.failed(),true);
        if(beforeValid) feed(tracker,[[0,1]]);
        feed(tracker,[[1000000,0]]);
        const s=tracker.summary();
        assert.equal(s.status,'invalid-telemetry');
        assert.equal(s.drawFlipRateHz,null);
        assert.equal(s.drawFlipIntervalP95Ms,null);
    }
}
const other=frameMetrics(0,1);
assert.equal(other.tick('NOVA_FRAME_TICKER active'),false);
assert.equal(other.failed(),false);
const unsafeEnd=frameMetrics(0,1);
feed(unsafeEnd,[[Number.MAX_SAFE_INTEGER-2,1]]);
assert.equal(unsafeEnd.summary().status,'invalid-telemetry');

// Exercise the real reporter's line reader and child lifecycle. Only substitute
// its emulator executable, with a bounded portable Node child that emits one bad tick.
const {spawnSync}=require('node:child_process');
const reporter=require.resolve('../../scripts/measure_frames.cjs');
const fake="console.error('NOVA_FRAME_TICK 1 broken'); setTimeout(()=>{},1500)";
const shim=`
const cp=require('node:child_process'), original=cp.spawn;
cp.spawn=(exe,args,options)=>original(process.execPath,['-e',${JSON.stringify(fake)}],options);
process.argv=[process.execPath,${JSON.stringify(reporter)},${JSON.stringify(__filename)},'0','1',process.execPath];
require(${JSON.stringify(reporter)});
`;
const rejected=spawnSync(process.execPath,['-e',shim],{encoding:'utf8',timeout:7000});
assert.equal(rejected.error,undefined);
assert.equal(rejected.status,1);
const report=JSON.parse(rejected.stdout);
assert.equal(report.status,'invalid-telemetry');
assert.equal(report.stop,'invalid-telemetry');
assert.equal(report.guestFlipRateHz,null);

// Slowest-fraction lows are reciprocal mean intervals, not percentiles.
function sampleIntervals(increments) {
    const m=frameMetrics(0,2);
    let timestamp=0;
    feed(m,[[0,1]]);
    for(const us of increments) {timestamp+=us;feed(m,[[timestamp,1]]);}
    feed(m,[[2000000,0]]);return m.summary();
}
const tail=sampleIntervals([...Array(990).fill(1000),...Array(9).fill(5000),10000]);
assert.deepEqual(tail.drawFlipSlowest1Pct,{intervals:10,meanMs:5.5,equivalentHz:181.818});
assert.deepEqual(tail.drawFlipSlowest0p1Pct,{intervals:1,meanMs:10,equivalentHz:100});
const justEnough=sampleIntervals([...Array(99).fill(1000),10000]);
assert.deepEqual(justEnough.drawFlipSlowest1Pct,{intervals:1,meanMs:10,equivalentHz:100});
assert.equal(justEnough.drawFlipSlowest0p1Pct,null);
assert.equal(sampleIntervals(Array(99).fill(1000)).drawFlipSlowest1Pct,null);
assert.equal(sampleIntervals(Array(999).fill(1000)).drawFlipSlowest0p1Pct,null);
assert.equal(sampleIntervals(Array(100).fill(0)).drawFlipSlowest1Pct.equivalentHz,null);
assert.equal(frameMetrics(0,1).summary().drawFlipSlowest1Pct,null);

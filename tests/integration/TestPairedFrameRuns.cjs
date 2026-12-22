'use strict';
const assert=require('node:assert/strict');
const {ranges,normalize,order,summarize,preflight}=require('../../scripts/bench_open_frames.cjs');
assert.deepEqual(ranges([9,2,3,7]),{min:2,median:5,max:9});
assert.deepEqual(ranges([9,4,6]),{min:4,median:6,max:9});
assert.throws(()=>ranges([]));assert.throws(()=>ranges([NaN]));
assert.deepEqual([order(0),order(1),order(2)],[['A','B'],['B','A'],['A','B']]);
const good={status:'measured',stop:'sample-finished',warmupSeconds:1,sampleSeconds:4,
    flips:240,drawFlips:120,drawFlipRateHz:30,drawFlipIntervalCount:119,
    drawFlipIntervalP50Ms:33,drawFlipIntervalP95Ms:36,drawFlipIntervalP99Ms:40,unlisted:'ignored'};
const clean=normalize(good);
assert.equal(clean.unlisted,undefined);
for(const patch of [{status:'no-flips'},{stop:'sample-timeout'},{sampleSeconds:8},{flips:250},
    {drawFlipIntervalCount:118},{drawFlipRateHz:29},{drawFlipIntervalP95Ms:42},{drawFlips:-1}])
    assert.throws(()=>normalize({...good,...patch}));
const records=[{A:clean,B:{...clean,drawFlipIntervalP95Ms:38}},
    {A:{...clean,drawFlipIntervalP95Ms:39},B:clean}];
assert.deepEqual(summarize(records).drawFlipIntervalP95Ms.pairedBMinusA,{min:-3,median:-.5,max:2});
const ticks=Array.from({length:360},(_,i)=>'NOVA_FRAME_TICK '+i+' '+(1-i%2)).join('\n');
preflight('PPU exit: 42\r\n',ticks);
for(const [out,err] of [['PPU exit: 0',ticks],['PPU exit: 42',ticks.replace('0 1','0 0')],
    ['PPU exit: 42',ticks+'\nValidation Error'],['PPU exit: 42','']]) assert.throws(()=>preflight(out,err));

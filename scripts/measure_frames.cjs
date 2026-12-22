// Measure guest buffer-flip timing, not unique game frames, host refresh or FPS certification.
'use strict';
const {spawn} = require('node:child_process');
const {createInterface} = require('node:readline');
const {statSync} = require('node:fs');
const path = require('node:path');
const {frameMetrics} = require('./frame_metrics.cjs');
const [input,warmup='45',duration='30',core] = process.argv.slice(2);
if (!input || !/^\d{1,3}$/.test(warmup) || +warmup>480 ||
    !/^\d{1,3}$/.test(duration) || +duration<1 || +duration>120) {
    console.error('Usage: node scripts/measure_frames.cjs GAME [warmup 0..480 s] [sample 1..120 s] [CORE]');
    process.exit(2);
}
const target = statSync(input,{throwIfNoEntry:false});
if (!target || !(target.isDirectory() || target.isFile())) {
    console.error('Input does not name an existing file or disc directory.');
    process.exit(2);
}
const fallback = process.platform==='win32' ? '../build/NOVA/nova.exe' : '../build/nova';
const exe = path.resolve(core ?? path.resolve(__dirname,fallback));
const env = {...process.env,NOVA_FRAME_STATS:'1'};
for (const key of ['NOVA_TRACE','NOVA_TRACE_FIFO','NOVA_TRACE_MODULE','NOVA_SPU_TRACE',
                   'NOVA_HLE_PROFILE','NOVA_CAPTURE_FRAME','NOVA_CAPTURE_SERIES']) delete env[key];
const proc = spawn(exe,[target.isFile()?'--elf':'--boot',path.resolve(input)],{
    cwd:path.dirname(exe),env,stdio:['ignore','ignore','pipe']
});
const metrics = frameMetrics(+warmup,+duration);
let stop;
const terminate = reason => {
    if (!stop && proc.kill()) stop = reason;
};
let timer = setTimeout(()=>terminate('startup-timeout'),180000);
createInterface({input:proc.stderr,crlfDelay:Infinity}).on('line',line=>{
    const started = metrics.started();
    if (!metrics.tick(line)) return;
    if (metrics.failed()) { terminate('invalid-telemetry'); return; }
    if (!started && metrics.started()) {
        clearTimeout(timer);
        timer = setTimeout(()=>terminate('sample-timeout'),(+warmup + +duration + 2) * 1000);
    }
    if (metrics.covered()) terminate('sample-finished');
});
proc.on('error',()=>{stop='process-error';});
proc.on('close',(code,signal)=>{
    clearTimeout(timer);
    const result = metrics.summary();
    console.log(JSON.stringify({...result, stop:stop??'process-exit', exitCode:code, signaled:signal!==null}));
    if (result.status!=='measured') process.exitCode=1;
});

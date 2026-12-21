// Local bounded boot. No raw logs, input path, registers or images in output.
const {spawn} = require('node:child_process');
const path = require('node:path');
const fs = require('node:fs');
const {createInterface} = require('node:readline');
const {performance} = require('node:perf_hooks');
const [input,seconds='30',mode='default',core] = process.argv.slice(2);
if (!input || !/^\d+$/.test(seconds) || +seconds<1 || +seconds>600 ||
    !['default','paced'].includes(mode)) {
    console.error('Usage: node scripts/measure_boot.cjs GAME [1..600] [default|paced] [CORE]');
    process.exit(2);
}
const exe = core ? path.resolve(core) : path.resolve(__dirname,'../build/NOVA/nova.exe');
const env = {...process.env,NOVA_TRACE_MODULE:'cellSpurs',NOVA_TRACE_FIFO:'1'};
delete env.NOVA_SPU_TRACE;
delete env.NOVA_TRACE;
if (mode==='paced') env.NOVA_SPURS_PACE_IDLE='1';
else delete env.NOVA_SPURS_PACE_IDLE;
const start = performance.now();
const flag=fs.statSync(input,{throwIfNoEntry:false})?.isFile()?'--elf':'--boot';
const limit=flag==='--elf'?'1000000':(env.NOVA_DISC_BUDGET??'100000000');
if(!/^\d+$/.test(limit) || +limit<1 || +limit>1_000_000_000) {
    console.error('Invalid NOVA_DISC_BUDGET');
    process.exit(2);
}
const proc = spawn(exe,[flag,path.resolve(input)],{
    cwd:path.dirname(exe),env,windowsHide:true,stdio:['ignore','pipe','pipe']
});
const result = {mode,seconds:+seconds,budget:+limit,enteredPPU:false,exitedPPU:false,queuePushes:0,
    eventWaitCalls:0,vertexUploads:0,inlineUploads:0,vulkanDraws:0,decodedVertices:0,
    texturedDraws:0,presents:0,scanouts:0,uniform:0,nonuniform:0,stop:'unknown'};
const timer = setTimeout(()=>{
    if (proc.kill()) result.stop='time-limit';
},+seconds*1000);
proc.on('error',()=>{result.stop='process-error';});
for(const input of [proc.stdout,proc.stderr]) {
    const lines=createInterface({input,crlfDelay:Infinity});
    lines.on('line',line=>{
        if(line.startsWith('PPU entry ')) result.enteredPPU=true;
        if(line.startsWith('PPU exit: ')) result.exitedPPU=true;
        if(line==='vulkan present') result.presents++;
        const draw=/^vulkan draw vertices=(\d{1,5}) textured=([01])$/.exec(line);
        if(draw) {
            result.vulkanDraws++;
            result.decodedVertices+=Number(draw[1]);
            result.texturedDraws+=Number(draw[2]);
        }
        if(/^cellSpurs 8a85674d .* result=00000000$/.test(line)) result.queuePushes++;
        if(/^cellSpurs 373523d4 /.test(line)) result.eventWaitCalls++;
        if(/^IO [0-9a-f]{8} method=0b[89ab][0-9a-f] count=/.test(line)) result.vertexUploads++;
        if(/^IO [0-9a-f]{8} method=(?:a[4-9a-f]|b[0-9a-f])[0-9a-f]{2} count=/.test(line)) result.inlineUploads++;
        const scan=/^scanout buffer=\d+ bytes=\d+ uniform=([01])$/.exec(line);
        if(scan) {
            result.scanouts++;
            if(scan[1]==='1') result.uniform++;
            else result.nonuniform++;
        }
        if(/^NOVA PS3: (PPU instruction limit|SPURS event wait exhausted instruction budget)/.test(line))
            result.stop='instruction-limit';
        if(/^NOVA PS3: unresolved import /.test(line)) result.stop='missing-import';
        if(/^NOVA PS3: (?:invalid|unmapped|incomplete) GCM /.test(line)) {
            result.stop='invalid-command';
            result.subsystem='GCM';
        }
        if(/^NOVA PS3: unsupported /.test(line)) {
            result.stop='unsupported-operation';
            const kind=/^NOVA PS3: unsupported (SPURS|SPU|MFC|PPU|VMX|LV2|RSX|GCM|FIFO|PRX)\b/.exec(line);
            if(kind) result.subsystem=kind[1];
            const command=/^NOVA PS3: unsupported GCM method 0x([0-9a-f]{1,4})$/.exec(line);
            if(command) result.method='0x'+command[1];
        }
    });
}
proc.on('close',code=>{
    clearTimeout(timer);
    if(result.stop==='unknown') result.stop=code===0?'exit':'error';
    result.elapsedMs=Math.round(performance.now()-start);
    console.log(JSON.stringify(result));
    if(!result.enteredPPU || (result.stop!=='time-limit' && code!==0)) process.exitCode=1;
});

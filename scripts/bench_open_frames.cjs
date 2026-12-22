// Repeated paired measurement of our generated open RSX workload. No game path is accepted.
'use strict';
const {spawnSync}=require('node:child_process');
const fs=require('node:fs'), os=require('node:os'), path=require('node:path');
const {createHash}=require('node:crypto');
const {parseFrameTick}=require('./frame_metrics.cjs');
const digest=file=>createHash('sha256').update(fs.readFileSync(file)).digest('hex');
const fields=['drawFlipRateHz','drawFlipIntervalP50Ms','drawFlipIntervalP95Ms','drawFlipIntervalP99Ms'];
const round=n=>Math.round(n*1000)/1000;
function ranges(values) {
    const v=[...values].sort((a,b)=>a-b), n=v.length;
    if(!n||!v.every(Number.isFinite)) throw Error('Invalid distribution');
    return {min:v[0],median:round((v[(n-1)>>1]+v[n>>1])/2),max:v[n-1]};
}
function normalize(r) {
    if(!r||r.status!=='measured'||r.stop!=='sample-finished'||r.warmupSeconds!==1||r.sampleSeconds!==4||
        !Number.isSafeInteger(r.flips)||!Number.isSafeInteger(r.drawFlips)||r.drawFlips<2||
        r.flips<r.drawFlips||Math.abs(r.flips-2*r.drawFlips)>1||
        r.drawFlipIntervalCount!==r.drawFlips-1||r.drawFlipRateHz!==round(r.drawFlips/4)||
        !fields.every(k=>Number.isFinite(r[k])&&r[k]>=0)||
        r.drawFlipIntervalP50Ms>r.drawFlipIntervalP95Ms||r.drawFlipIntervalP95Ms>r.drawFlipIntervalP99Ms)
        throw Error('Incomplete or inconsistent synthetic sample');
    return Object.fromEntries(['flips','drawFlips','drawFlipIntervalCount',...fields].map(k=>[k,r[k]]));
}
function preflight(out,err) {
    const exits=out.split(/\r?\n/).filter(line=>/^PPU exit:/.test(line));
    if(exits.length!==1||exits[0]!=='PPU exit: 42'||/Validation Error/i.test(err))
        throw Error('Guest oracle failed');
    let count=0,last;
    for(const line of err.split(/\r?\n/)) {
        const tick=parseFrameTick(line);
        if(tick===undefined) continue;
        if(tick===null||(last!==undefined&&tick.us<last)||tick.draw!==(count%2===0))
            throw Error('Guest draw/flip oracle failed');
        last=tick.us;
        ++count;
    }
    if(count!==360) throw Error('Guest draw/flip oracle failed');
}
const order=i=>i%2?['B','A']:['A','B'];
function summarize(pairs) {
    return Object.fromEntries(fields.map(k=>[k,{
        A:ranges(pairs.map(p=>p.A[k])), B:ranges(pairs.map(p=>p.B[k])),
        pairedBMinusA:ranges(pairs.map(p=>round(p.B[k]-p.A[k])))
    }]));
}
function run(args) {
    if(args.length<3||args.length>4||!(/^[2-8]$/.test(args[3]??'3'))) throw Error('Usage: node scripts/bench_open_frames.cjs FIXTURE_GENERATOR NOVA_A NOVA_B [pairs 2..8]');
    const [gen,a,b]=args.slice(0,3).map(s=>path.resolve(s)), pairs=Number(args[3]??3);
    const environment={...process.env};
    for(const k of Object.keys(environment)) if(/^NOVA_/i.test(k)) delete environment[k];
    const dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-open-paired-'));
    const call=(exe,argv,timeout,phase,overrides={})=>{
        const r=spawnSync(exe,argv,{cwd:dir,env:{...environment,...overrides},encoding:'utf8',timeout,maxBuffer:1024*1024});
        if(r.error||r.status!==0) throw Error(phase+' failed');
        return r;
    };
    try {
        call(gen,[],10000,'Fixture generation');
        const file=path.join(dir,'rsx-paced-fixture.elf');
        const core={A:a,B:b}, binaries={A:digest(a),B:digest(b)};
        for(const id of ['A','B']) {
            const r=call(core[id],['--elf',file],30000,'Core '+id+' preflight',{NOVA_FRAME_STATS:'1'});
            preflight(r.stdout,r.stderr);
        }
        const records=[];
        for(let i=0;i<pairs;i++) {
            const pair={order:order(i)};
            for(const id of pair.order) {
                const r=call(process.execPath,[path.join(__dirname,'measure_frames.cjs'),file,'1','4',core[id]],20000,'Core '+id+' sample');
                pair[id]=normalize(JSON.parse(r.stdout));
            }
            records.push(pair);
        }
        return {schema:1,workload:'open-rsx-paced-128x72-v1',gameplayFps:null,
            host:{os:process.platform,arch:process.arch,kernel:os.release(),cpu:os.cpus()[0]?.model??null,node:process.version,
                vulkanDevice:'not detected; record device and driver externally'},
            fixtureSha256:digest(file),binarySha256:binaries,preflight:'guest exit 42; 360 flips alternating draw/no draw',
            warmupSeconds:1,sampleSeconds:4,pairs:records,summary:summarize(records)};
    } finally {fs.rmSync(dir,{recursive:true,force:true});}
}
if(require.main===module) {
    try {console.log(JSON.stringify(run(process.argv.slice(2)),null,2));}
    catch(err) {console.error(err instanceof SyntaxError?'Invalid measurement response':err.message);process.exitCode=1;}
}
module.exports={ranges,normalize,order,summarize,preflight};

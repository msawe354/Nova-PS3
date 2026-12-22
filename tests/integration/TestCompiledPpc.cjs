'use strict';
const assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process');
const fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const [cc,ld,core,workload="simulation"]=process.argv.slice(2);
const src=path.join(__dirname,'../fixtures/compiled_ppc');
const dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-c-guest-'));
const env={...process.env};
for(const k of Object.keys(env)) if(/^NOVA_/i.test(k)) delete env[k];
const flags=['--target=powerpc64-none-elf','-mcpu=ppc64','-mabi=elfv2','-ffreestanding','-fno-builtin',
    '-fno-pic','-fno-stack-protector','-fno-vectorize','-fno-slp-vectorize'];
function run(exe,args,extra={}) {
    const r=spawnSync(exe,args,{cwd:dir,env:{...env,...extra},encoding:'utf8',timeout:10000});
    assert.equal(r.error,undefined);assert.equal(r.status,0,r.stderr);
    return r;
}
// Independent host oracle: Math.imul explicitly selects modulo-2^32 multiplication.
function simulation(seed) {
    let pos=[17,12],velocity=[1,-1],edges=[31,23],bins=Array(8).fill(0),hits=0,sum=17;
    for(let n=0;n<257;n++) {
        seed=(Math.imul(1664525,seed)+1013904223)>>>0;
        const axis=seed>>>28;
        if(axis<2) velocity[axis]*=-1;
        for(let a=0;a<2;a++) {
            pos[a]+=velocity[a];
            if(pos[a]<=0||pos[a]>=edges[a]) {velocity[a]*=-1;hits++;}
            pos[a]=Math.min(edges[a],Math.max(0,pos[a]));
        }
        const i=(pos[0]+pos[1])%8;
        bins[i]=(bins[i]+((pos[0]*16)^pos[1]^(seed>>>24)))>>>0;
        sum=Math.imul(sum,33)^bins[i];
    }
    return (sum^(hits<<16)^bins[0]^bins[7])&0x7fffffff;
}
function projection(seed) {
    const tx=(BigInt(seed)-17003n)*6217n, ty=(BigInt(seed)-9231n)*4657n;
    const tiles=Array(4).fill(0n);let score=seed,visible=0;
    for(let p=0;p<193;p++) {
        seed=(Math.imul(seed,1664525)+1013904223)>>>0;
        const x=BigInt(((seed>>>5)&1023)-512),y=BigInt(((seed>>>15)&511)-256),depth=64+((seed>>>22)&1023);
        // BigInt division truncates toward zero, also for negative coordinates.
        const sx=(x*65536n+tx)*512n/(BigInt(depth)*65536n),sy=(y*65536n+ty)*384n/(BigInt(depth)*65536n);
        if(sx < -512n || sx >=512n || sy < -384n || sy >=384n) continue;
        const ix=Number(sx)+512,iy=Number(sy)+384;
        tiles[Math.floor(iy/192)]|=1n<<BigInt((Math.floor(ix/16)+Math.floor(iy/48))%64);
        score=(Math.imul(score,33)+ix*17+iy+depth)>>>0;
        visible++;
    }
    for(const mask of tiles) score=(score+Number(BigInt.asUintN(32,mask ^ (mask>>32n))))>>>0;
    return (score^visible)&0x7fffffff;
}
try {
    assert.ok(['simulation','projection'].includes(workload));
    const expected=workload==='simulation'?simulation:projection;
    const seeds=workload==='simulation'?[1,7,32767]:[7,16381,26791],checksums=seeds.map(expected),native={};
    assert.equal(new Set(checksums).size,seeds.length);
    for(const opt of ['-O0','-O2']) {
        run(cc,[...flags,opt,'-c',path.join(src,workload+'.c'),'-o','sim.o']);
        for(const seed of seeds) {
            run(cc,[...flags,'-DNOVA_SEED='+seed,'-c',path.join(src,'start.S'),'-o','start.o']);
            run(ld,['-m','elf64ppc','--build-id=none','-T',path.join(src,'guest.ld'),'start.o','sim.o','-o','open.elf']);
            const image=fs.readFileSync(path.join(dir,'open.elf'));
            assert.deepEqual([...image.subarray(0,7)],[0x7f,69,76,70,2,2,1]);
            assert.equal(image.readUInt16BE(18),21);
            for(const jit of ['0','1']) {
                const r=run(core,['--elf',path.join(dir,'open.elf')],{NOVA_JIT:jit,NOVA_JIT_STATS:'1'});
                assert.match(r.stdout,new RegExp('^PPU exit: '+expected(seed)+'\\r?$','m'));
                const m=/^PPU native instructions: (\d+); display checks: \d+\r?$/m.exec(r.stderr);
                assert.ok(m,r.stderr);
                const count=Number(m[1]);
                if(jit==='0') assert.equal(count,0);
                if(jit==='1'&&process.arch==='x64') assert.ok(count>0);
                if(jit==='1') native[opt+':'+seed]=count;
            }
        }
    }
    console.log(JSON.stringify({workload:'open freestanding PPC64 C '+workload+' (no graphics or game)',iterations:workload==='simulation'?257:193,
        seeds,checksums,runs:12,jitNativeInstructions:native}));
} finally {fs.rmSync(dir,{recursive:true,force:true});}

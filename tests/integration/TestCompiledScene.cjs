'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {flags,runner}=require('./CompiledGuestTools.cjs');
const [cc,ld,core,mode="motion"]=process.argv.slice(2);
const src=path.join(__dirname,'../fixtures/compiled_rsx');
const dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-compiled-rsx-')),run=runner(dir);
try {
    assert.ok(['motion','pad','paced'].includes(mode));
    const define=mode==='motion'?[]:['-DNOVA_TEST_PAD_SCENE=1'];
    if(mode==='paced') define.push('-DNOVA_TEST_PACED=1');
    const build=(opt,seed,hold)=>{
        run(cc,[...flags,...define,opt,...(hold?['-DNOVA_TEST_HOLD_GEOMETRY=1']:[]),'-c',path.join(src,'scene.c'),'-o','scene.o']);
        run(cc,[...flags,...define,'-DNOVA_SEED='+seed,'-c',path.join(src,'start.S'),'-o','start.o']);
        run(ld,['-m','elf64ppc','--build-id=none','-T',path.join(src,'scene.ld'),'start.o','scene.o','-o','open.elf']);
    };
    let positive=0,draws=0,native=0;
    function independentScanout(id) {
        // The existing capture hook writes the first nonuniform completed flip.
        // Validate its complete palette and coverage independently of the guest's probes.
        const files=fs.readdirSync(dir).filter(f=>/^nova-scanout-\d+\.bmp$/.test(f));
        assert.equal(files.length,1);
        const file=path.join(dir,files[0]),b=fs.readFileSync(file);fs.unlinkSync(file);
        assert.equal(b.subarray(0,2).toString(),'BM');assert.equal(b.readUInt32LE(10),54);
        assert.equal(b.readInt32LE(18),128);assert.equal(b.readInt32LE(22),-72);
        assert.equal(b.readUInt16LE(28),32);assert.equal(b.length,54+128*72*4);
        const bg=0xff102030,color=[0xffff0000,0xff00ff00,0xff0000ff][id],center=[32,96,64][id];
        let filled=0,lo=128,hi=-1;
        for(let i=0;i<128*72;i++) {
            const pix=b.readUInt32LE(54+4*i);
            if(pix===bg) continue;
            assert.equal(pix,color);
            filled++;lo=Math.min(lo,i%128);hi=Math.max(hi,i%128);
        }
        assert.ok(filled>=1250 && filled<=1340,'unexpected triangle area: '+filled);
        assert.ok(lo>=center-25 && lo<=center-22 && hi>=center+21 && hi<=center+24);
        assert.equal(b.readUInt32LE(54+4*(36*128+center)),color);
    }
    function check(jit,guest,expectedTicks,firstId,replay) {
        const args=['--elf',path.join(dir,'open.elf')];
        if(replay) args.push('--pad-replay',replay);
        const r=run(core,args,{NOVA_FRAME_STATS:'1',NOVA_CAPTURE_FRAME:'1',NOVA_JIT_STATS:'1',NOVA_JIT:jit});
        assert.match(r.stdout,new RegExp('^PPU exit: '+guest+'\\r?$','m'));
        assert.doesNotMatch(r.stderr,/Validation Error/i);
        const lines=r.stderr.split(/\r?\n/).filter(l=>l.startsWith('NOVA_FRAME_TICK '));
        assert.equal(lines.length,expectedTicks);
        for(const l of lines) assert.match(l,/^NOVA_FRAME_TICK \d+ 1$/);
        const stats=/^PPU native instructions: (\d+); display checks: \d+\r?$/m.exec(r.stderr);
        assert.ok(stats);
        if(jit==='0') assert.equal(Number(stats[1]),0);
        independentScanout(firstId);
        return Number(stats[1]);
    }
    if(mode==='paced') {
        build('-O2',0,false);
        const replay=path.join(dir,'input.txt');
        const runPaced=(input,code,flips,firstId)=>{
            fs.writeFileSync(replay,'NOVA-PAD-1\n'+input.map(b=>b+' 00\n').join(''));
            const r=run(core,['--elf',path.join(dir,'open.elf'),'--pad-replay',replay],
                {NOVA_FRAME_STATS:'1',NOVA_CAPTURE_FRAME:'1',NOVA_JIT:'1'},30000);
            assert.match(r.stdout,new RegExp('^PPU exit: '+code+'\\r?$','m'));
            assert.doesNotMatch(r.stderr,/Validation Error/i);
            const ticks=r.stderr.split(/\r?\n/).filter(s=>s.startsWith('NOVA_FRAME_TICK '));
            assert.equal(ticks.length,flips);
            for(let i=0;i<flips;i++) assert.match(ticks[i],new RegExp('^NOVA_FRAME_TICK \\d+ '+(1-i%2)+'$'));
            independentScanout(firstId);
            return ticks;
        };
        // Right, left, left, right cycles through R,C,L,C: every draw really moves.
        const ticks=runPaced(Array.from({length:180},(_,i)=>['20','80','80','20'][i%4]),42,360,1);
        const m=require('../../scripts/frame_metrics.cjs').frameMetrics(1,4);
        for(const tick of ticks) m.tick(tick);
        const sample=m.summary();
        assert.equal(sample.status,'measured');
        assert.ok(sample.drawFlips>1 && Math.abs(sample.flips-2*sample.drawFlips)<=1);
        // Neutral causes a real draw and flip but no movement, rejected by the guest.
        runPaced(['00','00'],75,3,2);
        console.log(JSON.stringify({scene:'open compiled interactive triangle, not game',totalFlips:360,
            verifiedDraws:180,positionChangesAfterInitial:179,verifiedRepeatedFlips:180,
            samplePositionChangesPerSecond:sample.drawFlipRateHz,sample,neutralRejected:true,gameplayFps:null}));
    } else if(mode==='pad') {
        const cases=[
            {name:'right-release-left',buttons:['20','00','80'],positions:[1,1,2]},
            {name:'left-release-right',buttons:['80','00','20'],positions:[0,0,2]},
            {name:'neutral',buttons:['00','00','00'],positions:[2,2,2]},
            {name:'both',buttons:['a0','a0','a0'],positions:[2,2,2]},
            {name:'held-right',buttons:['20','20','20'],positions:[1,1,1]}
        ];
        let runs=0;
        for(const opt of ['-O0','-O2']) {
            build(opt,0,false);
            for(const c of cases) {
                const replay=path.join(dir,'input.txt');
                fs.writeFileSync(replay,'NOVA-PAD-1\n'+c.buttons.map(b=>b+' 00\n').join(''));
                const code=100+c.positions.reduce((acc,id)=>acc*3+id,0);
                for(const jit of ['0','1']) {check(jit,code,3,c.positions[0],replay);runs++;}
            }
        }
        console.log(JSON.stringify({scene:'open guest pad to visible triangle positions',runs,
            paths:cases.map(c=>({input:c.name,observedPositions:c.positions})),drawBackedFlips:runs*3,gameplayFps:null}));
    } else {
        for(const opt of ['-O0','-O2']) for(const seed of [0,1,2]) {
        build(opt,seed,false);
        for(const jit of ['0','1']) {native+=check(jit,42,3,seed);positive++;draws+=3;}
    }
    // O2 may not hit the native compiler's hot threshold on this tiny workload.
    if(process.arch==='x64') assert.ok(native>0);
    build('-O2',0,true);check('0',23,2,0);check('1',23,2,0);
    console.log(JSON.stringify({scene:'own PPC64 C guest: moving triangle, 128x72',positiveRuns:positive,
        positiveDrawBackedFlips:draws,staleGeometryRuns:2,staleGeometryGuestExit:23,gameplayFps:null}));
    }
} finally {fs.rmSync(dir,{recursive:true,force:true});}

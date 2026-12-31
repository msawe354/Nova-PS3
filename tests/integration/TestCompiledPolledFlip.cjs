'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {flags,runner}=require('./CompiledGuestTools.cjs');
const [cc,ld,core]=process.argv.slice(2),src=path.join(__dirname,'../fixtures/compiled_rsx');
const dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-polled-flip-')),run=runner(dir);
try {
    run(cc,[...flags,'-O2','-c',path.join(src,'polled_flip.c'),'-o','guest.o']);
    run(cc,[...flags,'-DNOVA_SEED=0','-DNOVA_TEST_POLLED_FLIP=1','-c',path.join(src,'start.S'),'-o','start.o']);
    run(ld,['-m','elf64ppc','--build-id=none','-T',path.join(src,'scene.ld'),'start.o','guest.o','-o','open.elf']);
    for(const jit of ['0','1']) {
        const r=run(core,['--elf',path.join(dir,'open.elf')],{NOVA_JIT:jit,NOVA_CAPTURE_FRAME:'1',NOVA_FRAME_STATS:'1'});
        assert.match(r.stdout,/^PPU exit: 42\r?$/m);
        assert.deepEqual([...r.stderr.matchAll(/^NOVA_FRAME_TICK \d+ (\d+)\r?$/gm)].map(m=>m[1]),['0','0']);
        const captures=fs.readdirSync(dir).filter(f=>/^nova-scanout-\d+\.bmp$/.test(f)).sort();
        assert.equal(captures.length,2);
        for(let id=0;id<2;id++) {
            const f=path.join(dir,captures[id]),b=fs.readFileSync(f);fs.unlinkSync(f);
            assert.equal(b.readInt32LE(18),4);assert.equal(b.readInt32LE(22),-2);assert.equal(b.length,86);
            for(let i=0;i<8;i++) assert.equal(b.readUInt32LE(54+4*i),0xff102030+((id?25:3)*i<<16)+id*0xb00);
        }
    }
    console.log('Two real VSYNC scans per JIT/interpreter run, polled status, FIFO wait, 32 verified pixels; no 3D draws');
} finally {fs.rmSync(dir,{recursive:true,force:true});}

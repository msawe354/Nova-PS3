'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {flags,runner}=require('./CompiledGuestTools.cjs');
const [cc,ld,core]=process.argv.slice(2),src=path.join(__dirname,'../fixtures/compiled_rsx');
const dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-swizzled-panel-')),run=runner(dir);
try {
    run(cc,[...flags,'-O2','-c',path.join(src,'swizzled_panel.c'),'-o','panel.o']);
    for(const mode of [0,1,2]) {
        run(cc,[...flags,'-DNOVA_SEED='+mode,'-c',path.join(src,'start.S'),'-o','start.o']);
        run(ld,['-m','elf64ppc','--build-id=none','-T',path.join(src,'scene.ld'),'start.o','panel.o','-o','open.elf']);
        for(const jit of ['0','1']) {
            const r=run(core,['--elf',path.join(dir,'open.elf')],{NOVA_JIT:jit,NOVA_CAPTURE_FRAME:'1',NOVA_FRAME_STATS:'1'});
            assert.match(r.stdout,/^PPU exit: 42\r?$/m);assert.doesNotMatch(r.stderr,/Validation Error/i);
            assert.equal(r.stderr.split(/\r?\n/).filter(l=>/^NOVA_FRAME_TICK \d+ 1$/.test(l)).length,1);
            const captures=fs.readdirSync(dir).filter(f=>/^nova-scanout-\d+\.bmp$/.test(f));
            assert.equal(captures.length,1);
            const file=path.join(dir,captures[0]),b=fs.readFileSync(file);fs.unlinkSync(file);
            assert.equal(b.subarray(0,2).toString(),'BM');assert.equal(b.readUInt32LE(10),54);
            assert.equal(b.readInt32LE(18),8);assert.equal(b.readInt32LE(22),-4);assert.equal(b.readUInt16LE(28),32);
            assert.equal(b.length,54+32*4);
            for(let y=0;y<4;y++) for(let x=0;x<8;x++)
                assert.equal(b.readUInt32LE(54+4*(8*y+x)),0xff000000+(13+31*x)*65536+(23+53*y)*256);
        }
    }
    console.log('Indexed swizzled panel: ARGB and XRGB targets, zero / nominal pitch, JIT / interpreter, 192 scanout pixels passed');
} finally {fs.rmSync(dir,{recursive:true,force:true});}

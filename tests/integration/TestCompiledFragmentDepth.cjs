'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {flags,runner}=require('./CompiledGuestTools.cjs');
const [cc,ld,core]=process.argv.slice(2),src=path.join(__dirname,'../fixtures/compiled_rsx');
const dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-fragment-depth-')),run=runner(dir);
try {
    run(cc,[...flags,'-O2','-c',path.join(src,'fragment_depth.c'),'-o','depth.o']);
    for(const control of [0,1,2]) {
        run(cc,[...flags,'-DNOVA_SEED='+control,'-c',path.join(src,'start.S'),'-o','start.o']);
        run(ld,['-m','elf64ppc','--build-id=none','-T',path.join(src,'scene.ld'),'start.o','depth.o','-o','open.elf']);
        for(const jit of ['0','1']) {
            const result=run(core,['--elf',path.join(dir,'open.elf')],{NOVA_JIT:jit,NOVA_FRAME_STATS:'1',NOVA_CAPTURE_FRAME:'1'});
            assert.match(result.stdout,new RegExp('^PPU exit: '+(control===1?51:42)+'\\r?$','m'));
            assert.doesNotMatch(result.stderr,/Validation Error/i);
            assert.equal(result.stderr.split(/\r?\n/).filter(l=>/^NOVA_FRAME_TICK \d+ 1$/.test(l)).length,1);
            const frames=fs.readdirSync(dir).filter(f=>/^nova-scanout-\d+\.bmp$/.test(f));
            assert.equal(frames.length,1);
            const file=path.join(dir,frames[0]),b=fs.readFileSync(file);fs.unlinkSync(file);
            assert.equal(b.subarray(0,2).toString(),'BM');assert.equal(b.readUInt32LE(10),54);
            assert.equal(b.readInt32LE(18),8);assert.equal(b.readInt32LE(22),-4);assert.equal(b.readUInt16LE(28),32);
            assert.equal(b.length,54+4*8*4);
            for(let y=0;y<4;y++) for(let x=0;x<8;x++) {
                const reciprocalW=1-(x+.5)/32-(y+.5)/16;
                const channel=Math.round(control===2 ? 255 * 2**(-2*reciprocalW) : 255*(control?reciprocalW:1/reciprocalW)/4);
                // Display BMPs are opaque; the guest checks all four original VRAM channels.
                assert.equal(b.readUInt32LE(54+4*(8*y+x)),0xff000000+channel*0x010101);
            }
        }
    }
    console.log('Generated PPC64 depth guest: RCP, MOV control and exponential fog, JIT and interpreter, 192 scanout pixels passed');
} finally {fs.rmSync(dir,{recursive:true,force:true});}

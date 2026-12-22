'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {flags,runner}=require('./CompiledGuestTools.cjs');
const [cc,ld,core]=process.argv.slice(2),src=path.join(__dirname,'../fixtures/compiled_rsx');
const dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-launcher-blit-')),run=runner(dir);
try {
    run(cc,[...flags,'-O2','-c',path.join(src,'launcher_blit.c'),'-o','blit.o']);
    for(const seed of [0,1]) {
        run(cc,[...flags,'-DNOVA_SEED='+seed,'-c',path.join(src,'start.S'),'-o','start.o']);
        run(ld,['-m','elf64ppc','--build-id=none','-T',path.join(src,'scene.ld'),'start.o','blit.o','-o','open.elf']);
        for(const jit of ['0','1']) {
            const r=run(core,['--elf',path.join(dir,'open.elf')],{NOVA_JIT:jit,NOVA_CAPTURE_FRAME:'1',NOVA_FRAME_STATS:'1'});
            assert.match(r.stdout,/^PPU exit: 42\r?$/m);
            assert.deepEqual([...r.stderr.matchAll(/^NOVA_FRAME_TICK \d+ (\d+)\r?$/gm)].map(m=>m[1]),['0']);
            const captures=fs.readdirSync(dir).filter(f=>/^nova-scanout-\d+\.bmp$/.test(f));
            assert.equal(captures.length,1);
            const name=path.join(dir,captures[0]),b=fs.readFileSync(name);fs.unlinkSync(name);
            assert.equal(b.subarray(0,2).toString(),'BM');assert.equal(b.readUInt32LE(10),54);
            assert.equal(b.readInt32LE(18),1030);assert.equal(b.readInt32LE(22),-4);assert.equal(b.length,54+1030*4*4);
            for(let y=0;y<4;y++) for(let x=0;x<1030;x++) {
                let rgb=0x102030;
                if(!seed||(x>=1020&&x<1029&&y>=1&&y<3)) {
                    const u=seed?x-1015:x;
                    rgb=(((u*23+seed*19)%256)<<16)+((y*41+7)<<8)+((u+y+61*seed)%256);
                }
                assert.equal(b.readUInt32LE(54+4*(y*1030+x)),0xff000000+rgb,'pixel '+x+','+y);
            }
        }
    }
    console.log('Two-tile linear local blits: full and partial, four non-draw flips, 16480 verified scanout pixels');
} finally {fs.rmSync(dir,{recursive:true,force:true});}

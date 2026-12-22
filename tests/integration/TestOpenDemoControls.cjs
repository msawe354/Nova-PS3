'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {runner}=require('./CompiledGuestTools.cjs');
const [core,elf]=process.argv.slice(2);
const dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-demo-controls-')),run=runner(dir);
try {
    for(const [d1,expected] of [['20',1],['80',0],['00',2]]) {
        const replay=path.join(dir,'input.txt');
        fs.writeFileSync(replay,'NOVA-PAD-1\n'+d1+' 00\n08 00\n');
        const r=run(core,['--elf',elf,'--pad-replay',replay],{NOVA_CAPTURE_FRAME:'1',NOVA_FRAME_STATS:'1'});
        assert.match(r.stdout,/^PPU exit: 42\r?$/m);assert.doesNotMatch(r.stderr,/Validation Error/i);
        const ticks=r.stderr.split(/\r?\n/).filter(s=>s.startsWith('NOVA_FRAME_TICK '));
        assert.equal(ticks.length,2);assert.match(ticks[0],/ 1$/);assert.match(ticks[1],/ 0$/);
        const copies=fs.readdirSync(dir).filter(f=>/^nova-scanout-\d+\.bmp$/.test(f));
        assert.equal(copies.length,1);
        const file=path.join(dir,copies[0]),b=fs.readFileSync(file);fs.unlinkSync(file);
        for(let id=0;id<3;id++) assert.equal(b.readUInt32LE(54+4*(36*128+[32,96,64][id])),
            id===expected?[0xffff0000,0xff00ff00,0xff0000ff][id]:0xff102030);
    }
    console.log('Standalone original guest: Start exits, three input routes verified in actual scanout.');
} finally {fs.rmSync(dir,{recursive:true,force:true});}

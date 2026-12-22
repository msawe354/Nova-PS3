'use strict';
const assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process');
const fs=require('node:fs'),path=require('node:path'),os=require('node:os');
const {checkOpenTriangle}=require('./OpenTrianglePixels.cjs');
const [fixture]=process.argv.slice(2);
const dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-sdl-open-demo-'));
const env={...process.env};
for(const k of Object.keys(env)) if(/^NOVA_/i.test(k)) delete env[k];
Object.assign(env,{NOVA_SDL_PAD:'1',NOVA_FRAME_STATS:'1',NOVA_CAPTURE_FRAME:'1',SDL_VIDEODRIVER:'dummy'});
try {
    for(const [route,id] of [['left',0],['right',1],['center',2]]) {
        const r=spawnSync(fixture,[route],{cwd:dir,env,encoding:'utf8',timeout:10000});
        assert.equal(r.error,undefined);
        if(r.status===77){process.exitCode=77;break;}
        assert.equal(r.status,0,r.stderr);
        assert.match(r.stdout,/^PPU exit: 42\r?$/m);
        assert.doesNotMatch(r.stderr,/Validation Error/i);
        const ticks=r.stderr.split(/\r?\n/).filter(s=>s.startsWith('NOVA_FRAME_TICK '));
        assert.equal(ticks.length,2);assert.match(ticks[0],/ 1$/);assert.match(ticks[1],/ 0$/);
        const files=fs.readdirSync(dir).filter(s=>/^nova-scanout-\d+\.bmp$/.test(s));
        assert.equal(files.length,1);const file=path.join(dir,files[0]),b=fs.readFileSync(file);
        checkOpenTriangle(b,id);assert.throws(()=>checkOpenTriangle(b,(id+1)%3));
        fs.unlinkSync(file);
        console.log('SDL route '+route+': compiled ELF exited 42 after Start; first 9216 pixels checked');
    }
} finally {fs.rmSync(dir,{recursive:true,force:true});}

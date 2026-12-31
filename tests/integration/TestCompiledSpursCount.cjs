'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {flags,runner}=require('./CompiledGuestTools.cjs');
const [cc,ld,core]=process.argv.slice(2),dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-spurs-count-'));
try {
    const run=runner(dir),src=path.join(__dirname,'../fixtures');
    run(cc,[...flags,'-c',path.join(src,'spurs_count/ready.S'),'-o','ready.o']);
    run(ld,['-m','elf64ppc','--build-id=none','-T',path.join(src,'compiled_rsx/scene.ld'),'ready.o','-o','ready.elf']);
    for(const jit of ['0','1']) {
        const r=run(core,['--elf',path.join(dir,'ready.elf')],{NOVA_JIT:jit});
        assert.match(r.stdout,/^PPU exit: 42\r?$/m);
    }
    console.log('Compiled open PPC64 guest initializes SPURS and a workload, validates all three ready-count imports; JIT and interpreter exit 42.');
} finally {fs.rmSync(dir,{recursive:true,force:true});}

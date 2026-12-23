'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {flags,runner}=require('./CompiledGuestTools.cjs');
const [cc,ld,core]=process.argv.slice(2),dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-kernel-mutex-'));
try {
    const run=runner(dir),src=path.join(__dirname,'../fixtures');
    run(cc,[...flags,'-c',path.join(src,'lv2_mutex/guest.S'),'-o','guest.o']);
    run(ld,['-m','elf64ppc','--build-id=none','-T',path.join(src,'compiled_rsx/scene.ld'),'guest.o','-o','guest.elf']);
    for(const jit of ['0','1']) {
        const r=run(core,['--elf',path.join(dir,'guest.elf')],{NOVA_JIT:jit});
        assert.match(r.stdout,/^PPU exit: 42\r?$/m);
    }
    console.log('Compiled PPC64: two guest PPUs, ownership, recursive depth, nonowner unlock, timed wait, transfer and join in JIT and interpreter.');
} finally {fs.rmSync(dir,{recursive:true,force:true});}

'use strict';
const assert = require('node:assert/strict');
const {spawnSync} = require('node:child_process');
const {mkdtempSync,rmSync,writeFileSync} = require('node:fs');
const {tmpdir} = require('node:os');
const {join} = require('node:path');

const [core, fixture] = process.argv.slice(2);
const dir = mkdtempSync(join(tmpdir(),'nova-open-menu-'));
const env = {...process.env};
for (const key of ['NOVA_WINDOW','NOVA_AUDIO','NOVA_KEYBOARD','NOVA_CAPTURE_FRAME',
    'NOVA_CAPTURE_SERIES','NOVA_TRACE','NOVA_TRACE_FIFO','NOVA_TRACE_DIALOG','NOVA_HLE_PROFILE',
    'NOVA_JIT_STATS','NOVA_JIT']) delete env[key];
env.NOVA_FRAME_STATS = '1';

function run(button,status,draws,noJit=false) {
    const replay=join(dir,`pad-${button}.txt`);
    writeFileSync(replay,`NOVA-PAD-1\n00 00\n00 00\n00 ${button}\n`);
    const args=['--elf',fixture,'--pad-replay',replay];
    const options={env:noJit?{...env,NOVA_JIT:'0'}:env,encoding:'utf8',timeout:7500};
    const p=spawnSync(core,args,options);
    const output=p.stdout+p.stderr;
    assert.equal(p.error,undefined,output);
    assert.equal(p.status,0,output); // Host success alone is not guest success.
    assert.match(p.stdout,new RegExp(`^PPU exit: ${status}\\r?$`,'m'),output);
    assert.doesNotMatch(output,/Validation Error|Stopped at PC=/);
    const ticks=p.stderr.split(/\r?\n/).filter(line=>line.startsWith('NOVA_FRAME_TICK '));
    assert.equal(ticks.length,draws,output);
    for (const tick of ticks) assert.match(tick,/^NOVA_FRAME_TICK [0-9]+ 1$/);
}

try {
    const check=spawnSync(core,['--check',fixture],{env,encoding:'utf8',timeout:7500});
    assert.equal(check.error,undefined);
    assert.equal(check.status,0,check.stdout+check.stderr);
    assert.match(check.stdout,/modules=4 imports=14 HLE=14 LLE=0 missing=0 invalid=0/);
    run('40',42,2);
    run('40',42,2,true);
    run('20',35,1); // Circle cannot select the guest's New Game action.
    run('00',35,1); // Neither can an unchanged neutral sample.
    console.log('Open guest: dialog begin/reply/end, Cross, red menu and green gameplay marker; negative controls stayed on red.');
} finally {
    rmSync(dir,{recursive:true,force:true});
}

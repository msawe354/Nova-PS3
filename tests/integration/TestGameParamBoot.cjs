'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path'),os=require('node:os');
const {spawnSync}=require('node:child_process');
const {flags,runner}=require('./CompiledGuestTools.cjs');
const [cc,ld,core]=process.argv.slice(2),dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-sfo-boot-'));
const src=path.resolve(__dirname,'../fixtures/game_params'),run=runner(dir);
const leaf=path.join(dir,'PS3_GAME');
const env=Object.fromEntries(Object.entries(process.env).filter(([key])=>!/^NOVA_/i.test(key)));
function manifest(title,defect='') {
    const moon=title==='Open Moon';
    const items=[['TITLE_ID','OPEN00001'],['TITLE',title],['VERSION',moon?'02.36':'01.23'],
        ['APP_VER',moon?'09.87':'01.02'],['PS3_SYSTEM_VER',moon?'04.8000':'03.4100'],
        ['PARENTAL_LEVEL',moon?0:5],['RESOLUTION',moon?8:5]];
    if(title!=='Open Empty' || defect==='reserved') items.push(['SOUND_FORMAT',moon?0x105:0x201]);
    if(defect==='duplicate') items.push(['PARENTAL_LEVEL',2]); // first value is zero for this case
    items.sort(([a],[b])=>a<b?-1:a>b?1:0);
    const entries=Buffer.alloc(16*items.length),keys=[],data=[];
    let k=0,v=0;
    for(let i=0;i<items.length;i++) {
        const [name,value]=items[i],n=Buffer.from(name+'\0'),isInt=typeof value==='number',bad=name==='RESOLUTION';
        const payload=isInt?Buffer.alloc(4):Buffer.from(value+'\0');
        if(isInt) payload.writeUInt32LE(value);
        const p=i*16;
        entries.writeUInt16LE(k,p);entries.writeUInt16LE(isInt&&!(bad&&defect==='type')?0x404:0x204,p+2);
        entries.writeUInt32LE(name==='SOUND_FORMAT'&&defect==='reserved'?0:bad&&defect==='short'?3:payload.length,p+4);
        const padded=(payload.length+3)&~3;
        entries.writeUInt32LE(padded,p+8);entries.writeUInt32LE(v,p+12);
        keys.push(n);k+=n.length;data.push(payload,Buffer.alloc(padded-payload.length));v+=padded;
    }
    const header=Buffer.alloc(20),start=20+entries.length,aligned=(start+k+3)&~3;
    header.writeUInt32LE(0x46535000);header.writeUInt32LE(0x101,4);
    header.writeUInt32LE(start,8);header.writeUInt32LE(aligned,12);header.writeUInt32LE(items.length,16);
    return Buffer.concat([header,entries,...keys,Buffer.alloc(aligned-start-k),...data]);
}
try {
    fs.mkdirSync(path.join(leaf,'USRDIR'),{recursive:true});
    run(cc,[...flags,'-c',path.join(src,'start.S'),'-o','start.o']);
    run(cc,[...flags,'-O2','-c',path.join(src,'boot.c'),'-o','boot.o']);
    const image=path.join(leaf,'USRDIR/EBOOT.BIN');
    run(ld,['-m','elf64ppc','--build-id=none','-T',path.join(src,'boot.ld'),
        'start.o','boot.o','-o',image]);
    assert.deepEqual([...fs.readFileSync(image).subarray(0,7)],[0x7f,69,76,70,2,2,1]); // plain, generated ELF
    for(const [title,code,kind] of [['Open Sun',42],['Open Moon',43],['Open Empty',44],['Open Empty',44,'reserved']]) {
        fs.writeFileSync(path.join(leaf,'PARAM.SFO'),manifest(title,kind));
        const check=spawnSync(core,['--check',dir],{env,encoding:'utf8',timeout:5000});
        assert.equal(check.status,0,check.stdout+check.stderr);
        assert.match(check.stdout,/modules=2 imports=5 HLE=5 LLE=0 missing=0 invalid=0/);
        assert.doesNotMatch(check.stdout,/PPU entry|PPU exit/);
        for(const jit of ['0','1']) {
            const out=run(core,['--boot',dir],{NOVA_JIT:jit}).stdout;
            assert.match(out,new RegExp('^PPU exit: '+code+'\\r?$','m'),out);
        }
    }
    for(const defect of ['duplicate','short','type']) {
        fs.writeFileSync(path.join(leaf,'PARAM.SFO'),manifest('Open Moon',defect));
        const r=spawnSync(core,['--boot',dir],{env,encoding:'utf8',timeout:5000});
        assert.equal(r.error,undefined);assert.equal(r.signal,null);assert.notEqual(r.status,0);
        assert.match(r.stderr,/invalid PARAM.SFO/);assert.doesNotMatch(r.stdout,/PPU entry/);
    }
    console.log('4 generated disc manifests, same plain ELF: import check + 8 guest boots; 3 malformed SFOs refused.');
} finally {fs.rmSync(dir,{recursive:true,force:true});}

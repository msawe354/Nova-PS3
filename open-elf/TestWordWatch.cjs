'use strict';
const assert=require('node:assert/strict'),fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {spawnSync}=require('node:child_process');
const [exe]=process.argv.slice(2),dir=fs.mkdtempSync(path.join(os.tmpdir(),'nova-open-word-'));
const env={...process.env};for(const k of Object.keys(env))if(/^NOVA_/i.test(k))delete env[k];
// Original PPC64 BE ELF: two independent segments, including direct/equal stores,
// one byte store, one LV2 memory query, and a never-observed neighboring canary.
const buf=Buffer.alloc(0x240),put=(at,x)=>buf.writeUInt32BE(x>>>0,at);
put(0,0x7f454c46);put(4,0x02020100);put(16,0x20015);put(20,1);
put(28,0x10000);put(36,64);put(52,0x400038);put(56,2<<16);
function ph(h,flags,off,va,n){put(h,1);put(h+4,flags);put(h+12,off);put(h+20,va);put(h+36,n);put(h+44,n);}
function program(words){ph(64,5,0x100,0x10000,words.length*4);words.forEach((op,i)=>put(0x100+i*4,op));}
ph(120,6,0x220,0x20000,32);put(0x228,0xcafebabe);
const file=path.join(dir,'guest.elf');
function run(word){
  const e={...env,NOVA_JIT:'1',NOVA_JIT_STATS:'1'};
  if(word!==undefined)e.NOVA_OPEN_WATCH_WORD=word;
  const r=spawnSync(exe,['--elf',file],{encoding:'utf8',env:e,timeout:10000});assert.ifError(r.error);return r;
}
try{
  program([
    0x3c800002,0x80640000,0x38600000,0x90640000, // lis r4,2 ; lwz ; store same zero
    0x3860002a,0x90640000,0x80c40000,0x38600000, // stw 42 ; lwz ; li 0
    0x98640003,0x84c40000,0x3860002a,0x94640000, // stb 0 ; lwzu ; stwu 42
    0x80640000,0x3c600002,0x39600160,0x44000002, // lwz ; sys_memory_get_user_memory_size
    0x3860002a,0x39600003,0x44000002]);            // exit(42)
  fs.writeFileSync(file,buf);
  const quiet=run();assert.equal(quiet.status,0,quiet.stderr);assert.match(quiet.stdout,/PPU exit: 42/);
  assert.doesNotMatch(quiet.stderr,/NOVA_OPEN_WORD/);
  const traced=run('0x20000');assert.equal(traced.status,0,traced.stderr);assert.match(traced.stdout,/PPU exit: 42/);
  assert.match(traced.stderr,/PPU native instructions: 0;/);
  const lines=traced.stderr.split(/\r?\n/).filter(line=>line.startsWith('NOVA_OPEN_WORD'));
  const events=lines.slice(0,-1).map(x=>{
    const m=/^NOVA_OPEN_WORD event=([a-z-]+) address=0x20000 thread=1 pc=0x([0-9a-f]+) state=(zero|nonzero) ppu_stores=(\d+)$/.exec(x);
    assert.ok(m,x);return m.slice(1).join(' ');
  });
  assert.deepEqual(events,[
    'initial 10000 zero 0','ppu-read 10004 zero 0','ppu-store 1000c zero 1',
    'ppu-store 10014 nonzero 2','ppu-read 10018 nonzero 2','ppu-changed 10020 zero 2',
    'ppu-read 10024 zero 2','ppu-store 1002c nonzero 3','ppu-read 10030 nonzero 3',
    'syscall-changed 1003c nonzero 3']);
  assert.equal(lines.at(-1),'NOVA_OPEN_WORD summary reads=4 stores=3 changes=4 omitted=0 before_first_ppu_store=1 first_change=ppu-store:1:0x10014 first_store=ppu-store:1:0x1000c');
  assert.doesNotMatch(traced.stderr,/cafebabe/i);
  put(0x220,0x7000001);fs.writeFileSync(file,buf);
  const initialized=run('20000');assert.equal(initialized.status,0,initialized.stderr);
  assert.match(initialized.stderr,/event=initial address=0x20000 thread=1 pc=0x10000 state=nonzero ppu_stores=0/);
  assert.match(initialized.stderr,/event=ppu-read address=0x20000 thread=1 pc=0x10004 state=nonzero ppu_stores=0/);
  put(0x220,0);fs.writeFileSync(file,buf);
  for(const invalid of ['20001','f0000000','hello','0x','20000x','100000000','80000']){
    const r=run(invalid);assert.notEqual(r.status,0);assert.match(r.stderr,/open word watch/);
    assert.doesNotMatch(r.stderr,/NOVA_OPEN_WORD/);
  }
  // Bound event volume without losing totals (70 reads precede a late store).
  program([0x3c800002,0x38c00046,0x7cc903a6,0x80640000,0x4200fffc,0x3860002a,0x90640000,0x39600003,0x44000002]);
  fs.writeFileSync(file,buf);
  const many=run('20000');assert.equal(many.status,0,many.stderr);
  assert.equal((many.stderr.match(/^NOVA_OPEN_WORD event=/gm)||[]).length,64);
  assert.match(many.stderr,/summary reads=70 stores=1 changes=1 omitted=8 before_first_ppu_store=70 first_change=ppu-store:1:0x10018 first_store=ppu-store:1:0x10018/);
  console.log('Open word watch: exact D-form records, scoped transitions, cap, quiet default, invalid addresses.');
}finally{if(fs.existsSync(file))fs.unlinkSync(file);fs.rmdirSync(dir);}

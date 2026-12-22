'use strict';
const assert=require('node:assert/strict');
const {check,stages}=require('../../scripts/check_compatibility.cjs');
const entries=require('../../database/compatibility/games.json');
const {statSync}=require('node:fs'),{resolve}=require('node:path');
assert.equal(check(entries,p=>statSync(resolve(__dirname,'../..',p),{throwIfNoEntry:false})?.isFile()===true),entries.length);
const row={title:'Fictional test record',title_id:'TEST00001',app_version:'01.00',status:'Ingame',gameplay_fps:30,
    test_run:{source:'game',observation:'Fixture description only.',date_utc:'2024-02-29',emulator_commit:'1234abc',
        note:'docs/compatibility/test.md',last_error:null,recommended_settings:null,
        issues:{missing_functions:null,graphics:[],audio:null,input:[]},hardware:{os:'test',cpu:'test',gpu:'test',driver:'test'},
        measurement:{kind:'gameplay',controls_confirmed:true,simulation_progressed:true,scene:'test scene',game_frames:360,wall_seconds:12}}};
const valid=(r)=>check([r],p=>p==='docs/compatibility/test.md');
assert.equal(valid(row),1);
for(const status of stages) assert.equal(valid({...row,status,gameplay_fps:null,test_run:{...row.test_run,measurement:null}}),1);
for(const patch of [{status:'Menu'},{status:'early_ppu_startup'},{gameplay_fps:30.01},
    {status:'Unknown'},{test_run:null},{gameplay_fps:null}]) assert.throws(()=>valid({...row,...patch}));
for(const patch of [{source:'open-fixture'},{date_utc:'2025-02-29'},{emulator_commit:'main'},
    {note:'docs/compatibility/../private.md'},{note:'docs/compatibility/missing.md'},{hardware:{}},{measurement:null},{issues:{}},{recommended_settings:[]},{last_error:7}])
    assert.throws(()=>valid({...row,test_run:{...row.test_run,...patch}}));
for(const patch of [{kind:'draw-backed-flips'},{simulation_progressed:false},{controls_confirmed:false},
    {game_frames:0},{game_frames:2.2},{wall_seconds:0},{wall_seconds:Infinity}])
    assert.throws(()=>valid({...row,test_run:{...row.test_run,measurement:{...row.test_run.measurement,...patch}}}));
assert.throws(()=>check([row,row],()=>true));

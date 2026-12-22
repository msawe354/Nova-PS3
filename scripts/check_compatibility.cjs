// Validate declared evidence; cannot authenticate a run or certify playability.
'use strict';
const fs=require('node:fs'),path=require('node:path');
const root=path.resolve(__dirname,'..');
const stages=['Nothing','Loadable','Boot','Intro','Menu','Ingame','Playable','Completed'];
const text=v=>typeof v==='string' && v.trim().length>0;
const dict=v=>v!==null && typeof v==='object' && !Array.isArray(v);
const need=(condition,reason)=>{if(!condition) throw Error(reason);};
function check(rows,hasNote) {
    need(Array.isArray(rows),'expected entry list');
    const ids=new Set();
    for(const row of rows) {
        need(dict(row)&&text(row.title)&&/^[A-Z]{4}[0-9]{5}$/.test(row.title_id)&&
            typeof row.app_version==='string'&&/^\d{2}\.\d{2}$/.test(row.app_version),'invalid identity');
        const key=row.title_id+':'+row.app_version;
        need(!ids.has(key),'duplicate title/version');ids.add(key);
        const run=row.test_run;
        if(row.status==='early_ppu_startup') {
            need(run===null&&row.gameplay_fps===null,'unverified legacy entry cannot claim a verified run or FPS');
            continue;
        }
        need(stages.includes(row.status),'unknown compatibility stage');
        need(dict(run)&&run.source==='game'&&text(run.observation),'game observation required');
        const date=run.date_utc;
        need(typeof date==='string'&&/^\d{4}-\d{2}-\d{2}$/.test(date)&&
            new Date(date+'T00:00:00Z').toJSON()?.slice(0,10)===date,'invalid run date');
        need(typeof run.emulator_commit==='string'&&/^[0-9a-f]{7,40}$/.test(run.emulator_commit),'invalid emulator revision');
        need(typeof run.note==='string'&&/^docs\/compatibility\/[A-Za-z0-9_-]+\.md$/.test(run.note)&&hasNote(run.note),
            'missing local evidence note');
        need(dict(run.hardware)&&['os','cpu','gpu','driver'].every(k=>text(run.hardware[k])),'missing test hardware');
        const issueList=v=>v===null || Array.isArray(v) && v.every(text);
        need(run.last_error===null||text(run.last_error),'invalid last error');
        need(dict(run.issues)&&['missing_functions','graphics','audio','input'].every(k=>issueList(run.issues[k])),
            'missing issue report');
        need(run.recommended_settings===null||text(run.recommended_settings),'invalid recommended settings');
        need(row.gameplay_fps===null||Number.isFinite(row.gameplay_fps)&&row.gameplay_fps>0,'invalid gameplay_fps');
        if(row.gameplay_fps===null) {
            need(run.measurement===null,'measurement supplied without gameplay_fps');
            continue;
        }
        need(stages.indexOf(row.status)>=stages.indexOf('Ingame'),'pre-gameplay stage cannot claim gameplay FPS');
        const m=run.measurement;
        need(dict(m)&&m.kind==='gameplay'&&m.controls_confirmed===true&&m.simulation_progressed===true&&text(m.scene),
            'missing gameplay evidence');
        need(Number.isSafeInteger(m.game_frames)&&m.game_frames>0&&Number.isFinite(m.wall_seconds)&&m.wall_seconds>0,
            'invalid measured window');
        const expected=Math.round(m.game_frames/m.wall_seconds*100)/100;
        need(Number.isFinite(expected)&&row.gameplay_fps===expected,'gameplay_fps must equal frames / wall seconds rounded to two decimals');
    }
    return ids.size;
}
if(require.main===module) {
    try {
        const rows=JSON.parse(fs.readFileSync(path.join(root,'database/compatibility/games.json'),'utf8'));
        const n=check(rows,p=>fs.statSync(path.join(root,p),{throwIfNoEntry:false})?.isFile()===true);
        console.log('Compatibility records validated: '+n);
    } catch(e) {console.error(e.message);process.exitCode=1;}
}
module.exports={check,stages};

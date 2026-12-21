const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const {execFileSync,spawnSync} = require('node:child_process');
const checker = require.resolve('../../scripts/check_publication.cjs');
const {pathIssue,contentIssue} = require(checker);
for (const name of ['config/app-315.local','test.LOCAL.bak','dev_flash/bin/data','X/PS3_GAME/a','data.dmp','id.key'])
    assert.ok(pathIssue(name));
assert.ok(contentIssue('data.txt',Buffer.from([1,0,2])));
for (const path of ['nova-scanout-1.bmp','capture/FRAME.BMP.bak','shader.spv','nova-scanout-1.png'])
    assert.ok(pathIssue(path));
assert.ok(contentIssue('a.cpp',Buffer.from('ghp_'+'z'.repeat(36))));
assert.equal(contentIssue('a.cpp',Buffer.from('int x = 0;')),undefined);
for (const name of ['ssh/id_ed25519','dir/.git-credentials','config/.aws/config','.npmrc'])
    assert.ok(pathIssue(name));
for (const key of ['api_key','password','accessToken','refresh_token','klicensee'])
    assert.ok(contentIssue('a.json',Buffer.from(JSON.stringify({[key]:'x'.repeat(12)}))));
const login = 'example:'+'x'.repeat(12);
assert.ok(contentIssue('a.md',Buffer.from('https://'+login+'@example.invalid')));
const cwd = fs.mkdtempSync(path.join(os.tmpdir(),'nova-git-'));
const env = {...process.env};
for (const key of Object.keys(env)) if (key.startsWith('GIT_')) delete env[key];
const git = (...args) => execFileSync('git',['-c','user.name=Test','-c','user.email=test@example.invalid',
    '-c','commit.gpgSign=false','-c','core.hooksPath=disabled',...args],{cwd,env});
const marker = 'f1'.repeat(16);
function check(code,...args) {
    const run = spawnSync(process.execPath,[checker,...args],{cwd,env,encoding:'utf8'});
    assert.equal(run.status,code);
    assert.ok(!(run.stdout+run.stderr).includes(marker));
    if (code) assert.match(run.stderr,/possible secret/);
}
try {
    git('init','-q');
    const file = path.join(cwd,'space name.txt');
    fs.writeFileSync(file,marker);
    git('add','.');
    fs.writeFileSync(file,'safe');
    check(1);
    git('commit','-qm','Synthetic example');
    git('add','.');
    git('commit','-qm','Remove example');
    check(0);
    check(1,'--history');
    fs.writeFileSync(path.join(cwd,marker+'.txt'),'safe');
    git('add','.');
    check(1);
    git('commit','-qm','Test sensitive name');
    check(1,'--history');
} finally {
    fs.rmSync(cwd,{recursive:true,force:true});
}

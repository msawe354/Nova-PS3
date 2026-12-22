// Counts lexical markers in tracked C++ runtime sources, never runtime capabilities.
'use strict';
const {execFileSync}=require('node:child_process');
const fs=require('node:fs');
const path=require('node:path');
const root=path.resolve(__dirname,'..');
const tracked=execFileSync('git',['ls-files','-z','--','src'],{cwd:root,encoding:'utf8'}).split('\0').filter(Boolean);
const files=tracked.filter(f=>/\.(?:cpp|hpp)$/.test(f) &&
    !/^src\/(?:loader|security)\//.test(f) && !/(?:crypto|decrypt|encrypt|secret|keyring)/i.test(f)).sort();
const labels={TODO:/\bTODO\b/i,FIXME:/\bFIXME\b/i,stub:/\bstubs?\b/i,
    unimplemented:/\bunimplemented\b|\bnot implemented\b/i,unsupported:/\bunsupported\b/i};
const result={};
for(const label of Object.keys(labels)) result[label]={lines:0,files:0};
for(const f of files) {
    const lines=fs.readFileSync(path.join(root,f),'utf8').split(/\r?\n/);
    for(const [label,re] of Object.entries(labels)) {
        const n=lines.filter(l=>re.test(l)).length;
        if(n) { result[label].lines+=n; result[label].files++; }
    }
}
console.log(JSON.stringify({trackedSrcEntries:tracked.length,scannedRuntimeSources:files.length,markers:result},null,2));

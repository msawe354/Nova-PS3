// Inspect the Git index rather than the working tree. Never print matched data.
const {execFileSync} = require('node:child_process');
const {isUtf8} = require('node:buffer');
const git = (...args) => execFileSync('git', args, {maxBuffer: 128 * 1024 * 1024});
const limit = 1024 * 1024;
function pathIssue(path) {
    if (/(^|\/)nova-scanout-|\.(?:bmp|spv|ppm)(?:\.|$)/i.test(path)) return 'render capture';
    if (contentIssue('', Buffer.from(path))) return 'possible secret in path';
    if (/(^|\/)(?:id_(?:rsa|ecdsa|ed25519)|\.npmrc|\.netrc|\.pypirc|credentials(?:\.json)?|\.git-credentials|\.aws)(?:\.|\/|$)/i.test(path))
        return 'credential path';
    if (/(^|\/)(?:keys?|dumps?|captures?|firmware|userdata|ps3_game|dev_(?:flash|hdd)\d*|\.env(?:\..*)?|app-\d+[^/]*|eid_root_key|idps|psid|import-(?:check|\d+)\.json)(?:\/|$)/i.test(path)
        || /\.(?:local|key|klic|rap|rif|pem|pfx|p12|edat|sdat|dmp|dump|trace|log|self|elf|bin|sprx|prx|pup|pkg|iso|vpk|7z|zip|rar|exe|dll|pdb|obj|o|spv)(?:\.|$)/i.test(path))
        return 'private or generated path';
}
function contentIssue(path, data) {
    if (data.includes(0) || !isUtf8(data)) return 'binary data';
    for (const line of data.toString().split('\n')) {
        if (/(?:^|[^\w])(?:api[_-]?key|private[_-]?key|secret|password|access[_-]?token|refresh[_-]?token|authorization|klicensee|klic|erk|psid|idps)["']?\s*[:=]\s*["'](?:Bearer\s+)?[^\s"']{8,}/i.test(line)
            || /https?:\/\/[^\s/:@]+:[^\s/@]+@/i.test(line)) return 'possible secret';
        if (/-----BEGIN (?:[A-Z0-9 ]+ )?PRIVATE KEY-----|(?:gh[pousr]_|github_pat_)[a-zA-Z0-9_]{30,}|[a-z]:[\\/]users[\\/][^\\/\s]+[\\/]/i.test(line))
            return 'credential or local path';
        if (/^\s*Get-BuildArchive 'https:\/\/(?:codeload\.github\.com|registry\.npmjs\.org)\/[^']+' '[^']+' '[\da-f]{64}'\s*$/i.test(line)
            && path === 'build-native.ps1') continue;
        if (/(?:^|[^a-f\d])[a-f\d]{32,}(?![a-f\d])|(?:^|[^\w])(?:erk|klic|klicensee|idps|psid|password|secret|access_token)\s*[:=]\s*['"]?[\w+/=-]{8,}/i.test(line))
            return 'possible secret';
    }
}
function scan(history) {
    const blobs = new Map();
    let errors = 0;
    function report(path, reason) {
        if (reason) {
            errors++;
            const label=contentIssue('',Buffer.from(path))?'[redacted path]':path;
            console.error(JSON.stringify(label), reason);
        }
    }
    function add(path, id) {
        if (!path || !/^[a-f0-9]{40,64}$/.test(id)) throw Error('Unexpected Git record');
        report(path, pathIssue(path));
        if (!blobs.has(id)) blobs.set(id, new Set());
        blobs.get(id).add(path);
    }
    if (history) {
        const records = git('log','--all','--root','-m','--raw','-z','--no-abbrev','--no-renames','--format=').toString().split('\0');
        for (let i=0; i<records.length; ++i) {
            if (!records[i]) continue;
            const [,mode,,id] = records[i].trim().split(' ');
            const path = records[++i];
            if (mode !== '000000') add(path,id);
        }
        report('commit messages',contentIssue('',git('log','--all','--format=%B')));
    } else {
        for (const row of git('ls-files','--stage','-z').toString().split('\0')) {
            if (!row) continue;
            const split = row.indexOf('\t');
            const [mode,id,stage] = row.slice(0,split).split(' ');
            if (stage !== '0' || !/^100(?:644|755)$/.test(mode)) throw Error('Unmerged or non-regular file');
            add(row.slice(split+1),id);
        }
    }
    const ids = [...blobs.keys()];
    for (let i=0;i<ids.length;i+=16) {
        const input = ids.slice(i,i+16).join('\n')+'\n';
        const options = {input, maxBuffer: 20*limit};
        const headers = execFileSync('git',['cat-file','--batch-check'],options).toString().trim().split('\n');
        const read = [];
        for (const header of headers) {
            const [id,type,size] = header.split(' ');
            if (type !== 'blob' || !(Number(size)<=limit)) {
                for (const path of blobs.get(id)) report(path,'not a source blob under 1 MiB');
            } else read.push(id);
        }
        if (!read.length) continue;
        const bytes = execFileSync('git',['cat-file','--batch'],{...options,input: read.join('\n')+'\n'});
        let pos = 0;
        for (const id of read) {
            const end = bytes.indexOf(10,pos);
            const [actual,type,size] = bytes.toString('ascii',pos,end).split(' ');
            if (id!==actual || type!=='blob') throw Error('Unexpected blob');
            const data = bytes.subarray(end+1,end+1+Number(size));
            if (data.length!==Number(size)) throw Error('Truncated blob');
            for (const path of blobs.get(id)) report(path,contentIssue(path,data));
            pos = end+2+data.length;
        }
    }
    console.log(history?'History':'Index',blobs.size,'unique blobs,',errors,'findings');
    if (errors) process.exitCode=1;
}
if (require.main === module) scan(process.argv.includes('--history'));
module.exports = {contentIssue,pathIssue};

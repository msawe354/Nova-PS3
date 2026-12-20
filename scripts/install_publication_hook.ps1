$ErrorActionPreference = 'Stop'
$configured = git config --get core.hooksPath
if ($configured) { throw 'Existing hooksPath. Add node scripts/check_publication.cjs to your pre-commit manually.' }
$hook = git rev-parse --git-path hooks/pre-commit
if ($LASTEXITCODE -ne 0) { throw 'Run inside the NOVA Git checkout.' }
$content = "#!/bin/sh`nexec node scripts/check_publication.cjs`n"
if (Test-Path -LiteralPath $hook) {
    if ([IO.File]::ReadAllText($hook) -ne $content) { throw 'Existing pre-commit hook preserved.' }
    return
}
New-Item -ItemType Directory -Path (Split-Path -Parent $hook) -Force | Out-Null
[IO.File]::WriteAllText($hook,$content,[Text.UTF8Encoding]::new($false))
if (!$IsWindows) { chmod +x $hook }

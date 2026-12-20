param([string]$Core,[string]$Script)
$ErrorActionPreference='Stop'
$path='import fixture.elf'
Copy-Item -LiteralPath 'missing-import.elf' -Destination $path -Force
& $Script -Core $Core -Path @($path,'resolved-import.elf') -Report 'baseline.json'
if ($LASTEXITCODE -ne 3) { throw 'Expected missing imports' }
$results=Get-Content -Raw baseline.json | ConvertFrom-Json
if ($results.Count -ne 2 -or $results[0].Code -ne 3 -or $results[1].Code -ne 0 -or
    $results[0].Issues.Count -ne 1) { throw 'Batch skipped an input or returned wrong status' }
Copy-Item -LiteralPath 'resolved-import.elf' -Destination $path -Force
& $Script -Core $Core -Path $path -Baseline baseline.json -Report 'resolved.json'
if ($LASTEXITCODE -ne 0) { throw 'Expected all bindings resolved' }
$resolved=Get-Content -Raw resolved.json | ConvertFrom-Json
if (!$resolved.Compared -or $resolved.RemovedIssues.Count -ne 1 -or
    $resolved.NewIssues.Count -ne 0) { throw 'Expected one resolved import' }
Copy-Item -LiteralPath 'missing-import.elf' -Destination $path -Force
& $Script -Core $Core -Path @('absent-file.elf',$path) -Baseline resolved.json -Report 'regression.json'
if ($LASTEXITCODE -ne 1) { throw 'Expected loader error to take priority' }
$results=Get-Content -Raw regression.json | ConvertFrom-Json
if ($results[0].Code -ne 1 -or $results[0].Compared -or $results[1].NewIssues.Count -ne 1) {
    throw 'Failed to distinguish a loader error from a new missing binding'
}

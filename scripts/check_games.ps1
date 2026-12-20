#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory,Position=0)][string[]]$Path,
    [string]$Core = "$PSScriptRoot/../build/NOVA/nova.exe",
    [string]$Report = "$PSScriptRoot/../build/import-check.json",
    [string]$Baseline,
    [ValidateRange(1,600)][int]$TimeoutSeconds=45
)
$ErrorActionPreference='Stop'
$exe=(Get-Item -LiteralPath $Core).FullName
$destination=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Report)
if ([IO.Path]::GetExtension($destination) -ne '.json') { throw 'Report must be a JSON file' }
$previous=@{}
if ($Baseline) {
    $reference=Get-Item -LiteralPath $Baseline
    if ($reference.FullName -eq $destination) { throw 'Choose a separate file for the new report' }
    foreach ($item in (Get-Content -LiteralPath $reference.FullName -Raw | ConvertFrom-Json)) {
        if ($item.Code -in 0,3) { $previous[$item.InputPath]=$item }
    }
}

function Test-NovaImports([string]$InputPath) {
    $start=[Diagnostics.ProcessStartInfo]::new()
    $start.FileName=$exe
    $start.UseShellExecute=$false
    $start.CreateNoWindow=$true
    $start.RedirectStandardOutput=$start.RedirectStandardError=$true
    $start.StandardOutputEncoding=[Text.Encoding]::UTF8
    $start.ArgumentList.Add('--check')
    $start.ArgumentList.Add($InputPath)
    $process=[Diagnostics.Process]::Start($start)
    try {
        $output=$process.StandardOutput.ReadToEndAsync()
        $errors=$process.StandardError.ReadToEndAsync()
        if (!$process.WaitForExit($TimeoutSeconds*1000)) {
            $process.Kill()
            $process.WaitForExit()
            throw "Timed out after $TimeoutSeconds seconds"
        }
        $lines=$output.GetAwaiter().GetResult() -split '\r?\n'
        $code=$process.ExitCode
        $message=$errors.GetAwaiter().GetResult().Trim()
        if ($code -eq 4) { $message='Protected executable unavailable' }
        $summary=$lines | Where-Object { $_.StartsWith('Static check (') } | Select-Object -Last 1
        if ($code -in 0,3 -and !$summary) { throw 'Missing import check summary' }
        $issues=@($lines -cmatch '^(missing|invalid-export|invalid-stub) ')
        $old=$previous[$InputPath]
        $compare=$null -ne $old -and $code -in 0,3
        [pscustomobject]@{
            InputPath=$InputPath; Code=$code; Summary=$summary; Error=$message
            Modules=@($lines -cmatch '^  .+ imports=')
            Issues=$issues; Compared=$compare
            NewIssues=@(if ($compare) { $issues | Where-Object { $_ -cnotin $old.Issues } })
            RemovedIssues=@(if ($compare) { $old.Issues | Where-Object { $_ -cnotin $issues } })
        }
    } finally { $process.Dispose() }
}

$results=@(foreach ($entry in $Path) {
    try {
        $full=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($entry)
        Test-NovaImports $full
    } catch {
        [pscustomobject]@{InputPath=$entry; Code=1; Error=$_.Exception.Message; Compared=$false}
    }
})
foreach ($item in $results) {
    if ($item.InputPath -eq $destination) { throw 'Report must be separate from input files' }
    Write-Host "[$($item.Code)] $($item.InputPath) $($item.Summary) $($item.Error)"
    if ($item.Compared) {
        Write-Host "New issues $($item.NewIssues.Count), removed issues $($item.RemovedIssues.Count)"
    }
}
ConvertTo-Json -InputObject $results -Depth 6 | Set-Content -LiteralPath $destination -Encoding utf8NoBOM
if ($results | Where-Object { $_.Code -notin 0,3 }) { exit 1 }
if ($results | Where-Object { $_.Code -eq 3 }) { exit 3 }
exit 0

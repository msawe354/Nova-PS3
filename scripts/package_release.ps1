# Build directories can contain local runtime data. Never archive a directory.
$ErrorActionPreference = 'Stop'
$build = Join-Path $PSScriptRoot '../build'
$root = Join-Path $build 'NOVA'
$allowed = @('nova.exe','NovaPS3.exe','NovaVulkan.exe','texture.spv')
$paths = foreach ($name in $allowed) {
    $item = Get-Item -LiteralPath (Join-Path $root $name)
    if ($item.PSIsContainer -or !$item.Length -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Unexpected package input $name"
    }
    $item.FullName
}
$tmp = Join-Path $build ("release-" + [guid]::NewGuid() + ".zip")
$target = Join-Path $build 'Nova-Standalone.zip'
try {
    Compress-Archive -LiteralPath $paths -DestinationPath $tmp
    $archive = [IO.Compression.ZipFile]::OpenRead($tmp)
    try {
        if ($archive.Entries.Count -ne $allowed.Count -or
            (Compare-Object -CaseSensitive $allowed @($archive.Entries.FullName))) {
            throw 'Unexpected package contents'
        }
        foreach ($entry in $archive.Entries) {
            $stream = $entry.Open()
            try {
                $expected = Get-FileHash -LiteralPath (Join-Path $root $entry.FullName)
                if ((Get-FileHash -InputStream $stream).Hash -ne $expected.Hash) {
                    throw 'Archive verification failed'
                }
            } finally { $stream.Dispose() }
        }
    } finally { $archive.Dispose() }
    Move-Item -LiteralPath $tmp -Destination $target -Force
    Get-FileHash -LiteralPath $target
} finally {
    if (Test-Path -LiteralPath $tmp) { Remove-Item -LiteralPath $tmp }
}

param([string]$Game)
$ErrorActionPreference = 'Stop'
$type = Add-Type -Path "$PSScriptRoot/../launcher/Disc.cs" -PassThru
$root = Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString())
$dir = Join-Path $root PS3_GAME
$bin = Join-Path $dir USRDIR
[IO.Directory]::CreateDirectory($bin) | Out-Null
$sfo = Join-Path $dir PARAM.SFO
$boot = Join-Path $bin EBOOT.BIN
try {
    [IO.File]::WriteAllBytes($boot,[byte[]](83,67,69,0))
    $stream = [IO.File]::Create($sfo)
    $writer = [IO.BinaryWriter]::new($stream)
    try {
        foreach ($word in @(0x46535000,257,52,68,2,0x02040000,5,5,0,0x02040006,10,10,5)) {
            $writer.Write([int]$word)
        }
        $writer.Write([Text.Encoding]::ASCII.GetBytes("TITLE`0TITLE_ID`0`0Nova`0TEST00001`0"))
    } finally { $writer.Dispose() }
    $d = $type::Read($dir)
    if ($d.Title -ne 'Nova' -or $d.Serial -ne 'TEST00001') { throw 'Metadata mismatch' }
    [IO.File]::WriteAllBytes($sfo,[byte[]](0,80,83,70))
    try { $type::Read($root); throw 'Accepted truncated SFO' } catch [IO.EndOfStreamException] {}
    if ($Game) { $type::Read($Game) | Select-Object Title,Serial }
    'Disc checks passed'
} finally {
    Remove-Item -LiteralPath $boot,$sfo
    [IO.Directory]::Delete($bin)
    [IO.Directory]::Delete($dir)
    [IO.Directory]::Delete($root)
}

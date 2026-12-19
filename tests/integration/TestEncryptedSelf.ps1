param([string]$Nova,[string]$Fixture)
$ErrorActionPreference='Stop'
$work=Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString())
New-Item -ItemType Directory $work | Out-Null
function Put-Word([byte[]]$buffer,[int]$at,[uint32]$v) {
    [BitConverter]::GetBytes([Buffers.Binary.BinaryPrimitives]::ReverseEndianness($v)).CopyTo($buffer,$at)
}
function Invoke-Counter([byte[]]$inputBytes,[byte[]]$secret,[byte[]]$counter) {
    $aes=[Security.Cryptography.Aes]::Create()
    $aes.Key=$secret
    for($i=0;$i -lt $inputBytes.Length;$i+=16) {
        $pad=$aes.EncryptEcb($counter,[Security.Cryptography.PaddingMode]::None)
        for($j=0;$j -lt 16;$j++) { $inputBytes[$i+$j]=$inputBytes[$i+$j] -bxor $pad[$j] }
        for($j=15;$j -ge 0;$j--) {
            $counter[$j]=($counter[$j]+1) -band 255
            if($counter[$j]) {break}
        }
    }
    $aes.Dispose()
}
function RandomBytes([int]$length) {
    return ,([Security.Cryptography.RandomNumberGenerator]::GetBytes($length))
}
Push-Location $work
try {
    $profile=RandomBytes 48
    $file=[byte[]]::new(560)
    $plain=[IO.File]::ReadAllBytes($Fixture)
    [Array]::Copy($plain,$file,264)
    Put-Word $file 8 65537
    Put-Word $file 12 240
    Put-Word $file 20 544
    Put-Word $file 28 16
    Put-Word $file 236 544
    Put-Word $file 260 1
    $data=[byte[]]$plain[400..415]
    $info=[byte[]]::new(64)
    (RandomBytes 16).CopyTo($info,0)
    (RandomBytes 16).CopyTo($info,32)
    $metadata=[byte[]]::new(208)
    Put-Word $metadata 12 1
    Put-Word $metadata 16 8
    Put-Word $metadata 36 544
    Put-Word $metadata 44 16
    Put-Word $metadata 48 2
    Put-Word $metadata 56 2
    Put-Word $metadata 64 3
    Put-Word $metadata 68 6
    Put-Word $metadata 72 7
    Put-Word $metadata 76 1
    (RandomBytes 96).CopyTo($metadata,112)
    [Security.Cryptography.HMACSHA1]::HashData([byte[]]$metadata[112..175],$data).CopyTo($metadata,80)
    Invoke-Counter $data $metadata[176..191] $metadata[192..207]
    Invoke-Counter $metadata $info[0..15] $info[32..47]
    $aes=[Security.Cryptography.Aes]::Create()
    $aes.Key=$profile[0..31]
    $aes.EncryptCbc($info,[byte[]]$profile[32..47],[Security.Cryptography.PaddingMode]::None).CopyTo($file,272)
    $aes.Dispose()
    $metadata.CopyTo($file,336)
    $data.CopyTo($file,544)
    $bin=Join-Path $work test.self
    $local=Join-Path $work app-315.local
    [IO.File]::WriteAllBytes($bin,$file)
    [IO.File]::WriteAllBytes($local,$profile)
    $result=& $Nova --elf $bin
    if($LASTEXITCODE -ne 0 -or $result -notcontains 'PPU exit: 42'){throw 'synthetic SELF failed'}
    $file[555]=$file[555] -bxor 1
    [IO.File]::WriteAllBytes($bin,$file)
    $result=& $Nova --elf $bin 2>&1
    if($LASTEXITCODE -ne 1 -or "$result" -notmatch 'HMAC mismatch'){throw 'tampering was not rejected'}
} finally {
    Pop-Location
    foreach($name in 'test.self','app-315.local') {
        $item=Join-Path $work $name
        if(Test-Path -LiteralPath $item){Remove-Item -LiteralPath $item}
    }
    [IO.Directory]::Delete($work)
}

param([Parameter(Mandatory)][string]$Executable)
$ErrorActionPreference='Stop'
$exe=(Resolve-Path -LiteralPath $Executable).Path
$out=Split-Path -Parent $exe
$root=Split-Path -Parent $PSScriptRoot
# Blood emits a console PE. Keep its CRT entry point, but don't open a console on startup.
$bytes=[IO.File]::ReadAllBytes($exe)
$pe=[BitConverter]::ToInt32($bytes,0x3c)
if ([BitConverter]::ToUInt32($bytes,$pe) -ne 0x4550 -or [BitConverter]::ToUInt16($bytes,$pe+24) -ne 0x20b) { throw 'Expected a PE32+ application.' }
$sub=$pe+24+68
if ([BitConverter]::ToUInt16($bytes,$sub) -notin 2,3) {throw 'Invalid Windows subsystem.'}
$bytes[$sub]=2
[IO.File]::WriteAllBytes($exe,$bytes)

# Copy the existing PNG frames from the app's macOS icon unchanged.
$icns=[IO.File]::ReadAllBytes((Join-Path $root 'app\bloodify\icon.icns'))
$frames=@{}
for ($pos=8; $pos+8 -le $icns.Length; $pos+=$len) {
    $len=[Net.IPAddress]::NetworkToHostOrder([BitConverter]::ToInt32($icns,$pos+4))
    if ($len -lt 8 -or ($pos+$len) -gt $icns.Length) {throw 'Invalid ICNS chunk.'}
    if ($len -ge 32 -and [BitConverter]::ToUInt32($icns,$pos+8) -eq 0x474e5089) {
        $size=[Net.IPAddress]::NetworkToHostOrder([BitConverter]::ToInt32($icns,$pos+24))
        if ($size -in 32,64,128,256) {
            $png=New-Object byte[] ($len-8)
            [Array]::Copy($icns,$pos+8,$png,0,$len-8)
            $frames[$size]=$png
        }
    }
}
if ($frames.Count -ne 4) {throw 'Missing icon sizes.'}
$icon=[IO.BinaryWriter]::new([IO.File]::Create((Join-Path $out 'Bloodify.ico')))
try {
    $icon.Write([uint16]0); $icon.Write([uint16]1); $icon.Write([uint16]$frames.Count)
    $offset=6+16*$frames.Count
    foreach ($k in 32,64,128,256) {
        $icon.Write([byte]($k%256)); $icon.Write([byte]($k%256)); $icon.Write([uint16]0)
        $icon.Write([uint16]1); $icon.Write([uint16]32)
        $icon.Write([uint32]$frames[$k].Length); $icon.Write([uint32]$offset)
        $offset+=$frames[$k].Length
    }
    foreach ($k in 32,64,128,256) { $icon.Write([byte[]]$frames[$k]) }
} finally { $icon.Dispose() }
$fonts=(New-Item (Join-Path $out 'fonts') -ItemType Directory -Force).FullName
Copy-Item "$root\app\bloodify\fonts\*.ttf","$root\app\bloodify\fonts\*.txt" -Destination $fonts -Force
$parts=@('NOTICE','LICENSE','librespot/NOTICE','vorbis/NOTICE','app/bloodify/NOTICE','licenses/Blood-LICENSE.txt','licenses/Blood-THIRD-PARTY-NOTICES.md','licenses/Blood-UNICODE-LICENSE.txt')
$notices=foreach ($part in $parts) {
    "===== $part ====="
    [IO.File]::ReadAllText((Join-Path $root $part))
}
[IO.File]::WriteAllLines((Join-Path $out 'NOTICES.txt'),[string[]]$notices)
Copy-Item "$PSScriptRoot\START-HERE.txt" -Destination $out -Force
Copy-Item "$root\soloist\win\Install-Soloist.ps1" -Destination $out -Force
Copy-Item "$root\LICENSE" -Destination $out -Force
Get-Item $exe | Select-Object Name,Length

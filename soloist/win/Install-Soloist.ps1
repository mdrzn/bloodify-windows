# Installs a Windows x64 ZIP the user has already downloaded from Spotify.
# No elevation, network access, account access or program launch.
[CmdletBinding(SupportsShouldProcess)]
param(
    [Parameter(Position=0,Mandatory=$true)]
    [string] $ArchivePath
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if (-not [Environment]::Is64BitOperatingSystem -or -not $env:LOCALAPPDATA) {
    throw 'Windows x64 and a local user profile are required.'
}
$archive = Get-Item -LiteralPath $ArchivePath
if ($archive.PSIsContainer -or $archive.Extension -ine '.zip') {
    throw 'Select the original Windows ZIP from Spotify.'
}
$folder = [IO.Path]::Combine($env:LOCALAPPDATA, 'Bloodify', 'soloist', 'program')
$target = [IO.Path]::Combine($folder, 'soloist.exe')
if (-not $PSCmdlet.ShouldProcess($target, 'Install the signed Spotify Soloist executable')) { return }

Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::OpenRead($archive.FullName)
$tempPath = $null
try {
    $entries = @($zip.Entries | Where-Object { $_.FullName -ceq 'soloist.exe' })
    if ($entries.Count -ne 1 -or $entries[0].Length -lt 1 -or $entries[0].Length -gt 100MB) {
        throw 'Expected a single soloist.exe at the root of the official Windows ZIP.'
    }
    [void][IO.Directory]::CreateDirectory($folder)
    $candidate = [IO.Path]::Combine($folder, "new-$([Guid]::NewGuid()).exe")
    $dest = [IO.File]::Open($candidate, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
    $tempPath = $candidate
    try {
        $source = $entries[0].Open()
        try {
            $buffer = New-Object byte[] 65536
            while (($n = $source.Read($buffer, 0, $buffer.Length)) -gt 0) {
                if ($dest.Length + $n -gt $entries[0].Length) { throw 'Incorrect executable size in ZIP.' }
                $dest.Write($buffer, 0, $n)
            }
            if ($dest.Length -ne $entries[0].Length) { throw 'Incomplete executable in ZIP.' }
        } finally { $source.Dispose() }
    } finally { $dest.Dispose() }

    $sig = Get-AuthenticodeSignature -LiteralPath $tempPath
    if ($sig.Status -ne 'Valid' -or
        $sig.SignerCertificate.GetNameInfo([Security.Cryptography.X509Certificates.X509NameType]::SimpleName, $false) -cne 'Spotify AB') {
        throw 'Windows could not verify Spotify AB as the publisher. Download a fresh ZIP from Spotify.'
    }
    if ([IO.File]::Exists($target)) {
        [IO.File]::Replace($tempPath, $target, [Management.Automation.Language.NullString]::Value)
    } else {
        [IO.File]::Move($tempPath, $target)
    }
    $tempPath = $null
    Write-Output "Installed Spotify Soloist at $target"
} finally {
    $zip.Dispose()
    if ($tempPath) { [IO.File]::Delete($tempPath) }
}

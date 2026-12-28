param(
    [string]$Destination = "out\Bloodify-Windows",
    [string]$Blood = "blood.exe",
    [switch]$Offline,
    [switch]$Test
)
$ErrorActionPreference = 'Stop'
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    $env:BLOOD_CPU = 'x86-64'
    if ((& $Blood --version) -notmatch '^blood 0\.0\.23\b') {
        throw 'Use the Windows x64 release of Blood 0.0.23 specified in workspace.blood.'
    }
    if (!$Offline) {
        & $Blood pkg fetch
        if ($LASTEXITCODE) {throw 'Failed to fetch the packages pinned by package.lock.'}
    }
    if ($Test) {
        & $Blood test --engine native --release app/bloodify vorbis sound/eq sound/speaker/output_tests.blood visuals/ear_tests.blood visuals/flash_tests.blood visuals/visual_tests.blood soloist/soloist_tests.blood librespot/win/login_tests.blood librespot/buffer_tests.blood librespot/vectors_tests.blood
        if ($LASTEXITCODE) { throw 'Tests failed.' }
    }
    $output = (New-Item $Destination -ItemType Directory -Force).FullName
    $exe = Join-Path $output 'Bloodify.exe'
    & $Blood build --release bloodify.main -o $exe
    if ($LASTEXITCODE) {throw 'Failed to compile Bloodify.'}
    & "$PSScriptRoot\package.ps1" -Executable $exe
} finally {
    Pop-Location
}

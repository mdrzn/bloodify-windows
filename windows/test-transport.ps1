param([string]$Clang = 'clang.exe')
$ErrorActionPreference = 'Stop'
$binary = Join-Path ([System.IO.Path]::GetTempPath()) ("bloodify-transport-" + [guid]::NewGuid().ToString("N") + ".exe")
try {
    & $Clang -std=c17 -DCOBJMACROS -DUNICODE -D_UNICODE -O2 -Wall -Wextra -Werror `
        "$PSScriptRoot\..\app\bloodify\win\tests\media_test.c" -o $binary `
        -luser32 -lruntimeobject -luuid -lole32 -lshell32 -lgdi32 -lcomctl32 -ldwmapi -lpsapi -lshcore -lshlwapi
    if ($LASTEXITCODE) { throw 'Could not compile transport test' }
    & $binary
    if ($LASTEXITCODE) { throw 'Transport test failed' }
} finally {
    Remove-Item -LiteralPath $binary -Force -ErrorAction SilentlyContinue
}

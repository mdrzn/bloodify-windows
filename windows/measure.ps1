param([string]$Blood = 'blood.exe',[ValidateRange(1,100)][int]$Runs=10)
$ErrorActionPreference='Stop'
Push-Location (Split-Path -Parent $PSScriptRoot)
$before=$env:BLOODIFY_BENCH_WINDOW
$cpu=$env:BLOOD_CPU
try {
    if ($env:FAKE_PORT) { throw 'Clear FAKE_PORT to use the offline library.' }
    $dir=(New-Item -ItemType Directory -Force 'out\measure').FullName
    $exe=Join-Path $dir 'DisplayTest.exe'
    $env:BLOOD_CPU='x86-64'
    & $Blood build --release bloodify.fake.main -o $exe
    if ($LASTEXITCODE) {throw 'Build failed.'}
    Copy-Item 'app\bloodify\fonts' -Destination $dir -Recurse -Force
    $env:BLOODIFY_BENCH_WINDOW='1'
    $stamp=[Guid]::NewGuid().ToString('N')
    $results=for ($n=0;$n -le $Runs;$n++) {
        $homeDir=Join-Path $dir "$stamp-$n"
        $p=Start-Process $exe -ArgumentList ('"'+$homeDir+'" bench 2200') -PassThru -NoNewWindow -RedirectStandardError "$homeDir.log"
        try {
            # Keep the handle open so Windows PowerShell can read the exit code after WaitForExit.
            $null=$p.Handle
            if (!$p.WaitForExit(15000)) { $p.Kill(); throw 'Timed out waiting for the offline UI.' }
            $p.WaitForExit()
            if ($p.ExitCode -ne 0) {throw "Offline UI exited with $($p.ExitCode). See $homeDir.log"}
        } finally { $p.Dispose() }
        $log=[IO.File]::ReadAllText("$homeDir.log")
        if ($log -notmatch '(?s)window (\d+) ms.*library (\d+) ms.*memory (\d+) MB') {throw "Invalid output in $homeDir.log"}
        if ($n -gt 0) {
            [PSCustomObject]@{Run=$n;WindowMs=[int]$Matches[1];LibraryMs=[int]$Matches[2];WorkingSetMiB=[int]$Matches[3]}
        }
    }
    $results
    $results | Export-Csv -NoTypeInformation (Join-Path $dir 'timings.csv')
} finally {
    $env:BLOODIFY_BENCH_WINDOW=$before
    $env:BLOOD_CPU=$cpu
    Pop-Location
}

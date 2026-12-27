# soloist

Plays through [Spotify Soloist](https://developer.spotify.com/personal/documentation/soloist), Spotify's own player without
a window, for accounts whose song keys Spotify refuses to our own player. It is a choice the person makes; until then
nothing of it exists: no file, no process, no thread.

## Windows x64

1. Download the Windows x64 ZIP from [Spotify’s downloads page](https://developer.spotify.com/personal/documentation/soloist/reference/downloads-and-updates). Bloodify does not distribute Soloist.
2. Close Bloodify. Extract `soloist.exe` to `%LOCALAPPDATA%\Bloodify\soloist\program\`. Alternatively, in PowerShell at the repository root, run the helper below. It checks the Spotify AB signature and installs just the executable for your Windows user.
3. In Bloodify settings choose **Spotify’s player** and **Set up**. Generate a personal [Soloist API key](https://developer.spotify.com/dashboard/soloist) using your Spotify Premium account and paste it into the key field. Keep it private.
4. Open Spotify on the same local network and choose **Bloodify** in the device list. The [pairing](https://developer.spotify.com/personal/documentation/soloist/concepts/authentication) persists across restarts.

```powershell
.\soloist\win\Install-Soloist.ps1 -ArchivePath "$env:USERPROFILE\Downloads\soloist_release_windows_x86_64.zip"
```

Spotify builds expire after 90 days. Repeat steps 1 and 2 to update. Bloodify verifies Authenticode at launch and checks the build date via `--version`. It passes the key to Spotify’s [setup command](https://developer.spotify.com/personal/documentation/soloist/reference/command-line) through a private stdin pipe. The key stays out of command arguments and logs. Soloist’s local control socket binds to `127.0.0.1` on a dynamically assigned port.

On Windows, **Remove** clears Bloodify’s saved key, Soloist data and playback cache. To uninstall the executable, delete `%LOCALAPPDATA%\Bloodify\soloist\program` separately. The Windows job object closes with Bloodify, including after a crash. A crash can leave Soloist’s own key file until the next stop or removal.

## Integration

```
let s = soloist.Soloist.new(soloist.Config { folder, cache })
s.take_key(text)?          // from https://developer.spotify.com/dashboard/soloist, kept in OS-protected storage
s.start()                  // after the person opted in
loop: for e in s.turn() { .. }; sleep s.wait_ms()
```

`State` says what is needed: `NeedsKey`, `Fetching`, `Unpaired` (choose "Bloodify" once in Spotify's app on the same
network), `Ready`, `Resting`, `Failed(why)`.

A list from a certain row goes through our own session, as Soloist has no word for it:

```
s.expect(row)                                    // here
soloist.play_from(session, s.device(), row)      // on the session's thread; if it fails: s.missed(why)
.Missed(row) => the same two lines with this row
```

If Soloist starts elsewhere or not at all, `Missed` brings the songs as a plain list; if that fails too, the one song plays.

**When something does not work**: make an empty file `debug` in `folder`, switch Soloist off and on, and look at `debug.log`
beside it. It has no keys, names, titles or addresses in it.

## macOS

- **The program** comes from Spotify's server only, and runs only if it bears Spotify's Developer ID signature. A build works
  for 90 days; in the last 30 a newer one is fetched while nothing plays.
- **The key** is typed into Spotify's `setup-api-key` over a terminal of its own, so it never shows in `ps`. Spotify's program
  needs its own copy (enciphered, in a folder only you can open) while it runs; it is removed when it stops. If Bloodify is
  killed outright, that copy stays until the next stop.
- **It ends with us**, also when we crash: its terminal hangs up. One that will not go is ended at the next start.
- **After five minutes without music** it is stopped, as it wakes the processor all the time. `play` starts it again.

## Limits

What it can not do, for lack of a word in Spotify's interface: remove or move songs in the queue, choose the quality.
It says which quality plays.

`fake/test.sh` tests all this against a pretended Soloist, in about two minutes, without a sound or an account.


## Windows checks

Run `blood test soloist --engine native` from the repository root. To exercise process ownership, argument quoting, pipe I/O, job cleanup and rejection of unsigned code, run the following in a Windows shell with Clang and the Windows SDK. The helper starts copies of itself. It needs no account or Spotify executable.

```powershell
clang.exe -std=c17 -O2 -Wall -Wextra -Werror soloist/win/run_tests.c -lwintrust -lcrypt32 -o "$env:TEMP\bloodify-soloist-tests.exe"
& "$env:TEMP\bloodify-soloist-tests.exe"
```

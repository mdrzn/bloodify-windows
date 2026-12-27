# Bloodify for Windows

[**Download the Windows x64 preview (3.30 MiB)**](https://github.com/mdrzn/bloodify-windows/releases/download/v0.1.0-preview.1/Bloodify-Windows-0.1.0-preview.1-x64.zip) · [Release notes and checksum](https://github.com/mdrzn/bloodify-windows/releases/tag/v0.1.0-preview.1) · [Original Mac app](https://github.com/awesamarth/bloodify)

This is an independent Windows port of [Samarth’s Bloodify](https://github.com/awesamarth/bloodify/tree/6ea7aed1316502c939a04c16e67d385d08872a8b), a Spotify player written in [Blood](https://github.com/anomalyco/blood). The interface runs on Direct3D 12 and DirectWrite. Audio goes to your Windows output device through WASAPI.

![Bloodify on Windows showing Liked Songs, the playback bar and Now Playing](docs/windows-library.png)

## Getting started

1. Extract the whole ZIP into a folder. Keep the fonts and icon next to `Bloodify.exe`.
2. Run `Bloodify.exe`. This preview is unsigned. The download page includes a SHA-256 checksum.
3. Choose **Sign in with Spotify** and finish in your browser. Spotify playback requires Premium. For your own music, choose **Play local files** and add a folder in Settings.

Tested on **Windows 11 x64**, build 26100. You need a Direct3D 12 capable graphics device. Local decoding uses Windows Media Foundation. No installation of Blood, WSL or the Spotify desktop app is required for the built-in player.

Bloodify is an unofficial client. Spotify can change its services or restrict playback on some accounts. If you can browse your library but playback fails, see the [optional Spotify Soloist setup](soloist/README.md). You supply Spotify’s signed Windows binary and your own Soloist key. Soloist handles audio itself, so the built-in EQ and visualizers are unavailable on that output path.

## Listening on Windows

Press **Ctrl+M** to keep a small player above your other windows. Press **Esc** to return to the library. You can also hide the window with **Ctrl+Shift+M** and click the tray icon to bring it back. Right-click that icon to switch tracks, pause playback or set a 15, 30, 45 or 60 minute sleep timer.

<img src="docs/windows-mini.png" alt="Floating mini player with cover art, title and transport buttons" width="492">

The library, playlist and queue have their own draggable scrollbars. Drag a bar to scroll, or drag a track by its row to move it. **Ctrl+K** searches commands, playlists and songs. **Ctrl+F** narrows the current list.

The built-in player includes a ten-band equalizer, lyrics when available, and four Windows visualizers driven by the audio spectrum and waveform. Press **V** to open the visualizer and **N** to cycle through Orbit, Trace, Columns and Bloom.

![The ten-band equalizer and its presets](docs/windows-eq.png)

*These screenshots were rendered by the Windows build with Bloodify’s fictional library.*

## Keyboard shortcuts

| Keys | Action |
| --- | --- |
| Space | Play or pause |
| Ctrl + ← / → | Previous or next track |
| ← / → | Seek five seconds |
| Ctrl + ↑ / ↓ | Adjust volume |
| Ctrl + M / Esc | Enter or leave the floating player |
| Ctrl + Shift + M | Hide to the tray |
| Ctrl + K | Commands, playlists and songs |
| Ctrl + L or / | Search |
| Ctrl + F | Find in the current list |
| Ctrl + 1 / 3 / 4 | Home, Liked Songs, On This PC |
| L / Q / E / P | Lyrics, queue, equalizer, Now Playing |
| S / R / M | Shuffle, repeat, mute |
| V / N / F11 | Open or close visuals, change visual, toggle full screen |
| Ctrl + N | Create a playlist |
| Ctrl + Z / Ctrl + Shift + Z | Undo or redo |
| Ctrl + plus / minus / 0 | Zoom in, zoom out, reset |
| Ctrl + comma | Settings |

## Measurements

| Windows x64 preview 1 | Result |
| --- | ---: |
| Portable ZIP including fonts, notices and optional setup helper | 3.30 MiB |
| Bloodify.exe | 6.26 MiB |
| App startup to window initialization, median | 261 ms |
| Fastest and slowest window initialization | 194–306 ms |
| Working set at 2.2 seconds, median | 128 MiB |

Measured on an Intel Core i7-14700 running Windows 11 x64. The [measurement script](windows/measure.ps1) runs Bloodify’s offline test entry point in release mode. It uses a real hidden 1280 × 820 window, a fresh state folder for each process and a fictional library of 5,000 songs. The table covers [ten runs](windows/measurements.csv) after one warm-up.

The startup clock begins inside the application and stops after the window and fonts are initialized. Process creation, Spotify login, network requests and time to first audio are outside that measurement. The memory sample includes the Windows UI and the offline library with playback stopped. Live results vary with artwork, screen resolution and the size of your library.

## Local data

Windows protects the saved sign-in with DPAPI for the current Windows user. Files live under `%LOCALAPPDATA%\Bloodify`. The app stores settings, library and queue state there, with artwork and track data under `cache`. The built-in track cache has a 500 MB budget.

To remove the app, sign out in Settings, quit Bloodify from the tray, then delete the extracted folder and the local data directory. If you installed Soloist, [remove its saved key and data](soloist/README.md) first.

## Build from source

Use [Blood 0.0.23 for Windows x64](https://github.com/anomalyco/blood/releases/tag/v0.0.23), Git, LLVM Clang and the MSVC build tools with a Windows SDK. Run these commands in PowerShell from the repository root with `blood.exe` on your PATH.

```powershell
$env:BLOOD_CC = 'C:\Program Files\LLVM\bin\clang.exe'
.\windows\build.ps1 -Test
.\out\Bloodify-Windows\Bloodify.exe
```

The build reads the dependency revisions from `package.lock`. Use `-Offline` once they are cached. Run `.\windows\measure.ps1` for the startup measurements. The [audio](sound/README.md) and [Windows service](librespot/win/README.md) checks have separate instructions.

## Credits and support

[Samarth](https://github.com/awesamarth) created Bloodify for macOS. [mdrzn](https://github.com/mdrzn) maintains this Windows port independently. See the [MIT license](LICENSE) and [component credits](NOTICE). Spotify is a trademark of Spotify AB. This project is unaffiliated with Spotify.

Please [report Windows issues here](https://github.com/mdrzn/bloodify-windows/issues) with your Windows build and the steps to reproduce the problem. Keep account information, callback URLs, keys and tokens out of reports.

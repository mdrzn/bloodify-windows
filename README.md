# <a href="https://github.com/mdrzn/bloodify-windows/releases"><img align="right" height="20" src="https://img.shields.io/github/downloads/mdrzn/bloodify-windows/total?color=2ea44f" alt="Release downloads"></a> <a href="README.it.md" title="Italiano"><img align="right" width="22" height="22" src="https://github.githubassets.com/images/icons/emoji/unicode/1f1ee-1f1f9.png?v8" alt="IT"></a><a href="README.md" title="English"><img align="right" width="22" height="22" src="https://github.githubassets.com/images/icons/emoji/unicode/1f1ec-1f1e7.png?v8" alt="EN"></a>&nbsp; Bloodify for Windows

[**Download the Windows x64 preview (3.41 MiB)**](https://github.com/mdrzn/bloodify-windows/releases/download/v0.1.0-preview.4/Bloodify-Windows-0.1.0-preview.4-x64.zip) · [Release notes and checksum](https://github.com/mdrzn/bloodify-windows/releases/tag/v0.1.0-preview.4) · [Original Mac app](https://github.com/awesamarth/bloodify)

This is an independent Windows port of [Samarth’s Bloodify](https://github.com/awesamarth/bloodify/tree/cbca4f549961171485ee5fec2ccff5d5eca50275), a Spotify player written in [Blood](https://github.com/anomalyco/blood). The interface runs on Direct3D 12 and DirectWrite. Audio goes to your Windows output device through WASAPI.

![Bloodify on Windows showing Liked Songs, the playback bar and Now Playing](docs/windows-library.png)

### Changes in this source branch

The download above is still Preview 4. This branch includes changes from [Bloodify 0.2.4](https://github.com/awesamarth/bloodify/releases/tag/v0.2.4) and the [follow-up fix for busy waiting](https://github.com/awesamarth/bloodify/commit/cbca4f549961171485ee5fec2ccff5d5eca50275).

Use **Ctrl+L** and type to search. Filter by songs, artists, albums, playlists or podcasts. Open an artist for monthly listeners, a biography and your liked tracks when available. The track menu includes credits. Press **?** for shortcuts.

Shuffle is remembered separately for each playlist, album or artist. In a playlist with shuffle off, Previous goes up one row. The optional waveform can keep reading from local cache while the regular player now retains less cached audio in memory.

#### Switching Windows builds

Both this port and the upstream Windows beta use `%LOCALAPPDATA%\Bloodify`. Close both apps and back up the directory before switching. Each version can overwrite settings and queue data saved by the other. Keep the backup private because it contains sign-in data.

## Getting started

1. Extract the whole ZIP into a folder. Keep the fonts and icon next to `Bloodify.exe`.
2. Run `Bloodify.exe`. This preview is unsigned. The download page includes a SHA-256 checksum.
3. Choose **Sign in with Spotify** and finish in your browser. Spotify playback requires Premium. For your own music, choose **Play local files** and add a folder in Settings.

Tested on **Windows 11 x64**, build 26100. You need a Direct3D 12 capable graphics device. Local decoding uses Windows Media Foundation. No installation of Blood, WSL or the Spotify desktop app is required for the built-in player.

Bloodify is an unofficial client. Spotify can change its services or restrict playback on some accounts. If you can browse your library but playback fails, see the [optional Spotify Soloist setup](soloist/README.md). You supply Spotify’s signed Windows binary and your own Soloist key. Soloist handles audio itself, so the built-in EQ and visualizers are unavailable on that output path.

## Listening on Windows

Press **Ctrl+M** to keep a small player above your other windows. Press **Esc** to return to the library. You can also hide the window with **Ctrl+Shift+M** and click the tray icon to bring it back. Right-click that icon to switch tracks, pause playback or set a 15, 30, 45 or 60 minute sleep timer.

<img src="docs/windows-mini.png" alt="Floating mini player with cover art, title and transport buttons" width="492">

Drag the Bloodify name or the empty space beside Search to move the window. Double-click either area to maximize or restore it.

The library, playlist and queue have their own draggable scrollbars. Drag a bar to scroll, or drag a track by its row to move it. **Ctrl+K** searches commands, playlists and songs. **Ctrl+F** narrows the current list.

The built-in player includes a ten-band equalizer, lyrics when available, and four Windows visualizers driven by the audio spectrum and waveform. Press **V** to open the visualizer and **N** to cycle through Orbit, Trace, Columns and Bloom.

![The ten-band equalizer and its presets](docs/windows-eq.png)

*These screenshots were rendered by the Windows build with Bloodify’s fictional library.*

## Playback in Preview 4

Press **Ctrl+,** to open Settings. You can enable **Queue tools**, **Windows media controls** and **Extended search** separately under **Customize**. All three are off by default.

### Pick an audio device

In **Settings → Audio output**, choose a device for Bloodify’s built-in player. You can keep a meeting on your speakers and listen to music on a headset. Bloodify remembers your choice between launches. **Windows default** follows the system again. If a selected device goes away, playback pauses. Reconnect it or choose another output, then press Play. Soloist manages its own audio.

### Work with a long queue

Bloodify now saves the playing track and the order of the remaining entries, including manual moves and repeated songs. You can also build a queue before pressing Play. If you close the player first, your selections will still be there when you reopen it. Turn on **Queue tools** and press **Q** to search the queue by title, artist or album. The total duration follows your search.

- **Remove repeats** keeps the first occurrence of each upcoming track. Clear the search first to see the action. Your playlists stay unchanged.
- **Undo** restores the last queue edit while the same track is playing.
- **History** lists up to 200 previous entries in this session. Play a track from there to hear it again before the rest of the queue.

![The Up next panel with queue search and duplicate removal](docs/windows-queue.png)

### Control playback outside the app

Turn on **Windows media controls** to use the system media panel while Bloodify is minimized. Windows receives the track title, artist, album, available artwork and playback position. These details can appear on the lock screen. Windows chooses which player receives media keys. The system panel can request a seek where supported.

### Find a track or jump to a time

**Ctrl+K** now ranks all loaded titles, including exact matches late in the library. You can also type **Audio output** or **Customize** to open the corresponding setting. Turn on **Extended search** to combine words from an artist, title and album. Enter a time such as `1:35` or `1:02:03` and press Enter to jump within the current track.

## Customization

Click **Settings** above Home, then choose **Customize**. A collapsed sidebar shows the gear alone. **Ctrl+,** opens Settings from the keyboard. New options start off. Upgrading keeps the settings you already chose. **Reset to defaults** restores the original player and keeps your local bookmarks and lyric timings.

![Windows customization page with the Mocha theme](docs/windows-customize.png)

### Playback

- **Waveform seek bar** moves the controls to the left. Hover for a time, click to jump, or drag and release to seek. Enable **Solid waveform** to connect the bars.
- **Waveform read-ahead** lets a background worker measure upcoming audio already in the playback buffer. The timestamp follows the pointer while the playhead stays visible.
- **Waveform contrast** makes the difference between quiet and loud sections more visible. **Time remaining** counts down to the end of the track. Click the time at the right edge to switch between the countdown and the track duration.
- **A–B loop** uses **B** three times to set the start, set the end and clear the loop. Leave at least half a second between the points. Seeking outside the loop clears it. You can also use **Ctrl+K**.
- **End-of-track timer** adds **Stop after this track** to the tray timer, the command palette and the current track’s context menu. It overrides repeat. Choosing another track cancels the timer.
- **Lyrics timing** adds 100 ms steps to synchronized lyrics. Positive values delay the text. Click the offset to reset it for this track. Timing also affects where a click on a line takes you.

![Waveform with the playhead, hover time and countdown for a local stereo test file](docs/windows-wave.png)

The waveform uses actual audio levels. For local tracks up to an hour long, a background worker scans the whole file. For longer files and built-in Spotify playback, the player normally fills the waveform as you listen. Unmeasured regions stay flat and seekable. Soloist supplies no audio levels, so its timeline stays flat.

With read-ahead enabled, the worker can scan the next local file from the queue, subject to the same one-hour limit. For streams it measures the audio already buffered for playback. It can also use the beginning of the track the player has prepared for gapless playback.

The built-in player can extend its buffer with data already in its local cache, up to a 12 MiB window. How far ahead you can see depends on buffering, bitrate and what is in the cache. A first listen and long seeks can still leave gaps. Read-ahead uses extra CPU and memory. It leaves network buffering unchanged and makes no requests for audio analysis.

When you replay a Spotify track, Bloodify immediately shows the parts it measured earlier and keeps filling the gaps. It remembers levels for up to 64 recent tracks in memory. Turning the waveform off, signing out or quitting clears them. This feature makes no additional audio requests.

### Library

- **Local bookmarks** adds a right-click action for selected tracks. Open **Bookmarks** in the sidebar or press **Ctrl+5**. These entries are stored in the Windows profile, independently of Spotify likes and playlists.
- **Check for duplicates** checks repeated selections and known playlist membership. A mixed batch asks before adding only the new tracks. The check is limited to loaded rows and available membership results.
- **Copy selected tracks** puts Spotify track links on the clipboard with **Ctrl+C**. **Ctrl+Shift+C** copies artists and titles, including local tracks. Links never include local file paths.

### Appearance

Choose Blood, Mint, Nord, Mocha, Amber or Mono. You can override the accent with a bright hex color such as `#72E4B7`. Clear the field to use the theme color again. Other switches reduce row height, hide row artwork, change titles to Geist, tint the player from the current album or enlarge the artwork in the floating player.

These are native Windows features inspired by [Spotifast](https://spotifast.rocks/using-spotifast/), [Spicetify extensions](https://spicetify.app/docs/customization/extensions) and [Waveform Seekbar](https://github.com/Konsl/spicetify-extensions/tree/main/playback-bar-waveform). Bloodify does not load Spotify CSS themes or JavaScript extensions.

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

| Windows x64 preview 4 | Result |
| --- | ---: |
| Portable ZIP including fonts, notices and optional setup helper | 3.41 MiB |
| Bloodify.exe | 6.47 MiB |
| App startup to window initialization, median | 190.5 ms |
| Fastest and slowest window initialization | 174–292 ms |
| Working set at 2.2 seconds, median | 130 MiB |

Measured on an Intel Core i7-14700 running Windows 11 x64. The [measurement script](windows/measure.ps1) runs Bloodify’s offline test entry point in release mode. It uses a hidden window initially sized to 1280 × 820 logical units, a fresh state folder for each process and a fictional library of 5,000 songs. The table covers [ten runs](windows/measurements.csv) after one warm-up.

The startup clock begins inside the application and stops after the window and fonts are initialized. Process creation, Spotify login, network requests and time to first audio are outside that measurement. The memory sample includes the Windows UI and the offline library with playback stopped. Live results vary with artwork, screen resolution and the size of your library.

A separate [one-hour playback test](windows/playback.csv) cycled through four three-second silent WAV files with simulated output. The player logged 1,199 transitions, zero playback errors and a working set of 145–146 MiB at one-minute intervals. This test checks queue transitions and memory use. It does not measure Spotify streaming or audible gaps.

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

For a Windows transport check, run `.\windows\test-transport.ps1`. It registers a temporary session on a hidden test window and sends commands to its callbacks. To exercise playback for an hour, run the commands below from the repository root with Python 3 installed. The test creates a temporary profile with four silent WAV files, cycles through them using a simulated output, and checks transition counts, history and the saved queue.

```powershell
blood build --release bloodify.fake.main -o out\DisplayTest.exe
python windows\test-playback.py out\DisplayTest.exe --seconds 3600
```

## Credits and support

[Samarth](https://github.com/awesamarth) created Bloodify for macOS. [mdrzn](https://github.com/mdrzn) maintains this Windows port independently. See the [MIT license](LICENSE) and [component credits](NOTICE). Spotify is a trademark of Spotify AB. This project is unaffiliated with Spotify.

Please [report Windows issues here](https://github.com/mdrzn/bloodify-windows/issues) with your Windows build and the steps to reproduce the problem. Keep account information, callback URLs, keys and tokens out of reports.

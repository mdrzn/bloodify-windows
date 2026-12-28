# sound

The equalizer, local file decoder and speaker run on macOS and Windows. Samples are interleaved stereo `f32` at 44,100 Hz everywhere.

```blood
provide { sound.Mac } {
    let song = sound.File.open("song.mp3")?     // MP3, AAC, ALAC, FLAC, WAV, AIFF
    defer song.close()
    let speaker = sound.Speaker.open(sound.ROOM)?   // paused; room for 200 ms
    defer speaker.close()
    let eq = sound.Eq.new()
    eq.set_preset(.Bass)

    let block: Vec<f32> = Vec.filled(4096, 0.0)
    let n = song.read(mut block)?               // frames; 0 at the end
    eq.process(mut block.items.slice_mut(0, n * 2))
    let took = speaker.write(block[..n * 2])    // never waits; write the rest later
    speaker.resume()
    let at = speaker.heard()                    // frames really heard
}
```

- **`eq/`** is pure: ten bands (31 Hz to 16 kHz), a preamp, twelve presets, and a limiter behind them. Bands glide, so
  nothing clicks. Flat changes no bit. `Curve.response_db(hz)` is the curve to draw.
- **`files/`** decodes samples through `File`. Blood reads tags, art and lyrics with `read_tags` and `read_folder`.
- **`speaker/`**: `write`, `pause`, `resume`, `flush`, `finish`, `volume`, `heard`, `state`. After a seek or for another
  song: `flush`, then write. `heard` counts from the last flush. At the end of the last song: `finish`.
- **`tap/`** is another process's sound, for playing through Spotify's Soloist: taken before it is heard, passed through
  equalizer and speaker, kept nowhere. `CaptureCheck` asks macOS for permission, `Tap.open(pid)` and `Tap.flow` do the
  rest. A refusal, a failure or our own crash leaves that process audible by itself. macOS 14.2 or later.
- **`tone/`** is all that on the command line: `blood build tone.main -o tone && ./tone --help`.

## Good to know

- What is written to the speaker is heard after what already waits there. So the equalizer answers that much later:
  give `Speaker.open` less room for quicker, more for safer.
- `volume` is a plain factor. For a slider, its square or cube feels even.
- `File`, `Speaker` are linear: the compiler asks for `close`.
- AAC decoding can vary slightly after a seek.
- A folder's durations come from headers. A bare AAC stream or an MP3 without a Xing header can have an estimated duration.

## Windows

The Windows build keeps the original `sound.Mac` service name so the same Blood player can use either backend.
WASAPI renders in shared mode and follows the Windows multimedia default until you choose
a device under Settings → Audio output. Bloodify keeps the endpoint ID in the local profile.
If the chosen device goes away, playback pauses. Reconnect it or select another output, then press Play.
Windows keeps its own default for other apps.

The same ring, fades and elapsed-frame
accounting drive the Windows output, the Mac output and the in-memory tests.

Media Foundation decodes local WAV, MP3, AAC, ALAC and FLAC files. Mono and stereo integer PCM AIFF files
use a small separate reader. We trim encoder delay before converting to 44.1 kHz. For FLAC and MP3, Windows
can return approximate timestamps, so backward seeks count decoded frames from the beginning. Large jumps in
long files may take longer. The resampler uses a bounded sliding window.

The equalizer works on audio sent through Bloodify's speaker. Spotify Soloist keeps its own audio output on
Windows. Process loopback does not provide the exclusive routing the Mac tap uses, so live taps are unavailable.

On a Windows machine with an output device, these PowerShell commands run an optional smoke test from the
repository root. It checks the default and pinned routes with silent samples, simulates a missing device,
and checks that the withheld frames play after the user selects the default again.

```powershell
$check = Join-Path $env:TEMP "bloodify-speaker-$PID.exe"
clang -std=c17 -O2 sound/win/check/output.c sound/win/speaker.c -lole32 -lavrt -o $check
if ($LASTEXITCODE -eq 0) { & $check }
```

## Checks

`blood test sound` needs `ffmpeg`. `mac/check.sh` proves that the audio callback can't block and that its threads don't
race, and plays through 248 ways in which headphones can vanish, against a made-up Core Audio; the tap goes through its life and every failing call the same way. Neither opens a device,
makes a sound or makes a real tap: that would put macOS's question in front of whoever sits there. What needs a person and a device is `tone play`: heard clean on Bluetooth
headphones in December 2026; switching outputs and headphones while it plays was not tried.

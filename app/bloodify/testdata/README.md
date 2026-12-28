# Waveform fixture

`levels.ogg` contains six seconds of synthetic stereo test data at 44.1 kHz. The first two seconds are silent. White noise follows, with the level reduced to six percent for the final two seconds. The tests check level ranges so they tolerate differences in encoder builds.

To regenerate it, run this command in the repository root with FFmpeg and libvorbis installed.

```sh
ffmpeg -v error -y -f lavfi -i "anoisesrc=r=44100:d=6:c=white:a=0.6:seed=412" -af "volume=0:enable='lt(t,2)',volume=0.06:enable='gte(t,4)'" -ac 2 -c:a libvorbis -q:a 0 -map_metadata -1 -fflags +bitexact app/bloodify/testdata/levels.ogg
```

"""Offline Windows playback soak test. Pass a release build of bloodify.fake.main."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import wave


def check_restart(binary: Path, env: dict) -> None:
    with tempfile.TemporaryDirectory(prefix="bloodify-reload-") as root:
        state = Path(root) / "state.json"

        def play(scene):
            subprocess.run([str(binary), root, scene, "3900"], cwd=binary.parent, env=env,
                           stdout=subprocess.DEVNULL, check=True, timeout=20)
            return json.loads(state.read_text(encoding="utf-8"))

        before = play("queue-tools")
        after = play("reload")
        if not before.get("now") or len(before.get("mine", [])) != 2 or not before.get("tail"):
            raise RuntimeError("The initial queue did not load")
        for key in ("now", "mine", "context", "tail", "extra", "from", "place_in", "shuffle", "manual_now"):
            if before.get(key) != after.get(key):
                raise RuntimeError(f"Restart changed the queue field {key}")
        print(f"PASS {len(after['mine']) + len(after['tail'])} entries preserved across restart")

        # Reproduce an interrupted session at the second identical manual
        # entry, without killing another process or touching the live profile.
        if after["mine"][0] != after["mine"][1]:
            raise RuntimeError("The test needs two equal entries")
        checkpoint = {
            "written_ns": after["written_ns"] + 1_000_000, "exact": True,
            "from": after["from"], "uri": after["mine"][1], "manual": True,
            "place_in": 4294967295, "at_ms": 1500, "volume": 0.25,
            "mine_left": 0, "rows_left": len(after["tail"]),
        }
        place = state.parent / "place.json"
        place.write_text(json.dumps(checkpoint), encoding="utf-8")
        resumed = play("reload")
        if (resumed["now"] != checkpoint["uri"] or resumed["at_ms"] != 1500
                or resumed["mine"] or not resumed["manual_now"] or resumed["tail"] != after["tail"]
                or place.exists()):
            raise RuntimeError("Playback recovery did not select the correct duplicate")
        print("PASS resumed the second duplicate at 1500 ms and retained the playlist tail")

        checkpoint.update(written_ns=resumed["written_ns"] - 1_000_000, at_ms=1900)
        place.write_text(json.dumps(checkpoint), encoding="utf-8")
        if play("reload")["at_ms"] != 1500:
            raise RuntimeError("A stale recovery file displaced a newer save")
        print("PASS newer full save takes priority over an old checkpoint")


def run(binary: Path, seconds: int) -> None:
    env = os.environ.copy()
    for key in ("FAKE_KEY", "FAKE_PORT", "LOUD", "FROM", "BIG"):
        env.pop(key, None)
    env.update(BLOODIFY_BENCH_WINDOW="1", HIDDEN="1")
    check_restart(binary, env)
    with tempfile.TemporaryDirectory(prefix="bloodify-silence-") as root:
        media = Path(root) / "media"
        media.mkdir()
        for index in range(4):
            with wave.open(str(media / f"Signal {index}.wav"), "wb") as track:
                track.setparams((2, 2, 44100, 0, "NONE", "NONE"))
                track.writeframes(bytes(44100 * 4 * 3))
        state = Path(root) / "state.json"
        state.write_text(json.dumps({"folders": [str(media)]}), encoding="utf-8")
        args = [str(binary), root, "local-soak", str(seconds * 1000)]
        log = Path(root) / "player.log"
        with log.open("wb") as stream:
            result = subprocess.run(args, cwd=binary.parent, env=env, stderr=stream, timeout=seconds + 30)
        report = log.read_text(encoding="utf-8", errors="replace")
        print(report, end="")
        result.check_returncode()
        points = re.findall(r"playback ms=(\d+) transitions=(\d+) failures=(\d+) history=(\d+) memory=(\d+)MB", report)
        if not points or "on true" not in report:
            raise RuntimeError("The silent transport did not stay active")
        elapsed, count, failures, history, memory = map(int, points[-1])
        if elapsed < seconds * 1000 or count < (seconds - 3) * .30 or failures or history != min(200, count):
            raise RuntimeError("Unexpected transition count, playback failure or unbounded history")
        saved = json.loads(state.read_text(encoding="utf-8"))
        if not saved.get("exact_queue") or len(saved["context"]) != 4:
            raise RuntimeError("Local queue did not survive shutdown")
        print(f"PASS {count} transitions over {elapsed/1000:.2f}s, {memory} MB at shutdown")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("--seconds", type=int, default=30)
    opts = parser.parse_args()
    if not 15 <= opts.seconds <= 86400:
        parser.error("Choose between 15 seconds and 24 hours")
    run(opts.binary.resolve(strict=True), opts.seconds)

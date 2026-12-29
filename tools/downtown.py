"""Drive a prepared SKATE1_PLAYTEST run into Downtown and check guest swaps."""
import argparse
from datetime import datetime
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile
import time

import smoke
import test_pad

START, END = 66, 110
ASSET = "05_Quad_Downtown.sns"
FREESKATE = "XGIUserSetContextEx(user=0, context=0x8001, value=0x4)"
ROUTE = ((46, "start"), (49, "start"), (52, "down a"), (59, "start"),
         (START, "down down a"), (69, "a a a a a a"), (103, "a a a"))


def timestamp(line):
    return datetime.fromisoformat(line.split("]", 1)[0].removeprefix("["))


def analyze(log):
    lines = log.splitlines()
    if not lines or "skate1 starting" not in lines[0]:
        raise ValueError("Missing launch timestamp")
    origin = timestamp(lines[0])
    asset = arrival = None
    swaps, peaks, hitches = [], [], []
    for line in lines:
        if not any(marker in line for marker in ("Skate 1 swaps:", "Skate 1 long frame:",
                                                 ASSET, FREESKATE)):
            continue
        elapsed = (timestamp(line) - origin).total_seconds()
        if "Skate 1 swaps:" in line:
            # The first and last five-second windows may straddle the
            # boundary. Report their maxima, but gate on exact hitch times.
            if swaps and swaps[-1] < END and elapsed >= START:
                rows = smoke.hitch_rows([line])
                if not rows:
                    raise ValueError("Incomplete swap statistics")
                peaks.append(rows[0]["max_ms"])
            swaps.append(elapsed)
        elif START <= elapsed <= END:
            if "Skate 1 long frame:" in line:
                ms = float(line.partition("long frame: ms=")[2].partition(" ")[0])
                if not math.isfinite(ms) or ms <= 0:
                    raise ValueError("Invalid long frame interval")
                if ms >= 50:
                    hitches.append(dict(seconds=elapsed, ms=ms))
            elif ASSET in line:
                # The filename identifies the location even when the probe fails.
                asset = elapsed
            else:
                # Presence and the Downtown probe are on different threads.
                # Their order can reverse even on successive runs.
                arrival = elapsed

    # Swap summaries are emitted every five seconds. Require a continuous
    # sequence bracketing both boundaries, even if shutdown logged later.
    covered = any(t <= START for t in swaps) and any(t >= END for t in swaps)
    covered = covered and all(0 < b - a <= 6 for a, b in zip(swaps, swaps[1:])
                              if a < END and b > START)
    return dict(start_s=START, end_s=END, downtown_asset_s=asset, freeskate_s=arrival,
                covered=covered, long_frames=hitches,
                covering_window_max_ms=max(peaks) if covered else None,
                passed=covered and asset is not None and arrival is not None and not hitches)


def drive(proc, run):
    # Use the game's own clock origin so copying a large cache cannot shift input.
    deadline = time.monotonic() + 30
    log = run / "logs/skate1_001.log"
    while proc.poll() is None and time.monotonic() < deadline:
        if log.is_file():
            with log.open(encoding="utf-8", errors="replace") as stream:
                first = stream.readline()
            if first.endswith("\n"):
                break
        time.sleep(0.1)
    else:
        raise RuntimeError("Smoke exited or timed out before game startup")
    start = time.monotonic() + timestamp(first).timestamp() - time.time()
    for offset, actions in ROUTE:
        try:
            proc.wait(timeout=max(0, start + offset - time.monotonic()))
        except subprocess.TimeoutExpired:
            pass
        else:
            raise RuntimeError(f"Smoke exited before {offset}s input")
        print(f"{offset}s {actions}", flush=True)
        for action in actions.split():
            test_pad.send(run, action)


def launch(args):
    command = [sys.executable, smoke.__file__, "--playtest", "--skip-intro",
               "--profile", "performance", "--seconds", "118", "--backend", args.backend,
               "--seed-run", args.seed_run, "--seed-cache", args.seed_cache]
    for option in ("build", "game"):
        if value := getattr(args, option):
            command.extend(["--" + option, value])
    # Let smoke own shutdown even on a test-pad timeout. Redirect its verbose
    # report to a file so the pipe cannot fill while we are driving inputs.
    with tempfile.TemporaryDirectory() as tmp:
        output = Path(tmp) / "smoke.txt"
        with output.open("wb") as out, subprocess.Popen(command, stdout=out) as proc:
            started = time.monotonic()
            try:
                while not output.stat().st_size and proc.poll() is None:
                    if time.monotonic() - started > 15:
                        raise RuntimeError("Timed out waiting for smoke run directory")
                    time.sleep(0.05)
                with output.open() as stream:
                    path = stream.readline().strip()
                if not path:
                    raise RuntimeError("Smoke failed to create a portable run")
                run = Path(path)
                print(run, flush=True)
                drive(proc, run)
            finally:
                try:
                    proc.wait(timeout=max(0, started + 165 - time.monotonic()))
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
                    raise RuntimeError("Smoke shutdown timed out")
    return run, proc.returncode == 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", type=Path, help="Analyze a completed smoke folder offline")
    parser.add_argument("--seed-run", type=Path)
    parser.add_argument("--seed-cache", type=Path)
    parser.add_argument("--build", type=Path)
    parser.add_argument("--game", type=Path)
    parser.add_argument("--backend", choices=["vulkan"] if smoke.LINUX else ["d3d12", "vulkan"],
                        default="vulkan" if smoke.LINUX else "d3d12")
    args = parser.parse_args()
    if not args.check and not (args.seed_run and args.seed_cache):
        parser.error("Live runs require --seed-run and --seed-cache")
    try:
        run, succeeded = (args.check, True) if args.check else launch(args)
        result = analyze((run / "logs/skate1_001.log").read_text(encoding="utf-8", errors="replace"))
        smoke_report = json.loads((run / "report.json").read_text())
        result["smoke_passed"] = succeeded and smoke_report["passed"] is True
        result["passed"] = result["passed"] and result["smoke_passed"]
        report = json.dumps(result, indent=2)
        print(report)
        if not args.check:
            (run / "downtown.json").write_text(report)
        return 0 if result["passed"] else 1
    except (OSError, RuntimeError, ValueError, KeyError) as error:
        parser.exit(1, f"Downtown check failed: {error}\n")


if __name__ == "__main__":
    raise SystemExit(main())

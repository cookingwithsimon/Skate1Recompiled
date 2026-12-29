"""Run a Windows or Linux build in a new disposable portable folder, recording metrics.

Python 3.11+. No real save files are touched. Each launch has its own cache.
"""
import argparse
import ctypes
from ctypes import wintypes
import json
import math
from pathlib import Path
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
import tomllib

ROOT = Path(__file__).resolve().parents[1]
LINUX = sys.platform == "linux"
PROFILES = {
    "default": {},
    "performance": dict(scene_msaa_off=True, frame_rate_cap=30, audio_force_stereo=True,
                        audio_smooth_credits=True, input_backend="sdl"),
    "wide": dict(skate1_ultrawide=True, skate1_aspect_ratio=21 / 9,
                 window_width=1260, window_height=540, skate1_field_of_view=75.0,
                 skate1_camera_distance_scale=1.2, skate1_camera_height_offset=0.15,
                 skate1_bloom=False, skate1_fisheye=False),
    "120hz": dict(video_mode_refresh_rate=120.0, skate1_vsync_half_rate=True),
}


def summarize(log):
    backend = re.search(r"Graphics backend: (\w+)", log)
    return dict(
        backend=backend[1] if backend else None,
        loaded="XEX image loaded at" in log,
        swaps=re.findall(r"Skate 1 swaps: ([^\r\n]+)", log),
        selection=selection_metrics(log),
        audio=re.findall(r"Audio stats [^\r\n]+", log),
        xma_errors=log.count("old: input offset"),
        skipped_logos=sorted(set(re.findall(r"Skate 1 skipped startup movie (\d+)", log))),
        photo_timeouts=log.count("Skate 1 photo: capture timed out"),
        photos=log.count("Skate 1 photo: captured"),
        unknown_settings=sorted(set(re.findall(r"unknown cvar '([^']+)'", log))),
    )


def expected_logos(settings):
    # VdQueryVideoMode uses the window dimensions when there is no explicit
    # guest mode. Skate only requests EAHD_Bumper on a high-definition display.
    width = settings.get("video_mode_width", settings.get("window_width", 1280))
    height = settings.get("video_mode_height", settings.get("window_height", 720))
    return ["0", "1"] if width >= 1280 or height >= 720 else ["1"]


def portable_cache_dir(portable_run):
    return portable_run / "userdata" / "cache"


def seed_cache_from_portable(seed_run, run):
    if not (seed_run / "portable.txt").is_file():
        raise ValueError("--seed-cache must be a portable run")
    src = portable_cache_dir(seed_run)
    if not src.is_dir():
        raise ValueError("--seed-cache run has no userdata/cache")
    dst = portable_cache_dir(run)
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copytree(src, dst)


def hitch_rows(windows):
    rows = []
    for window in windows:
        fields = dict(re.findall(r"(\w+)=(\S+)", window))
        try:
            max_ms = float(fields["max_ms"])
            over_50 = int(fields["over_50ms"])
            over_100 = int(fields["over_100ms"])
            count = int(fields["n"])
        except (KeyError, ValueError):
            return None
        if (not math.isfinite(max_ms) or max_ms <= 0 or count <= 0
                or not 0 <= over_100 <= over_50 <= count):
            return None
        rows.append(dict(n=count, max_ms=max_ms, over_50ms=over_50, over_100ms=over_100))
    return rows


def hitch_totals(rows):
    return dict(worst_frame_ms=max(r["max_ms"] for r in rows),
                total_over_50ms=sum(r["over_50ms"] for r in rows),
                total_over_100ms=sum(r["over_100ms"] for r in rows))


def hitch_metrics(swaps):
    """Per-window hitch counts across every swap log line, including startup."""
    rows = hitch_rows(swaps)
    if not rows or len(rows) < 3:
        return None
    return dict(hitch_totals(rows), startup_worst_frame_ms=max(r["max_ms"] for r in rows[:2]))


def selection_metrics(log):
    """Each completed skater selection produces a separate timing window."""
    rows = hitch_rows(re.findall(r"Skate 1 selection:([^\r\n]*)", log))
    if not rows or any(row["n"] != 30 for row in rows):
        return None
    return dict(hitch_totals(rows), transitions=len(rows), frames=sum(r["n"] for r in rows))


def within_frame_limit(metrics, limit):
    return limit is None or (metrics is not None and "worst_frame_ms" in metrics
                             and metrics["worst_frame_ms"] <= limit)


def pacing_summary(swaps, log=""):
    """Measure steady guest swaps, excluding two startup windows."""
    rows = []
    for window in swaps[2:]:
        fields = dict(re.findall(r"(\w+)=(\S+)", window))
        try:
            row = {key: float(fields[key]) for key in ("n", "seconds", "median_ms",
                                                        "p95_ms", "p99_ms")}
        except (KeyError, ValueError):
            return None
        if not all(math.isfinite(value) and value > 0 for value in row.values()):
            return None
        rows.append(row)
    if not rows:
        return None
    count = sum(r["n"] for r in rows)
    seconds = sum(r["seconds"] for r in rows)
    # The log records quantiles per window. A median of those values cannot
    # give the percentile over the entire run.
    timing = dict(windows=len(rows), average_fps=round(count / seconds, 2),
                  median_window_ms={key: round(statistics.median(r[key] for r in rows), 3)
                                    for key in ("median_ms", "p95_ms", "p99_ms")},
                  worst_window_p95_ms=max(r["p95_ms"] for r in rows),
                  worst_window_p99_ms=max(r["p99_ms"] for r in rows))
    hitch = hitch_metrics(swaps)
    if hitch:
        # A slow frame can occur after the final complete five-second window.
        # The individual messages precede the window containing them.
        tail = log.rpartition("Skate 1 swaps:")[2]
        for ms in re.findall(r"Skate 1 long frame: ms=(\d+\.\d+)", tail):
            hitch["worst_frame_ms"] = max(hitch["worst_frame_ms"], float(ms))
            hitch["total_over_50ms"] += 1
            hitch["total_over_100ms"] += float(ms) >= 100
        timing.update(hitch)
    return timing


def close_window(pid):
    user32 = ctypes.windll.user32
    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def close(hwnd, _):
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(wintypes.HWND(hwnd), ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(wintypes.HWND(hwnd)):
            user32.PostMessageW(wintypes.HWND(hwnd), 0x10, 0, 0)  # WM_CLOSE
        return True
    user32.EnumWindows(close, 0)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    preset = "linux-amd64-release" if LINUX else "win-amd64-relwithdebinfo"
    parser.add_argument("--build", type=Path, default=ROOT / "out/build" / preset)
    parser.add_argument("--game", type=Path, default=ROOT / "game")
    parser.add_argument("--profile", choices=PROFILES, default="default")
    parser.add_argument("--backend", choices=["vulkan"] if LINUX else ["d3d12", "vulkan"],
                        default="vulkan" if LINUX else "d3d12")
    parser.add_argument("--seconds", type=int, default=30)
    parser.add_argument("--frame-cap", type=int, help="Override the profile's frame cap (0–240)")
    parser.add_argument("--max-p95-ms", type=float,
                        help="Fail if any five-second window after warmup exceeds this p95")
    parser.add_argument("--max-frame-ms", type=float,
                        help="Fail if any logged window exceeds this longest frame time")
    parser.add_argument("--max-selection-ms", type=float,
                        help="Require skater selection timing and limit its longest frame in ms")
    parser.add_argument("--skip-intro", action="store_true")
    parser.add_argument("--playtest", action="store_true", help="Enable a SKATE1_PLAYTEST build")
    parser.add_argument("--seed-run", type=Path, help="Copy saves from a previous portable smoke run")
    parser.add_argument("--seed-cache", type=Path,
                        help="Copy userdata/cache from a previous portable smoke run")
    args = parser.parse_args()
    if args.frame_cap is not None and not 0 <= args.frame_cap <= 240:
        parser.error("--frame-cap must be between 0 and 240")
    if args.frame_cap and args.profile == "120hz":
        parser.error("A positive cap disables the 120hz profile's half-rate mode")
    if args.max_p95_ms is not None and (not math.isfinite(args.max_p95_ms)
                                        or args.max_p95_ms <= 0 or args.seconds < 20):
        parser.error("--max-p95-ms needs a positive threshold and at least 20 seconds")
    if args.max_frame_ms is not None and (not math.isfinite(args.max_frame_ms)
                                          or args.max_frame_ms <= 0 or args.seconds < 20):
        parser.error("--max-frame-ms needs a positive threshold and at least 20 seconds")
    if args.max_selection_ms is not None and (not math.isfinite(args.max_selection_ms)
                                              or args.max_selection_ms <= 0):
        parser.error("--max-selection-ms needs a positive finite threshold")
    if not (args.game / "default.xex").is_file() or args.seconds < 10:
        parser.error("Provide an extracted game and at least 10 seconds")
    work = ROOT / "work"
    work.mkdir(exist_ok=True)
    run = Path(tempfile.mkdtemp(prefix=f"{args.backend}-{args.profile}-", dir=work))
    print(run, flush=True)
    executable = "skate1" if LINUX else "skate1.exe"
    shutil.copy2(args.build / executable, run)
    for library in args.build.glob("*.so" if LINUX else "*.dll"):
        shutil.copy2(library, run)
    (run / "portable.txt").touch()
    if args.playtest:
        (run / "playtest.txt").touch()
    if args.seed_run:
        if not (args.seed_run / "portable.txt").is_file():
            parser.error("--seed-run must be a portable run")
        for folder in (args.seed_run / "userdata").iterdir():
            if folder.is_dir() and re.fullmatch(r"[0-9a-fA-F]{16}", folder.name):
                shutil.copytree(folder, run / "userdata" / folder.name)
    if args.seed_cache:
        try:
            seed_cache_from_portable(args.seed_cache, run)
        except ValueError as err:
            parser.error(str(err))
    settings = tomllib.loads((ROOT / "config/skate1.runtime.toml").read_text())
    if LINUX:
        settings = {k: v for k, v in settings.items() if not k.startswith("d3d12_")}
    settings.update(PROFILES[args.profile], game_data_root=args.game.resolve().as_posix(),
                    gpu_backend=args.backend, audio_stats=True, skate1_frame_stats=True,
                    skate1_skip_intro_logos=args.skip_intro, mnk_mouse=False)
    if args.frame_cap is not None:
        settings["frame_rate_cap"] = args.frame_cap
    config = "".join(f"{key} = {json.dumps(val, ensure_ascii=False)}\n"
                     for key, val in settings.items())
    (run / "skate1.toml").write_text(config, encoding="utf-8")
    (run / "initial.toml").write_text(config, encoding="utf-8")
    proc = subprocess.Popen([run / executable], cwd=run)
    timed_out = False
    try:
        end = time.monotonic() + args.seconds
        while proc.poll() is None and time.monotonic() < end:
            time.sleep(0.25)
        survived = proc.poll() is None
    finally:
        if proc.poll() is None:
            if LINUX:
                proc.terminate()  # SDL handles SIGTERM as a quit request.
            else:
                close_window(proc.pid)
            try:
                proc.wait(timeout=15)
            except subprocess.TimeoutExpired:
                timed_out = True
                proc.kill()
                proc.wait()
    logs = "\n".join(p.read_text(encoding="utf-8", errors="replace")
                     for p in sorted((run / "logs").glob("*.log")))
    report = summarize(logs)
    timing = pacing_summary(report["swaps"], logs)
    report.update(pacing=timing, frame_cap=settings.get("frame_rate_cap", 0),
                  max_p95_ms=args.max_p95_ms, max_frame_ms=args.max_frame_ms,
                  max_selection_ms=args.max_selection_ms)
    report.update(profile=args.profile, seconds=args.seconds, exited=proc.returncode,
                  expected_logos=expected_logos(settings) if args.skip_intro else [],
                  survived=survived, forced_shutdown=timed_out)
    report["passed"] = bool(survived and proc.returncode == 0 and not timed_out
                            and report["backend"] == args.backend and report["loaded"]
                            and report["swaps"] and report["audio"] and not report["xma_errors"]
                            and not report["unknown_settings"] and not report["photo_timeouts"]
                            and (args.max_p95_ms is None or
                                 (timing and timing["worst_window_p95_ms"] <= args.max_p95_ms))
                            and within_frame_limit(timing, args.max_frame_ms)
                            and within_frame_limit(report["selection"], args.max_selection_ms)
                            and report["skipped_logos"] == report["expected_logos"])
    (run / "report.json").write_text(json.dumps(report, indent=2))
    print(json.dumps(report, indent=2))
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

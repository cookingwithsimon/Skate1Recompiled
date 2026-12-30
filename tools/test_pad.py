"""Send test-pad presses or capture a guest frame in a --playtest smoke run."""
import argparse
from pathlib import Path
import time

BUTTONS = dict(up=1, down=2, left=4, right=8, start=16, back=32, rb=512,
               a=4096, b=8192, x=16384, y=32768, snap=0, cover=65536, sticks=65537)


def check_sticks(log):
    """Validate the guest's directional channels, including release after each flick."""
    samples = [list(map(float, line.split("Stick test ")[1].split()))
               for line in log.splitlines() if "Stick test " in line]
    if not samples or samples[0][0] > 100 or samples[-1][0] < 9900:
        raise SystemExit("Incomplete stick test. Keep the playtest running in Freeskate.")
    hold = 0
    flicks, releases = set(), set()
    last = 0
    for ms, _, _, right, left, up, down in samples:
        if ms - last > 100:
            raise SystemExit(f"Input polling gap at {ms:g} ms")
        last = ms
        if ms < 5000 or ms % 500 < 250:
            ok = down > .98 and up == 0
            hold += ms < 5000
        elif ms % 500 < 330:
            ok = up > .98 and down == 0
            flicks.add(int(ms // 500))
        else:
            ok = up == down == 0
            releases.add(int(ms // 500))
        if not ok or max(right, left) > .05:
            raise SystemExit(f"Unexpected guest stick at {ms:g} ms. Check for other input.")
    if len(flicks) != 10 or len(releases) != 10:
        raise SystemExit("Missed a flick or release")
    return f"{hold} held samples, 10 flicks and 10 releases passed"


def send(run, action):
    if not (run / "playtest.txt").exists():
        raise SystemExit("Select a --playtest run")
    path = run / "playtest.cmd.txt"
    frame = run / ("cover-0.jpg" if action == "cover" else "frame.ppm")
    previous = frame.stat().st_mtime_ns if frame.exists() else None
    if action == "sticks":
        log = max((run / "logs").glob("skate1_*.log"), key=lambda p: p.stat().st_mtime_ns)
        offset = log.stat().st_size
    with path.open("x") as out:
        out.write(f"{BUTTONS[action]} 130\n")
    for _ in range(150):
        time.sleep(0.04)
        if not path.exists():
            if action == "sticks":
                time.sleep(11)
                print(check_sticks(log.read_bytes()[offset:].decode(errors="replace")))
                return
            if action not in ("snap", "cover"):
                time.sleep(0.32)
                return
            if frame.exists() and frame.stat().st_mtime_ns != previous:
                print(frame)
                return
    raise SystemExit(f"Timed out waiting for {action}. Check SKATE1_PLAYTEST is enabled.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path)
    parser.add_argument("actions", nargs="+", choices=BUTTONS)
    args = parser.parse_args()
    for action in args.actions:
        send(args.run, action)

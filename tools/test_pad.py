"""Send test-pad presses or capture a guest frame in a --playtest smoke run."""
import argparse
from pathlib import Path
import time

BUTTONS = dict(up=1, down=2, left=4, right=8, start=16, back=32, rb=512,
               a=4096, b=8192, x=16384, y=32768, snap=0, cover=65536)


def send(run, action):
    if not (run / "playtest.txt").exists():
        raise SystemExit("Select a --playtest run")
    path = run / "playtest.cmd.txt"
    frame = run / ("cover-0.jpg" if action == "cover" else "frame.ppm")
    previous = frame.stat().st_mtime_ns if frame.exists() else None
    with path.open("x") as out:
        out.write(f"{BUTTONS[action]} 130\n")
    for _ in range(150):
        time.sleep(0.04)
        if not path.exists():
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

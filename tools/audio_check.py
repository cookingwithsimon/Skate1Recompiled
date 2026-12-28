"""Check post-mix audio levels and underruns in one portable smoke run.

Uses only aggregate audio_stats counters. Measures the mix submitted to SDL,
before device conversion, OS processing and speakers. Full scale is a warning
sign for clipping, not proof of distortion. Quiet game sections are legitimate.
"""
import argparse
import json
import math
from pathlib import Path
import re


def summarize(lines):
    rows = []
    for line in lines:
        if "Audio stats (" not in line:
            continue
        fields = dict(re.findall(r"(\w+)=([0-9.]+)", line))
        try:
            row = {k: int(fields[k]) for k in (
                "frames", "silence_chunks", "active_chunks", "full_scale_samples",
                "samples", "max_callback_gap")}
            row.update(rms=float(fields["rms"]), peak=float(fields["peak"]))
        except (KeyError, ValueError) as error:
            raise ValueError("Missing or malformed output levels. Use a current audio_stats log.") from error
        rows.append(row)
    if not rows:
        raise ValueError("No audio windows. Enable audio_stats and wait for playback.")

    samples = sum(r["samples"] for r in rows)
    energy = sum(r["rms"] ** 2 * r["samples"] for r in rows)
    active = sum(r["active_chunks"] for r in rows)
    silence = sum(r["silence_chunks"] for r in rows)
    return {
        "windows": len(rows),
        "guest_chunks": sum(r["frames"] for r in rows),
        "active_chunks": active,
        "first_window_silence_chunks": rows[0]["silence_chunks"],
        "later_silence_chunks": silence - rows[0]["silence_chunks"],
        "inserted_silence_ms": round(silence * 256 * 1000 / 48000, 2),
        "max_callback_gap_ms": max(r["max_callback_gap"] for r in rows),
        "rms": round(math.sqrt(energy / samples), 6) if samples else 0,
        "peak": max(r["peak"] for r in rows),
        "full_scale_samples": sum(r["full_scale_samples"] for r in rows),
        "samples": samples,
        "signal_present_without_underruns": bool(active and samples and not silence),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path, help="Portable run directory, report.json or log file")
    path = parser.parse_args().run
    if path.is_dir():
        path = path / "report.json"
    try:
        data = path.read_text(encoding="utf-8", errors="replace")
        lines = json.loads(data)["audio"] if path.suffix == ".json" else data.splitlines()
        result = summarize(lines)
    except (OSError, ValueError, KeyError) as error:
        parser.error(str(error))
    print(json.dumps(result, indent=2))
    return 0 if result["signal_present_without_underruns"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

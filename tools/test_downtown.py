"""Offline regression tests for the Downtown route."""
from datetime import datetime, timedelta
import unittest

import downtown


def log(*extra, asset=87, arrival=88, skip=None):
    origin = datetime(2026, 12, 29, 23, 59)
    events = [(0, "skate1 starting"), (asset, r"FAILED: path='d:\05_Quad_Downtown.sns'"),
              (arrival, "XGIUserSetContextEx(user=0, context=0x8001, value=0x4)"),
              (118, "Window closing"), *extra]
    summary = "Skate 1 swaps: n=150 seconds=5.000 max_ms=34.15 over_50ms=0 over_100ms=0"
    events.extend((t, summary) for t in range(65, 111, 5) if t != skip)
    return "\n".join(f"[{origin + timedelta(seconds=t)}] [info] {message}"
                     for t, message in sorted(events))


class DowntownTests(unittest.TestCase):
    def test_ignores_unrelated_hitches_across_midnight(self):
        hitch = "Skate 1 long frame: ms=99.50"
        result = downtown.analyze(log((65.999, hitch), (110.001, hitch)))
        self.assertTrue(result["passed"])
        self.assertEqual(result["freeskate_s"], 88)

    def test_threshold_and_boundaries_are_inclusive(self):
        for t in (66, 70.713, 110):
            with self.subTest(t=t):
                result = downtown.analyze(log((t, "Skate 1 long frame: ms=50.00 limiter_ms=0")))
                self.assertFalse(result["passed"])
                self.assertEqual(result["long_frames"], [dict(seconds=t, ms=50)])

    def test_requires_downtown_and_player_one_freeskate_in_window(self):
        self.assertTrue(downtown.analyze(log(asset=88.020))["passed"])
        for text in (log(asset=65), log(arrival=111),
                     log().replace("Downtown", "Library"), log().replace("user=0", "user=1")):
            self.assertFalse(downtown.analyze(text)["passed"])

    def test_shutdown_cannot_substitute_for_swap_coverage(self):
        for missing in (65, 90, 110):
            self.assertFalse(downtown.analyze(log(skip=missing))["passed"])

    def test_maximum_includes_window_covering_end(self):
        start, _, end = log().rpartition("max_ms=34.15")
        sample = start + "max_ms=39.00" + end
        self.assertEqual(downtown.analyze(sample)["covering_window_max_ms"], 39)
        with self.assertRaises(ValueError):
            downtown.analyze(log().replace("max_ms=34.15", "max_ms=nan"))

    def test_invalid_timing_is_an_error(self):
        for text in ("", log((70, "Skate 1 long frame: ms=nan")),
                     log().replace("23:59:00", "unknown")):
            with self.assertRaises(ValueError):
                downtown.analyze(text)


if __name__ == "__main__":
    unittest.main()

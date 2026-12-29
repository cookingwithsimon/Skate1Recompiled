"""Regression tests for diagnostics without a game install or audio device."""
import tempfile
import unittest
from pathlib import Path

import audio_check
import smoke


class SmokeTests(unittest.TestCase):
    def test_selection_limit_only_measures_selection_frames(self):
        log = ("Skate 1 long frame: ms=500.00\n"
               "[info] Skate 1 selection: n=30 max_ms=104.25 over_50ms=2 over_100ms=1\r\n"
               "Skate 1 selection: n=30 max_ms=60.00 over_50ms=1 over_100ms=0")
        result = smoke.summarize(log)["selection"]
        self.assertEqual(result, dict(transitions=2, frames=60, worst_frame_ms=104.25,
                                      total_over_50ms=3, total_over_100ms=1))
        self.assertTrue(smoke.within_frame_limit(result, 104.25))
        self.assertFalse(smoke.within_frame_limit(result, 104))

    def test_selection_limit_requires_complete_measurements(self):
        good = "Skate 1 selection: n=30 max_ms=35.00 over_50ms=0 over_100ms=0\n"
        self.assertTrue(smoke.within_frame_limit(smoke.selection_metrics(good), 40))
        self.assertTrue(smoke.within_frame_limit(None, None))
        for log in ("", good + "Skate 1 selection:", good + good.split(" over_100ms")[0],
                    good.replace("n=30", "n=29"), good.replace("35.00", "nan"),
                    good.replace("over_100ms=0", "over_100ms=1")):
            with self.subTest(log=log):
                self.assertFalse(smoke.within_frame_limit(smoke.selection_metrics(log), 40))

    @staticmethod
    def _swap_line(**fields):
        base = dict(n=150, seconds=5.0, fps=30, median_ms=33.33, p95_ms=33.5, p99_ms=34,
                    max_ms=40, over_50ms=0, over_100ms=0)
        base.update(fields)
        return " ".join(f"{key}={value}" for key, value in base.items())

    def test_frame_timing_uses_complete_windows_after_warmup(self):
        warmup = "n=80 seconds=5.000 fps=16 median_ms=50 p95_ms=120 p99_ms=180"
        normal = "n=150 seconds=5.000 fps=30 median_ms=33.33 p95_ms=33.5 p99_ms=34"
        slow = "n=120 seconds=6.000 fps=20 median_ms=48 p95_ms=60 p99_ms=80"
        result = smoke.pacing_summary([warmup, warmup, normal, slow, normal])
        self.assertEqual(result["windows"], 3)
        self.assertEqual(result["average_fps"], 26.25)
        self.assertEqual(result["median_window_ms"]["p95_ms"], 33.5)
        self.assertEqual(result["worst_window_p95_ms"], 60)
        self.assertEqual(result["worst_window_p99_ms"], 80)

    def test_missing_or_incomplete_timing_cannot_pass_a_limit(self):
        self.assertIsNone(smoke.pacing_summary([]))
        self.assertIsNone(smoke.pacing_summary(["start", "start", "n=150 seconds=5"]))

    def test_hitch_metrics_aggregate_every_window_including_startup(self):
        swaps = [
            self._swap_line(n=80, over_50ms=2, over_100ms=1, max_ms=220),
            self._swap_line(n=90, over_50ms=1, over_100ms=0, max_ms=180),
            self._swap_line(over_50ms=0, over_100ms=0, max_ms=35),
            self._swap_line(over_50ms=3, over_100ms=2, max_ms=160),
        ]
        result = smoke.pacing_summary(swaps)
        self.assertEqual(result["startup_worst_frame_ms"], 220)
        self.assertEqual(result["worst_frame_ms"], 220)
        self.assertEqual(result["total_over_50ms"], 6)
        self.assertEqual(result["total_over_100ms"], 3)

    def test_old_swap_logs_keep_steady_pacing_without_hitch_fields(self):
        warmup = "n=80 seconds=5.000 fps=16 median_ms=50 p95_ms=120 p99_ms=180"
        normal = "n=150 seconds=5.000 fps=30 median_ms=33.33 p95_ms=33.5 p99_ms=34"
        result = smoke.pacing_summary([warmup, warmup, normal])
        self.assertEqual(result["windows"], 1)
        self.assertNotIn("worst_frame_ms", result)

    def test_hitch_after_final_window_is_counted_once(self):
        swaps = [self._swap_line()] * 3
        log = ("Skate 1 long frame: ms=61.01\nSkate 1 swaps: " + swaps[-1] +
               "\nSkate 1 long frame: ms=155.20 previous_swap_ms=151.00")
        result = smoke.pacing_summary(swaps, log)
        self.assertEqual(result["worst_frame_ms"], 155.2)
        self.assertEqual(result["total_over_50ms"], 1)
        self.assertEqual(result["total_over_100ms"], 1)

    def test_invalid_hitch_counts_do_not_pass(self):
        for bad in ("inf", -1, 1.5, 151):
            self.assertIsNone(smoke.hitch_metrics([self._swap_line(over_50ms=bad)] * 3))
        self.assertIsNone(smoke.hitch_metrics([self._swap_line(over_100ms=1)] * 3))

    def test_hitch_metrics_fail_closed_when_any_window_lacks_fields(self):
        complete = self._swap_line()
        incomplete = ("n=150 seconds=5.000 fps=30 median_ms=33.33 p95_ms=33.5 p99_ms=34 "
                      "max_ms=40 over_50ms=0")
        swaps = [complete, complete, complete, incomplete]
        result = smoke.pacing_summary(swaps)
        self.assertNotIn("worst_frame_ms", result)
        self.assertIsNone(smoke.hitch_metrics(swaps))

    def test_seed_cache_copies_portable_userdata_cache_only(self):
        with tempfile.TemporaryDirectory() as temp:
            temp = Path(temp)
            seed = temp / "seed"
            run = temp / "run"
            seed.mkdir()
            run.mkdir()
            (seed / "portable.txt").touch()
            cache = seed / "userdata" / "cache" / "shaders" / "shareable"
            cache.mkdir(parents=True)
            (cache / "cached.shader").write_text("shader", encoding="utf-8")
            (seed / "userdata" / "B13E07DFF9AB6772").mkdir(parents=True)

            smoke.seed_cache_from_portable(seed, run)

            self.assertEqual((run / "userdata" / "cache" / "shaders" / "shareable"
                              / "cached.shader").read_text(encoding="utf-8"), "shader")
            self.assertFalse((run / "userdata" / "B13E07DFF9AB6772").exists())
            self.assertEqual((cache / "cached.shader").read_text(encoding="utf-8"), "shader")

    def test_hd_bumper_follows_guest_mode(self):
        self.assertEqual(smoke.expected_logos({}), ["0", "1"])
        self.assertEqual(smoke.expected_logos(smoke.PROFILES["wide"]), ["1"])
        for width, height in ((1280, 540), (1260, 720)):
            self.assertEqual(smoke.expected_logos(
                dict(window_width=width, window_height=height)), ["0", "1"])

    def test_capture_timeout_is_reported(self):
        report = smoke.summarize("Skate 1 photo: capture timed out, readback restored")
        self.assertEqual(report["photo_timeouts"], 1)
        self.assertEqual(report["photos"], 0)

    def test_signal_and_underruns_are_independent(self):
        def window(silence, active):
            return (f"Audio stats (5.0s): frames=900 silence_chunks={silence} "
                    f"active_chunks={active} full_scale_samples=0 samples=460800 "
                    "max_callback_gap=11ms rms=0.010000 peak=0.270000")

        silent = window(0, 0)
        active = window(0, 900)
        self.assertFalse(audio_check.summarize([silent])["signal_present_without_underruns"])
        self.assertTrue(audio_check.summarize([silent, active])["signal_present_without_underruns"])
        for i in range(2):
            windows = [active, active]
            windows[i] = window(42, 900)
            result = audio_check.summarize(windows)
            self.assertEqual(result["inserted_silence_ms"], 224)
            self.assertEqual(result["first_window_silence_chunks"], 42 if i == 0 else 0)
            self.assertFalse(result["signal_present_without_underruns"])

    def test_missing_levels_cannot_pass(self):
        with self.assertRaises(ValueError):
            audio_check.summarize(["Audio stats (5.0s): frames=900 silence_chunks=0"])


if __name__ == "__main__":
    unittest.main()

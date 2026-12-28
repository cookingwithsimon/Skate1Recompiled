"""Regression tests for diagnostics without a game install or audio device."""
import unittest

import audio_check
import smoke


class SmokeTests(unittest.TestCase):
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

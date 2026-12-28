"""Regression tests for diagnostics without a game install or audio device."""
import unittest

import audio_check
import smoke


class SmokeTests(unittest.TestCase):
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

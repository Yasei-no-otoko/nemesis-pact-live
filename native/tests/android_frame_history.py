"""Deterministic tests for the Android frame timing report. No adb or Android SDK needed."""
import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location(
    "measure", Path(__file__).resolve().parents[1] / "scripts" / "measure-android.py")
measure = importlib.util.module_from_spec(spec)
spec.loader.exec_module(measure)


class FrameHistoryTests(unittest.TestCase):
    def test_presentation_only(self):
        text = "16666666\n10 40 20\n1 0 2\n3 9223372036854775807 5\n7 -1 6\n8 32 9\n11 40 12\n"
        self.assertEqual(measure.parse_times(text), [32, 40])
        self.assertEqual(measure.parse_times("No layer\n"), [])

    def test_overlap_does_not_double_count(self):
        history = measure.History([10, 20, 30])
        self.assertEqual(history.update([20, 30, 40]), 1)
        self.assertEqual(history.update([20, 30, 40]), 0)
        self.assertEqual(history.update([30, 40, 50]), 1)
        self.assertEqual(history.deltas, [10, 10])
        self.assertEqual(history.gaps, 0)

    def test_missing_ring_does_not_invent_delay(self):
        history = measure.History([1, 10])
        self.assertEqual(history.update([1000, 1010, 1030]), 2)
        self.assertEqual(history.deltas, [10, 20])
        self.assertEqual(history.gaps, 1)

    def test_surface_reset_and_no_frames(self):
        with self.assertRaises(RuntimeError):
            measure.History([])
        history = measure.History([50])
        for values in ([], [20, 40]):
            with self.assertRaises(RuntimeError):
                history.update(values)
        with self.assertRaises(RuntimeError):
            history.summary()

    def test_units_and_nearest_rank(self):
        history = measure.History([1])
        history.update([1 + n * 1_000_000 for n in (0, 10, 30, 70, 160, 500)])
        data = history.summary()
        self.assertEqual(data["sampled_fps"], 10)
        self.assertEqual(data["sampled_seconds"], .5)
        self.assertEqual(data["interval_ms"]["p50"], 40)
        self.assertEqual(data["interval_ms"]["p99"], 340)
        self.assertEqual(data["over_50_ms"], 2)
        self.assertEqual(data["over_250_ms"], 1)

    def test_layer_is_specific_to_this_activity(self):
        for text in (measure.ACTIVITY, measure.ACTIVITY + "#51",
                     "RequestedLayerState{" + measure.ACTIVITY + "#731 parentId=8}"):
            self.assertIsNotNone(measure.LAYER.match(text))
        for text in ("other.app/" + measure.ACTIVITY, measure.ACTIVITY + "Backup",
                     "Surface(name=" + measure.ACTIVITY + ")", measure.ACTIVITY + ";echo"):
            self.assertIsNone(measure.LAYER.match(text))


if __name__ == "__main__":
    unittest.main()

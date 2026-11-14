#!/usr/bin/env python3
"""python3 tests/test_frames.py — eval/chrome/frames.py pure parts (no Chrome needed)."""
import importlib.util
import os
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
spec = importlib.util.spec_from_file_location("frames", os.path.join(ROOT, "eval", "chrome", "frames.py"))
frames = importlib.util.module_from_spec(spec)
spec.loader.exec_module(frames)


class SummaryTest(unittest.TestCase):
    def test_summarize(self):
        s = frames.summarize([16.7] * 99 + [50.0])
        self.assertEqual(s["n"], 100)
        self.assertAlmostEqual(s["p50"], 16.7)
        self.assertGreater(s["p99"], 17.0)   # linear interpolation toward the 50 ms outlier
        self.assertEqual(s["long_frames"], 1)

    def test_summarize_empty(self):
        s = frames.summarize([])
        self.assertEqual((s["n"], s["p50"], s["p95"], s["p99"], s["long_frames"]), (0, 0.0, 0.0, 0.0, 0))


class WebSocketFrameTest(unittest.TestCase):
    def roundtrip(self, payload):
        data = frames.ws_encode_text(payload)
        self.assertEqual(data[1] & 0x80, 0x80, "client frames are masked")
        got, rest = frames.ws_decode(data)
        self.assertEqual(got, payload)
        self.assertEqual(rest, b"")

    def test_short_frame(self):
        self.roundtrip("x" * 100)

    def test_medium_frame(self):
        self.roundtrip("y" * 200)          # 16-bit length form

    def test_long_frame(self):
        self.roundtrip("z" * 70000)        # 64-bit length form

    def test_incomplete_returns_none(self):
        data = frames.ws_encode_text("hello world")
        got, rest = frames.ws_decode(data[:5])
        self.assertIsNone(got)
        self.assertEqual(rest, data[:5])


if __name__ == "__main__":
    unittest.main()

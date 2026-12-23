import unittest
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
from profile_boot import Profile


class ProfileTest(unittest.TestCase):
    def test_empty(self):
        p = Profile().snapshot()
        self.assertIsNone(p["secondsAfterLastDraw"])
        self.assertIsNone(p["uniformTail"])

    def test_light(self):
        p = Profile(fifo=False)
        p.accept("NOVA_FRAME_TICK 99 0")
        p.accept("NOVA_FRAME_TICK 1000099 1")
        p.accept("Scheduler invalid mutex op=1 thread=2 owner=0 queue=0")
        data = p.snapshot()
        self.assertIsNone(data["draws"])
        self.assertIsNone(data["uniformTail"])
        self.assertEqual(data["firstDrawSec"], 1.0)
        self.assertEqual(data["invalidMutexReports"], 1)

    def test_tail(self):
        p = Profile()
        for line in ("vulkan draw vertices=3 textured=0", "vulkan present",
                     "scanout buffer=1 bytes=128 uniform=0", "NOVA_FRAME_TICK 1 1",
                     "scanout buffer=1 bytes=128 uniform=0", "NOVA_FRAME_TICK 15 0",
                     "scanout buffer=2 bytes=128 uniform=1", "NOVA_FRAME_TICK 1500001 0"):
            p.accept(line)
        data = p.snapshot()
        self.assertEqual((data["flips"], data["withDraws"], data["draws"]), (3, 1, 1))
        self.assertEqual((data["uniformTail"], data["flipsAfterLastDraw"]), (1, 2))
        self.assertEqual(data["secondsAfterLastDraw"], 1.5)

    def test_ticks(self):
        p = Profile()
        p.accept("NOVA_FRAME_TICK 20 0")
        for item in ("NOVA_FRAME_TICK 19 0", "NOVA_FRAME_TICK 20 2"):
            with self.assertRaises(ValueError):
                p.accept(item)

    def test_diagnostics(self):
        p = Profile()
        p.accept("HLE interval abcd1234=50")
        p.accept("HLE interval abcd1234=7")
        self.assertTrue(p.accept("Scheduler steps=1024 thread1=3"))
        p.accept("NOVA PS3: guest memory access denied (PPU thread=1 pc=3941344 opcode=32 read ea=24)")
        self.assertEqual(p.snapshot()["fault"]["pc"], "0x3c23e0")
        self.assertEqual(p.snapshot()["fault"]["ea"], "0x18")
        self.assertEqual(p.snapshot()["topReportedHle"]["abcd1234"], 57)

    def test_redaction(self):
        p = Profile()
        p.accept("NOVA PS3: example private path")
        self.assertNotIn("private", str(p.snapshot()))


if __name__ == "__main__":
    unittest.main()

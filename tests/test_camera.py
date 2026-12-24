# Copyright (C) 2026 milrt <milrt@proton.me>
# SPDX-License-Identifier: GPL-3.0-or-later

"""The Camera tile. Without a picture the viewfinder is empty.
Some tests send the QR codes like NS would.
Others show a picture to the camera, and NS decodes it.
"""

import hashlib
import unittest

from case import device_keys
from pictures import SIDE, CameraCase, qr_picture
from sim import CAMERA_VIEW, LEFT, MIDDLE, RIGHT, WEB, Sim
from ur import Encoder

DIM_TICKS = 500  # 10 s of 20 ms ticks, display.c
CODE_MAX = 64  # BITCOIN_CAMERA_CODE_MAX
LINE = 21  # chars of font_mono_16 per line under the picture
PSA_ERROR_INVALID_ARGUMENT = -135


class CameraTest(CameraCase):
    def test_any_key_goes_back_to_the_tile(self):
        for key in (LEFT, MIDDLE, RIGHT):
            sim = self.start()
            sim.keys(*device_keys("Camera", "empty"))
            self.assertEqual(sim.text(), "")  # the viewfinder only, no text
            sim.keys(key)
            self.assertIn("Camera | viewfinder", sim.text())

    def test_viewfinder_stays_lit_and_still_locks(self):
        sim = self.open_test_wallet()
        sim.keys(*device_keys("Camera"))
        sim.ok(f"ticks {DIM_TICKS + 2}")
        self.assertEqual(sim.ok("light"), "100")  # nobody presses keys while aiming
        sim.ok(f"ticks {self.LOCK_TICKS + 2}")
        self.assertIn("state=1", sim.ok("ns status"))  # the lock still comes
        sim.ok(f"ticks {DIM_TICKS + 2}")
        self.assertEqual(sim.ok("light"), "10")  # the status screen dims again

    def camera(self):
        sim = self.start()
        sim.keys(*device_keys("Camera", "empty"))
        return sim

    def send_code(self, sim, code: bytes) -> str:
        """Sends a code like NS does after a decode, and returns the text on the panel."""
        st, (open_,) = sim.ipc(CAMERA_VIEW, [b"", code], [4])
        self.assertEqual(st, 0)
        self.assertEqual(open_, b"\x01\0\0\0")
        sim.ok("ticks 2")
        return sim.text()

    def test_code_shows_under_the_picture(self):
        sim = self.camera()
        self.assertEqual(self.send_code(sim, b"bc1qexample"), "bc1qexample")
        self.assertEqual(self.send_code(sim, b"next code"), "next code")

    def test_code_that_fits_has_no_mark(self):
        sim = self.camera()
        code = bytes(range(0x41, 0x41 + 2 * LINE))
        text = self.send_code(sim, code)
        self.assertEqual(text, f"{code[:LINE].decode()} | {code[LINE:].decode()}")

    def test_long_code_is_cut_with_a_mark(self):
        sim = self.camera()
        code = b"x" * (2 * LINE + 1)
        self.assertEqual(self.send_code(sim, code), f"{'x' * LINE} | {'x' * (LINE - 3)} | ...")
        # Even the longest code that NS sends, cut to its limit, is longer than the lines.
        text = self.send_code(sim, b"y" * CODE_MAX)
        self.assertTrue(text.endswith(" | ..."))

    def test_bytes_that_are_not_text_show_as_question_marks(self):
        sim = self.camera()
        self.assertEqual(self.send_code(sim, b"ab\x00\x7f\xffcd"), "ab???cd")

    def test_too_long_code_is_refused(self):
        sim = self.camera()
        st, _ = sim.ipc(CAMERA_VIEW, [b"", b"z" * (CODE_MAX + 1)], [4])
        self.assertEqual(st, PSA_ERROR_INVALID_ARGUMENT)
        sim.ok("ticks 2")
        self.assertEqual(sim.text(), "")

    def test_code_is_gone_when_the_screen_opens_again(self):
        sim = self.camera()
        self.send_code(sim, b"old code")
        sim.keys(LEFT)
        sim.keys(RIGHT)  # the Camera tile has the focus again
        self.assertEqual(sim.text(), "")

    def test_camera_reads_a_qr_code(self):
        sim = self.camera()
        self.assertEqual(self.dark_pixels(sim), 0)
        self.show_picture(sim, qr_picture("bc1qexample"), 5)  # lineqr needs three to find a code
        self.assertEqual(sim.text(), "bc1qexample")
        self.assertGreater(self.dark_pixels(sim), 500)
        self.show_picture(sim, qr_picture("next code"), 5)
        self.assertEqual(sim.text(), "next code")
        self.show_picture(sim, b"\xff" * SIDE * SIDE)
        self.assertEqual(self.dark_pixels(sim), 0)
        self.assertEqual(sim.text(), "next code")  # the last code stays

    def test_camera_runs_only_while_the_screen_is_open(self):
        sim = self.camera()
        self.show_picture(sim, qr_picture("first"), 5)
        sim.keys(LEFT)
        sim.ok("wait 500")  # NS asks every 200 ms if the screen is open
        path = self.card / "picture.gray"
        reply = sim.cmd(f"camera {'/sigu/card/picture.gray' if WEB else path}")
        self.assertEqual(reply, "err the camera is off")
        sim.keys(RIGHT)
        self.show_picture(sim, qr_picture("second"), 5)
        self.assertEqual(sim.text(), "second")

    def test_cam_ur_reads_a_psbt_with_the_viewfinder_open(self):
        sim = self.camera()
        self.show_picture(sim, qr_picture("before"), 5)
        self.assertEqual(sim.text(), "before")
        psbt = bytes(range(256)) + bytes(212)
        sim.ok("cam ur 60")
        one, two, three = (qr_picture(p.upper()) for p in Encoder(psbt).parts(1, 3))
        for picture in (one, two):
            self.show_slowly(sim, picture)
            self.assertEqual(sim.text(), "before")  # the scan takes every code
            self.assertGreater(self.dark_pixels(sim), 500)  # and the viewfinder still shows
        self.show_slowly(sim, three)
        log = self.wait_log(sim, "cam ur: 0")
        for line in ("1 of 3", "2 of 3", "3 of 3", "PSBT: 468 bytes in ",
                     "SHA-256 " + hashlib.sha256(psbt).hexdigest()):
            self.assertIn(line, log)
        self.show_picture(sim, qr_picture("after"), 5)  # the screen has the codes again
        self.assertEqual(sim.text(), "after")

    def test_cam_ur_with_the_shells_camera_and_a_late_viewfinder(self):
        sim = self.start()
        sim.ok("cam init")
        self.wait_log(sim, "cam init: 0")
        sim.ok("cam ur 60")
        one, two = Encoder(bytes(300)).parts(1, 2)
        self.show_slowly(sim, qr_picture(one.upper()))
        self.wait_log(sim, "1 of 2")
        sim.keys(*device_keys("Camera", "empty"))
        self.show_slowly(sim, qr_picture(two.upper()))
        self.wait_log(sim, "cam ur: 0")

    def test_cam_ur_ends_with_the_camera(self):
        sim = self.camera()
        sim.keys(LEFT)
        sim.ok("wait 500")
        sim.ok("cam ur")
        self.wait_log(sim, "Run cam init first")
        self.wait_log(sim, "cam ur: -")
        sim.keys(RIGHT)
        self.show_picture(sim, qr_picture("first"), 3)
        sim.ok("cam ur 60")
        sim.keys(LEFT)
        self.wait_log(sim, "The camera stopped.")

    def test_other_screens_dim(self):
        sim = self.open_test_wallet()
        sim.keys(*device_keys("Verify"))
        sim.ok(f"ticks {DIM_TICKS + 2}")
        self.assertEqual(sim.ok("light"), "10")


if __name__ == "__main__":
    unittest.main()

# Copyright (C) 2026 milrt <milrt@proton.me>
# SPDX-License-Identifier: GPL-3.0-or-later

"""QR codes as pictures for the sim's camera, and the base class of the tests that show them."""

import sys
import time

from case import WalletTest, png_rgb
from sim import ROOT, WEB, Sim

sys.path.append(str(ROOT.parent / "external/qrcodegen/python"))

import qrcodegen  # noqa: E402

SIDE = 480  # of the camera's picture
MODULE = 6  # pixels of a QR module in it, fewer when the code does not fit
VIEW_X, VIEW_Y, VIEW_SIZE = 40, 24, 160  # the viewfinder on the panel


def qr_picture(text: str) -> bytes:
    """The camera's picture of an upright QR code, dark gray on light gray, in the middle."""
    qr = qrcodegen.QrCode.encode_text(text, qrcodegen.QrCode.Ecc.LOW)
    module = min(MODULE, SIDE // (qr.get_size() + 4))  # with some light around
    edge = (SIDE - qr.get_size() * module) // 2
    return bytes(
        40 if qr.get_module((x - edge) // module, (y - edge) // module) else 200
        for y in range(SIDE) for x in range(SIDE))


class CameraCase(WalletTest):
    def show_picture(self, sim: Sim, gray: bytes, times: int = 1) -> None:
        path = self.card / "picture.gray"
        path.write_bytes(gray)
        for _ in range(times):
            sim.ok(f"camera {'/sigu/card/picture.gray' if WEB else path}")
        sim.ok("wait 100")  # NS sends the picture, and the panel draws it on a tick

    def dark_pixels(self, sim: Sim) -> int:
        """Dark pixels in the viewfinder."""
        width, _, raw = png_rgb(self.shot_bytes(sim, "view.png"))
        rows = (y * (1 + width * 3) + 1 for y in range(VIEW_Y, VIEW_Y + VIEW_SIZE))
        return sum(raw[row + x * 3] < 128
                   for row in rows for x in range(VIEW_X, VIEW_X + VIEW_SIZE))

    def wait_log(self, sim: Sim, text: str) -> str:
        """The log, once `text` is in it."""
        for _ in range(100):
            log = sim.read_log()
            if text in log:
                return log
            time.sleep(0.05)
        self.fail(f"no {text!r} in the log:\n{log}")

    def show_slowly(self, sim: Sim, gray: bytes) -> None:
        """At a pace the scan can follow: it looks every 20 ms, and a frame of the device is 120."""
        for _ in range(5):
            self.show_picture(sim, gray)

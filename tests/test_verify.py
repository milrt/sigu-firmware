# Copyright (C) 2026 milrt <milrt@proton.me>
# SPDX-License-Identifier: GPL-3.0-or-later

"""Verify device, and the code of the verify page (verify/verify.js in node)
with what the sim signs. We don't test the camera and the layout of the page.
"""

import glob
import json
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from case import PIN, ABANDON, WalletTest, png_rgb
from sim import LEFT, MIDDLE, RIGHT, ROOT, Sim

NODE = shutil.which("node") or next(iter(glob.glob("/opt/emsdk/node/*/bin/node")), None)
JSQR = Path(os.environ.get("SIGU_JSQR", ROOT.parent / "external/jsqr/dist/jsQR.js"))
CODE = "904217"


def page(*args: str) -> dict:
    out = subprocess.run([NODE, str(ROOT / "tests/verify_page.mjs"), *args],
                         check=True, capture_output=True, text=True).stdout
    return json.loads(out)


def attest(sim: Sim, code: str) -> bytes:
    """What the QR code on the screen holds for this code.
    It is a sim command, so the tests don't have to decode a QR code.
    """
    return bytes.fromhex(sim.ok(f"attest {code}"))


def check(qr: bytes, code: str, units: str = "[]") -> dict:
    return page("check", qr.hex(), code, units)


def rgba(png: bytes) -> tuple[int, int, bytes]:
    """The sim only writes filter 0, so each row is a 0 and then the RGB bytes."""
    width, height, raw = png_rgb(png)
    out = bytearray()
    for y in range(height):
        row = raw[y * (1 + width * 3) + 1 : (y + 1) * (1 + width * 3)]
        for x in range(width):
            out += row[3 * x : 3 * x + 3] + b"\xff"
    return width, height, bytes(out)


class VerifyTest(WalletTest):
    def open_verify(self, sim: Sim, menu: str) -> None:
        """From the status screen. `menu` is the key that opens the menu there."""
        sim.keys(menu, *[MIDDLE] * 7, RIGHT)
        sim.ok("wait 100")
        self.assertIn("Verify device", sim.text())

    def enter_code(self, sim: Sim, code: str) -> None:
        for d in code:
            sim.keys(*[MIDDLE] * (int(d) + 1), RIGHT)

    def test_shows_the_qr_with_an_open_wallet(self):
        sim = self.open_abandon(self.start())
        self.open_verify(sim, RIGHT)
        self.enter_code(sim, CODE)
        sim.keys(RIGHT)  # done
        sim.ok("wait 100")
        self.assertNotIn("cannot sign", sim.text())
        self.assertNotIn("9 0 4", sim.text())
        sim.keys(MIDDLE)  # any key goes back to the menu
        sim.ok("wait 100")
        self.assertIn("Menu", sim.text())

    def test_takes_exactly_six_digits(self):
        sim = self.start()
        self.open_verify(sim, MIDDLE)
        self.enter_code(sim, CODE[:5])
        sim.keys(RIGHT)  # five digits are not enough
        sim.ok("wait 100")
        self.assertIn("9 0 4 2 1 _", sim.text())
        self.enter_code(sim, CODE[5])
        sim.keys(MIDDLE)  # there is no seventh digit
        sim.ok("wait 100")
        self.assertIn("9 0 4 2 1 7", sim.text())
        self.assertNotIn("_", sim.text())

    def test_signs_only_codes(self):
        sim = self.start()
        for bad in ("90421", "9042170", "90421x"):
            self.assertTrue(sim.cmd(f"attest {bad}").startswith("err"), bad)

    def test_pin_stays_hidden_after_a_code(self):
        sim = self.start()
        sim.ok(f"wallet setup {PIN} {ABANDON}")
        sim.ok("wait 1200")
        self.open_verify(sim, MIDDLE)
        self.enter_code(sim, "77")
        sim.keys(LEFT, LEFT, LEFT, LEFT)  # two digits, cancel, then the menu
        sim.ok("wait 1200")
        sim.keys(RIGHT)  # unlock
        self.enter_code(sim, "77")
        sim.ok("wait 100")
        self.assertIn("* * _", sim.text())
        self.assertNotIn("7", sim.text())


@unittest.skipUnless(NODE, "needs node")
class VerifyPageTest(WalletTest):
    def test_signed_device_not_in_the_list(self):
        sim = self.start()
        qr = attest(sim, CODE)
        r = check(qr, CODE)
        self.assertEqual((len(qr), r["result"], r["pubkey"]), (130, "uncertified", qr[1:66].hex()))
        self.assertEqual(check(qr, "904218")["result"], "mismatch")
        # The same device has the same key for the next code.
        again = attest(sim, "000000")
        self.assertEqual(again[1:66], qr[1:66])
        self.assertEqual(check(again, "000000")["result"], "uncertified")

    def test_listed_units(self):
        qr = attest(self.start(), CODE)
        key = qr[1:66].hex()
        units = [{"unit": 7, "key": key}]
        self.assertEqual(check(qr, CODE, json.dumps(units)),
                         {"result": "certified", "unit": 7, "pubkey": key,
                          "fields": [["unit", "7"]]})
        # The optional fields show in the order of the line, and the key never shows.
        units = [{"unit": 7, "hw": "proto-1", "since": "2026-12-15",
                  "status": "lost", "notes": "R12 changed to 10k", "key": key}]
        r = check(qr, CODE, json.dumps(units))
        self.assertEqual(r["fields"], [["unit", "7"], ["hw", "proto-1"],
                                       ["since", "2026-12-15"], ["status", "lost"],
                                       ["notes", "R12 changed to 10k"]])
        self.assertEqual(r["result"], "certified")
        units = [{"unit": 3, "key": key}]
        # Even with a listed key, the QR code must be for this code.
        self.assertEqual(check(qr, "904218", json.dumps(units))["result"], "mismatch")
        # The sim has a new key on every start, so it is never in the page's own list.
        self.assertEqual(check(qr, CODE, "site")["result"], "uncertified")

    def test_broken_qr_is_unreadable(self):
        good = attest(self.start(), CODE)
        self.assertEqual(check(good[:-1], CODE)["result"], "unreadable")
        self.assertEqual(check(b"\x02" + good[1:], CODE)["result"], "unreadable")
        # A point that is not on the curve.
        self.assertEqual(check(good[:2] + b"\xff" * 32 + good[34:], CODE), {"result": "unreadable"})
        self.assertEqual(check(b"", CODE)["result"], "unreadable")

    def test_new_codes_are_six_digits(self):
        codes = page("codes", "200")
        self.assertTrue(all(len(c) == 6 and c.isdigit() for c in codes))
        self.assertGreater(len(set(codes)), 190)

    # The CSP only allows scripts and styles from files, so inline ones wouldn't work at all.
    def test_page_has_no_inline_code(self):
        html = (ROOT / "verify/index.html").read_text()
        self.assertIn("default-src 'self'", html)
        self.assertEqual(html.count("<script"), html.count('<script src="') +
                         html.count('<script type="module" src="'))
        for inline in ("unsafe-inline", "<style", "style="):
            self.assertNotIn(inline, html)

    # The complete way: type the code on the panel, show the QR code on the screen,
    # read it with jsQR like on the phone.
    @unittest.skipUnless(JSQR.exists(), "needs external/jsqr (west update)")
    def test_jsqr_reads_the_panel(self):
        sim = self.start()
        sim.keys(MIDDLE, *[MIDDLE] * 7, RIGHT)  # status -> menu -> Verify device
        for d in CODE:
            sim.keys(*[MIDDLE] * (int(d) + 1), RIGHT)
        sim.keys(RIGHT)  # done
        sim.ok("wait 100")
        width, height, data = rgba(self.shot_bytes(sim, "verify-qr.png"))
        with tempfile.NamedTemporaryFile() as f:
            f.write(data)
            f.flush()
            r = page("scan", str(JSQR), f.name, str(width), str(height), CODE)
        self.assertEqual(r["result"], "uncertified")
        self.assertEqual(r["pubkey"], attest(sim, "000000")[1:66].hex())

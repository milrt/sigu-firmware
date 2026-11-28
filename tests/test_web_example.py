# Copyright (C) 2026 milrt <milrt@proton.me>
# SPDX-License-Identifier: GPL-3.0-or-later

"""The example on the web page: its wallet and sim/web/example.psbt, which the device signs."""

import re
from pathlib import Path

from case import WalletTest
from sim import MIDDLE, RIGHT
import txlab  # after sim, which puts sim/ on sys.path

WEB = Path(__file__).resolve().parent.parent / "sim/web"


class WebExampleTest(WalletTest):
    def test_file_is_txlab_example(self):
        self.assertEqual((WEB / "example.psbt").read_text(), txlab.example_psbt() + "\n")

    def test_page_shows_txlab_wallet(self):
        page = (WEB / "index.html").read_text()
        pin = re.search(r"const EXAMPLE_PIN = '([^']*)';", page).group(1)
        words = re.search(r"const EXAMPLE_WORDS = '([^']*)';", page).group(1)
        self.assertEqual(pin, txlab.EXAMPLE_WALLET_PIN)
        self.assertEqual(words, txlab.EXAMPLE_WALLET_WORDS)

    def test_device_signs_example(self):
        b64 = (WEB / "example.psbt").read_text().strip()
        (self.card / "example.psbt").write_text(b64 + "\n")
        sim = self.start()
        sim.ok(f"wallet setup {txlab.EXAMPLE_WALLET_PIN} {txlab.EXAMPLE_WALLET_WORDS}")
        sim.ok(f"wallet open {txlab.EXAMPLE_WALLET_PIN}")
        sim.ok("wait 1200")  # the status screen checks the wallet once a second
        sim.keys(RIGHT, RIGHT, RIGHT)  # status -> menu -> Sign from card -> example.psbt
        sim.ok("wait 1000")  # NS polls for the job every 200 ms
        self.assertTrue(sim.text().startswith("Review"))
        sim.keys(MIDDLE)  # the total page, the only page where "sign" approves
        sim.ok("wait 1200")  # ARM_TICKS
        sim.keys(RIGHT)
        sim.ok("wait 1500")

        self.assertTrue(sim.text().startswith("SD card | signed |"))
        signed = (self.card / "example-signed.psbt").read_text()
        self.assertEqual(signed, txlab.sign_raw(txlab.example_wallet(), b64))

# Copyright (C) 2026 milrt <milrt@proton.me>
# SPDX-License-Identifier: GPL-3.0-or-later

"""After an install: health.c confirms the new app, and if an install failed,
the status screen shows it once, from the install record.
"""

import unittest
from pathlib import Path

from case import PIN
from images import (APP_FILE, NOT_VALID, NS_ADDR, NSIB, SWAP_BACK, SWAP_PERM, SWAP_TEST,
                    InstallCase, mcuboot_image)
from sim import MIDDLE, RIGHT, WEB, Sim
import txlab  # after sim, which puts sim/ on sys.path

FAILED_LINE = "firmware install failed"
# The SP clears the hash in the record on the first boot after an install.
CLEARED = "[SIM] install record: state 0"


class ConfirmTest(InstallCase):
    def report_again(self, sim: Sim):
        """NS reads the firmware state when it reports,
        which is at the start and when the card changes.
        """
        sim.ok("card out")
        sim.ok("wait 1200")
        sim.ok("card in")
        sim.ok("wait 1200")

    def boot(self, ps: Path) -> tuple[str, str]:
        """Restarts the same device, MCUboot first, and stays on the status screen.
        Returns the text on the panel and the log.
        """
        if self.sim:
            self.sim.close()
        self.sim = Sim(self.card, ps, ("--reboot",))
        self.sim.ok("wait 2000")  # NS reports, then the 1 s status repaint
        return self.sim.text(), self.sim.read_log()

    @unittest.skipIf(WEB, "the web build has one fixed PS folder")
    def test_rejected_install_is_shown_once(self):
        # MCUboot refuses the image, like for a bad signature, and the old app boots.
        ps = self.ps_dir()
        (self.card / APP_FILE).write_bytes(mcuboot_image(NS_ADDR, (0, 2, 0), bad_hash=True))
        self.install(self.reboot(ps, first=True))
        text, log = self.boot(ps)
        self.assertIn(NOT_VALID, log)
        self.assertIn(FAILED_LINE, text)
        self.assertIn(CLEARED, log)
        text, log = self.boot(ps)
        self.assertNotIn(FAILED_LINE, text)
        self.assertNotIn("[SIM] install record", log)

    @unittest.skipIf(WEB, "the web build has one fixed PS folder")
    def test_swap_back_is_shown_once(self):
        ps = self.ps_dir()
        (self.card / APP_FILE).write_bytes(mcuboot_image(NS_ADDR, (0, 2, 0)))
        self.install(self.reboot(ps, first=True))
        text, log = self.boot(ps)  # the test app, never confirmed
        self.assertIn(SWAP_TEST, log)
        self.assertNotIn(FAILED_LINE, text)
        text, log = self.boot(ps)
        self.assertIn(SWAP_BACK, log)
        self.assertIn(FAILED_LINE, text)
        self.assertNotIn(FAILED_LINE, self.boot(ps)[0])

    @unittest.skipIf(WEB, "the web build has one fixed PS folder")
    def test_unused_authorization_is_shown(self):
        # The user said OK, but NS never requested the swap.
        ps = self.ps_dir()
        (self.card / APP_FILE).write_bytes(mcuboot_image(NS_ADDR, (0, 2, 0)))
        self.install(self.reboot(ps, first=True))
        self.sim.ok("forge clear")
        text, log = self.boot(ps)
        self.assertIn("record 1 -> 0", log)
        self.assertIn(FAILED_LINE, text)

    @unittest.skipIf(WEB, "the web build has one fixed PS folder")
    def test_kept_app_shows_nothing(self):
        ps = self.ps_dir()
        (self.card / APP_FILE).write_bytes(mcuboot_image(NS_ADDR, (0, 2, 0)))
        self.install(self.reboot(ps, first=True))
        text, _ = self.boot(ps)
        self.assertNotIn(FAILED_LINE, text)
        self.sim.ok("boot confirm")
        text, log = self.boot(ps)
        self.assertIn("record 3 -> 0", log)
        self.assertNotIn(FAILED_LINE, text)
        self.assertIn(CLEARED, log)

    @unittest.skipIf(WEB, "the web build has one fixed PS folder")
    def test_bootloader_install_shows_nothing(self):
        # MCUboot copies the bootloader to s1 byte for byte, so we find its hash there.
        ps = self.ps_dir()
        self.write_boot(2)
        (self.card / APP_FILE).write_bytes(mcuboot_image(NS_ADDR, (0, 2, 0)))
        self.install(self.reboot(ps, first=True), MIDDLE)  # App is first, Boot second
        text, log = self.boot(ps)
        self.assertIn(SWAP_PERM, log)
        self.assertIn(NSIB, log)
        self.assertNotIn(FAILED_LINE, text)
        self.assertIn(CLEARED, log)

    def test_no_failed_install_by_default(self):
        sim = self.start()
        self.report_again(sim)
        self.assertNotIn(FAILED_LINE, sim.text())

    def test_new_app_is_confirmed(self):
        sim = self.start()
        sim.ok("boot unconfirmed")  # like after MCUboot has swapped in a new app
        sim.ok("wait 11500")  # 10 rounds of the health thread, one per second
        log = sim.read_log()
        self.assertIn("[SIM] watchdog fed", log)
        self.assertIn("install confirmed", log)
        self.assertIn("[SIM] confirmed", log)

    def test_install_confirming_is_shown(self):
        # A new app runs as a test until health.c confirms it. NS reports both changes.
        sim = self.start()
        sim.ok("boot unconfirmed")
        sim.ok("wait 2000")  # NS checks the firmware state once a second
        self.assertIn("install confirming", sim.read_log())
        sim.ok("wait 11000")
        log = sim.read_log()
        self.assertIn("install confirmed", log)
        self.assertLess(log.index("install confirming"), log.index("[SIM] confirmed"))

    def test_install_waits_for_the_confirm(self):
        # slot1 still holds the app that MCUboot would swap back to, so NS must not write to it yet.
        (self.card / APP_FILE).write_bytes(mcuboot_image(NS_ADDR, (0, 2, 0)))
        sim = self.start()
        sim.ok("boot unconfirmed")
        sim.ok(f"wallet setup {PIN} {txlab.MNEMONIC}")
        sim.ok(f"wallet open {PIN} {txlab.PASSPHRASE}")
        sim.ok("wait 1200")
        sim.keys(RIGHT, *[MIDDLE] * 6, RIGHT)  # status -> menu -> Firmware
        log, slot1 = self.install(sim)
        self.assertIn("the running app is not confirmed yet", log)
        self.assertNotIn("install confirmed", log)
        self.assert_not_installed(log, slot1)

# Copyright (C) 2026 milrt <milrt@proton.me>
# SPDX-License-Identifier: GPL-3.0-or-later

"""The base class of the wallet tests, with the steps that most of them share."""

import struct
import tempfile
import unittest
import zlib
from pathlib import Path

from sim import LEFT, MIDDLE, RIGHT, WEB, Sim
import txlab  # after sim, which puts sim/ on sys.path

PIN = "12345678"
# The panel shows the pattern after this many PIN digits (BITCOIN_PATTERN_PREFIX_LEN).
PREFIX_LEN = 4
# The test vector wallet of BIP84.
ABANDON = " ".join(["abandon"] * 11 + ["about"])

CONFIG_UID = 0x10020010


def png_rgb(data: bytes) -> tuple[int, int, bytes]:
    """Width, height and the filtered RGB rows of a sim shot. The sim only writes filter 0."""
    width, height = struct.unpack(">II", data[16:24])
    idat = b""
    pos = 8
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos : pos + 8])
        if kind == b"IDAT":
            idat += data[pos + 8 : pos + 8 + n]
        pos += 12 + n
    return width, height, zlib.decompress(idat)


def config_record(theme=0, version=1) -> bytes:
    """The ITS config record: version, theme."""
    return struct.pack("<BB", version, theme)


def config_path(ps: Path) -> Path:
    """The sim stores each ITS UID as a file in the PS folder (sim/src/ps.c)."""
    return ps / f"{CONFIG_UID:016x}.its"


def read_config(ps: Path) -> bytes:
    return config_path(ps).read_bytes()[4:]  # after the u32 create flags


def write_config(ps: Path, record: bytes) -> None:
    ps.mkdir(parents=True, exist_ok=True)
    config_path(ps).write_bytes(struct.pack("<I", 0) + record)


# The tiles (screens/home.c). Home has Sign, Receive, Wallet and Device.
# NEXT moves the focus, OK opens.
WALLET_TILES = ["Export", "Temp wallet", "Close"]
DEVICE_TILES = ["Theme", "Firmware", "Verify", "Camera", "Wipe wallet"]
# The status screen (screens/status.c) without a wallet.
# If the wallet is locked, there is only unlock.
STATUS_TILES = {
    "empty": ["New wallet", "Restore", "Temp wallet", "Device"],
}


def wallet_keys(tile: str) -> list[str]:
    """From home with a wallet open to one of the Wallet tiles."""
    return [MIDDLE, MIDDLE, RIGHT] + [MIDDLE] * WALLET_TILES.index(tile) + [RIGHT]


def status_keys(tile: str, state: str) -> list[str]:
    """From the first tile of the "empty" status screen to `tile`."""
    return [MIDDLE] * STATUS_TILES[state].index(tile) + [RIGHT]


def device_keys(tile: str, start: str = "home") -> list[str]:
    """To one of the Device tiles: from home with a wallet open, from the "empty" status screen,
    or from a status "word" such as unreadable, where OK opens the tiles.
    """
    if start == "home":
        to_set = [MIDDLE] * 3 + [RIGHT]
    elif start == "word":
        to_set = [RIGHT]
    else:
        to_set = status_keys("Device", start)
    return to_set + [MIDDLE] * DEVICE_TILES.index(tile) + [RIGHT]


def pin_line(text: str) -> str:
    """The places of the PIN entry, as "* * - 7 _". The panel draws one char per place."""
    fields = text.split(" | ")[1:]
    places = []
    for f in fields:
        if len(f) != 1:
            break
        places.append(f)
    return " ".join(places)


class WalletTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.card = Path(self.tmp.name)
        self.sim = None

    def tearDown(self):
        if self.sim:
            self.sim.close()
        self.tmp.cleanup()

    def ps_dir(self) -> Path:
        """An empty PS folder, removed after the test."""
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        return Path(tmp.name)

    def open_abandon(self, sim: Sim) -> Sim:
        """Stores and opens the BIP84 test wallet, and waits until the status screen has read it."""
        sim.ok(f"wallet setup {PIN} {ABANDON}")
        sim.ok(f"wallet open {PIN}")
        sim.ok("wait 1200")
        return sim

    def type_digits(self, sim: Sim, digits: str) -> None:
        """Types digits in the PIN entry on the panel. The slot starts at a random digit.
        NEXT counts up, DEL counts down and OK adds the digit.
        At a pause the slot is blank, and NEXT ("digit") starts it.
        """
        for d in digits:
            if sim.text().split(" | ")[-2:].count("digit"):
                sim.keys(MIDDLE)
            places = pin_line(sim.text()).replace("-", "").split()
            slot = places.index("_") - 1 if "_" in places else len(places) - 1
            cur = int(places[slot])
            up = (int(d) - cur) % 10
            sim.keys(*([MIDDLE] * up if up <= 5 else [LEFT] * (10 - up)), RIGHT)

    def enter_pin(self, sim: Sim, pin: str) -> None:
        """Types `pin` on the panel and confirms.
        The pattern shows on the way, without a key press.
        """
        self.type_digits(sim, pin)
        sim.keys(RIGHT)  # done

    def to_sign_line(self, sim: Sim) -> str:
        """Moves the focus of the review down to its end line, the only place where OK signs.
        Returns the text of every view on the way."""
        seen = ""
        for _ in range(16):
            seen += sim.text() + " | "
            if "ready" in sim.text():  # "all read, ready" or "high fee, ready"
                return seen
            sim.keys(MIDDLE)
        self.fail(f"no end line on the review: {sim.text()}")

    def start(self) -> Sim:
        if self.sim:
            self.sim.close()
        self.sim = Sim(self.card)
        self.sim.ok("wait 200")
        return self.sim

    def open_test_wallet(self) -> Sim:
        sim = self.start()
        sim.ok(f"wallet setup {PIN} {txlab.MNEMONIC}")
        sim.ok(f"wallet open {PIN} {txlab.PASSPHRASE}")
        # The status screen checks the wallet once a second.
        sim.ok("wait 1200")
        return sim

    def shot_bytes(self, sim: Sim, name: str) -> bytes:
        shot = self.card / name
        sim.ok(f"shot {'/sigu/card/' + name if WEB else shot}")
        return shot.read_bytes()

    def pixel(self, sim: Sim, x: int, y: int) -> tuple[int, int, int]:
        width, _, raw = png_rgb(self.shot_bytes(sim, "shot.png"))
        off = y * (1 + width * 3) + 1 + x * 3
        return tuple(raw[off : off + 3])

    def bg_pixel(self, sim: Sim) -> tuple[int, int, int]:
        """The background of the status screen, left of the center."""
        return self.pixel(sim, 2, 120)

    DARK_BG = (0x10, 0x10, 0x10)  # the background of the default theme
    LOCK_TICKS = 15000  # 5 min of 20 ms ticks, display.c

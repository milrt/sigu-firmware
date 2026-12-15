# Copyright (C) 2026 milrt <milrt@proton.me>
# SPDX-License-Identifier: GPL-3.0-or-later

"""The anti-phishing pattern: after the first PIN digits,
the panel shows a picture and two words.
They come from a secret in the wallet record and those digits. A view counts as a PIN try.
"""

import re
import unittest
from pathlib import Path

from case import (
    ABANDON,
    PIN,
    PREFIX_LEN,
    WalletTest,
    config_record,
    pin_line,
    png_rgb,
    write_config,
)
from sim import LEFT, MIDDLE, RIGHT, WEB, Sim

ROOT = Path(__file__).resolve().parents[1]
PATTERN_C = ROOT / "app/secure/display/src/components/pattern.c"
BIP39 = ROOT.parent / "external/bitcoin/bips/bip-0039/english.txt"

TRIES = 10  # BITCOIN_PIN_TRIES
WALLET_RECORD = "0000000010010010.ps"  # key_storage_uids_production

# The small card on the PIN screen, centered at PATTERN_Y (pin_entry.c), SMALL_CARD in pattern.c.
CARD = 58
CARD_X, CARD_Y = (240 - CARD) // 2, 108


def animals() -> list[str]:
    table = re.search(r"animals\[ANIMALS\] = \{(.*?)\};", PATTERN_C.read_text(), re.S)
    return re.findall(r'"([a-z]+)"', table.group(1))


def color_names() -> list[str]:
    return re.findall(r'\{0x[0-9A-F]{6}, "([a-z]+)"\}', PATTERN_C.read_text())


def words_on(text: str) -> str | None:
    """The "<color> <animal>" line on the panel, or None."""
    for field in text.split(" | "):
        parts = field.split(" ")
        if len(parts) == 2 and parts[0] in color_names() and parts[1] in animals():
            return field
    return None


def attempts(sim: Sim) -> int:
    return int(re.search(r"attempts=(\d+)", sim.ok("ns status")).group(1))


@unittest.skipIf(WEB, "the web build has one fixed PS folder")
class PatternTest(WalletTest):
    def locked(self, ps: Path | None = None) -> tuple[Sim, Path]:
        """A stored wallet that is locked, on the status screen."""
        ps = ps or self.ps_dir()
        if self.sim:
            self.sim.close()
        sim = self.sim = Sim(self.card, ps)
        sim.ok("wait 200")
        if not (ps / WALLET_RECORD).exists():
            sim.ok(f"wallet setup {PIN} {ABANDON}")
        sim.ok("wait 1200")
        return sim, ps

    def view(self, sim: Sim, prefix: str = PIN[:PREFIX_LEN]) -> str:
        """From the locked status screen: unlock, the first digits, and the text of the pattern."""
        sim.keys(RIGHT)  # unlock
        self.type_digits(sim, prefix)
        sim.ok("wait 100")
        return sim.text()

    def wrong(self, sim: Sim) -> None:
        """It is not my pattern: retry, then cancel. Back on the status screen."""
        sim.keys(LEFT, LEFT)
        sim.ok("wait 100")

    def card_pixels(self, sim: Sim) -> bytes:
        """The pixels of the card, row by row."""
        width, _, raw = png_rgb(self.shot_bytes(sim, "card.png"))
        rows = []
        for y in range(CARD_Y, CARD_Y + CARD):
            off = y * (1 + width * 3) + 1 + CARD_X * 3
            rows.append(raw[off : off + CARD * 3])
        return b"".join(rows)

    def test_unlock_shows_the_pattern_and_opens(self):
        sim, _ = self.locked()
        text = self.view(sim)
        self.assertEqual(pin_line(text), "* * * * - _ _ _ _")
        self.assertTrue(words_on(text))
        self.assertEqual(attempts(sim), TRIES - 1)  # the view took a try
        self.type_digits(sim, PIN[PREFIX_LEN:])  # no key in between
        sim.ok("wait 100")
        self.assertTrue(sim.text().endswith("| done"))
        sim.keys(RIGHT, RIGHT)  # done, no passphrase
        sim.ok("wait 1200")
        self.assertIn("state=3", sim.ok("ns status"))
        sim.ok(f"ticks {self.LOCK_TICKS + 2}")  # locks again. The attempts only show when locked
        self.assertEqual(attempts(sim), TRIES)  # the right PIN gives the try back

    def test_view_and_wrong_pin_cost_one_try(self):
        sim, _ = self.locked()
        self.view(sim)
        self.type_digits(sim, "99")  # a wrong PIN that starts with the right digits
        sim.keys(RIGHT)  # done
        sim.ok("wait 1200")
        self.assertEqual(attempts(sim), TRIES - 1)
        self.assertIn("state=1", sim.ok("ns status"))

    def test_cancelled_views_count_and_wipe(self):
        sim, _ = self.locked()
        self.view(sim)
        self.wrong(sim)
        self.assertEqual(attempts(sim), TRIES - 1)
        for _ in range(TRIES - 1):
            self.view(sim, "0000")
            self.wrong(sim)
        self.assertEqual(attempts(sim), 0)
        text = self.view(sim)
        self.assertIn("wallet wiped", text)
        self.assertIsNone(words_on(text))
        self.assertIn("state=0", sim.ok("ns status"))

    def test_same_prefix_same_pattern(self):
        sim, ps = self.locked()
        first = words_on(self.view(sim))
        first_card = self.card_pixels(sim)
        self.wrong(sim)
        self.assertEqual(words_on(self.view(sim)), first)  # now with "9 tries left" above
        self.assertEqual(self.card_pixels(sim), first_card)
        self.wrong(sim)
        self.assertNotEqual(words_on(self.view(sim, "5678")), first)
        self.wrong(sim)

        sim, _ = self.locked(ps)  # a restart keeps the secret
        self.assertEqual(words_on(self.view(sim)), first)
        self.assertEqual(self.card_pixels(sim), first_card)

    def test_theme_does_not_change_the_card(self):
        sim, ps = self.locked()
        self.view(sim)
        dark = self.card_pixels(sim)
        self.wrong(sim)
        write_config(ps, config_record(theme=1))
        sim, _ = self.locked(ps)
        self.view(sim)
        self.assertEqual(self.card_pixels(sim), dark)

    def test_retry_starts_again_with_the_tries_left(self):
        sim, _ = self.locked()
        first = words_on(self.view(sim))
        self.assertTrue(sim.text().endswith("| retry | digit"))  # the back key stops at the pattern
        sim.keys(LEFT)  # retry
        sim.ok("wait 100")
        text = sim.text()
        self.assertIn("9 tries left", text)
        self.assertIsNone(words_on(text))
        self.assertTrue(text.endswith("| cancel | digit"))
        self.assertEqual(words_on(self.view(sim)), first)  # the same digits give the same pattern
        self.assertEqual(attempts(sim), TRIES - 2)  # a second look

    def test_no_delete_after_the_pattern(self):
        sim, _ = self.locked()
        first = words_on(self.view(sim))
        self.type_digits(sim, PIN[PREFIX_LEN])
        text = sim.text()
        self.assertTrue(text.endswith("| down | up | add"))  # the 6th place has its digit
        self.assertEqual(words_on(text), first)
        self.assertEqual(attempts(sim), TRIES - 1)

    def test_retry_after_the_last_try(self):
        sim, _ = self.locked()
        for _ in range(TRIES):
            self.view(sim, "0000")
            sim.keys(LEFT)  # retry
            sim.ok("wait 100")
        text = self.view(sim)
        self.assertIn("wallet wiped", text)
        sim.keys(LEFT)  # retry
        sim.ok("wait 100")
        self.assertIn("wallet wiped", sim.text())
        self.assertTrue(sim.text().endswith("| back | ok"))
        self.assertIn("state=0", sim.ok("ns status"))

    def test_pin_is_eight_digits(self):
        sim, _ = self.locked()
        self.view(sim)
        self.type_digits(sim, PIN[PREFIX_LEN:-1])
        self.assertTrue(sim.text().endswith("| down | up | add"))  # no done before the 8th
        self.type_digits(sim, PIN[-1])
        text = sim.text()
        self.assertEqual(pin_line(text), "* * * * - * * * *")
        self.assertTrue(text.endswith("| retry | done"))  # no digit key for a 9th
        self.assertIn("state=1", sim.ok("ns status"))

    def test_retry_after_eight_digits(self):
        sim, _ = self.locked()
        self.view(sim)
        self.type_digits(sim, PIN[PREFIX_LEN:])
        sim.keys(LEFT)  # retry
        sim.ok("wait 100")
        text = sim.text()
        self.assertEqual(pin_line(text), "_ _ _ _ - _ _ _ _")
        self.assertIn("9 tries left", text)
        self.assertIn("state=1", sim.ok("ns status"))

    def test_no_its_record(self):
        sim, ps = self.locked()
        self.view(sim)
        self.assertEqual(sorted(p.name for p in ps.glob("*.its") if "10020020" in p.name), [])

    def test_new_wallet_gets_a_new_pattern(self):
        sim, ps = self.locked()
        first = self.view(sim)
        self.wrong(sim)
        sim.close()
        self.sim = None
        (ps / WALLET_RECORD).unlink()
        sim, _ = self.locked(ps)  # set up the wallet again with the same PIN
        self.assertNotEqual(words_on(self.view(sim)), words_on(first))

    def test_wipe_wallet_shows_the_pattern(self):
        sim = self.open_abandon(self.start())
        sim.keys(RIGHT, *[MIDDLE] * 8, RIGHT)  # status -> menu -> Factory reset
        sim.keys(MIDDLE, RIGHT, RIGHT)  # Wipe wallet -> wipe
        self.type_digits(sim, PIN[:PREFIX_LEN])
        sim.ok("wait 100")
        self.assertTrue(words_on(sim.text()))
        self.type_digits(sim, PIN[PREFIX_LEN:])
        sim.keys(RIGHT)  # done
        sim.ok("wait 200")
        self.assertIn("state=0", sim.ok("ns status"))


class WordListTest(unittest.TestCase):
    def test_64_animals_8_colors_and_no_bip39_word(self):
        self.assertEqual(len(set(animals())), 64)
        self.assertEqual(len(animals()), 64)
        self.assertEqual(len(set(color_names())), 8)
        all_words = set(animals()) | set(color_names())
        if BIP39.exists():
            self.assertFalse(all_words & set(BIP39.read_text().split()))


if __name__ == "__main__":
    unittest.main()

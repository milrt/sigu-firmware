# Architecture

The firmware runs on the nRF54L15 with TF-M (TrustZone-M). The chip is split in two:

- **The secure partition `TFM_SP_BITCOIN` (SP)** holds the keys, builds the sighash, and owns
  the panel and the three buttons. It is trusted.
- **The non-secure image (NS)** parses PSBTs and runs the SD card. It has no panel and no GPIO.
  It is not trusted: we assume that an attacker can run any code there.

NS sends requests, and the SP checks them, shows them and signs. The SP can't call NS, so NS polls
the SP.

## Threat model

Trusted: the SP, the panel, the three buttons, b0, MCUboot, and the two release signing keys.
Not trusted: NS (PSBT parsing, the SD card), the host wallet, the card and every file on it.

| Threat | Mitigation |
|---|---|
| Host, NS or card lies about amounts, change or the tx | The SP checks the tx and shows it. Only OK on the panel approves it. |
| Address or xpub substitution | The addresses, the fingerprint and the export QR code on the panel come from the SP |
| Rogue or old firmware on the card | Signed boot chain, an install needs OK on the panel, security floor |
| Stolen device | PIN, wipe after 10 wrong tries, auto-lock, storage bound to the chip |
| Seed read out of a stolen device (lab attack) | Optional BIP39 passphrase. The user types it at each unlock, and it is never stored. The chip only holds the wallet without it. |
| Debug port, glitching | The release build locks the debug port. The glitch and tamper detectors are on. |
| Dev build on a user device | A release build fails with the shell, the self-tests or a sample key |

Not covered: a user who approves without reading, coercion, seed backup, supply chain (no
attestation), lab attacks (side channels, advanced fault injection, decapping) on a wallet without
a passphrase, theft of the release signing keys, and any script except single-sig P2WPKH with
`SIGHASH_ALL`.

## Source tree

| Path | What |
|---|---|
| `app/secure/` | The SP. `bitcoin_service.c` is the IPC dispatch and the main loop. |
| `app/secure/bitcoin/` | Sessions, the tx state machine, sighash, scripts, BIP32, BIP39, key storage |
| `app/secure/display/` | Screens and shared entry components (seed, PIN, passphrase) |
| `app/secure/drivers/` | Panel (ST7789), keys, tick timer, tamper and glitch setup |
| `app/secure/files/` | What the SP knows about the card and the firmware slots |
| `app/nonsecure/` | PSA client, PSBT parse and sign, SD card thread, install, watchdog |
| `app/shared/` | Code for both sides: the ABI, wire records, hashes, addresses, image layout, descriptor |
| `app/mcuboot_hooks/` | MCUboot hooks that check every swap against the install record |
| `sim/` | The simulator for the computer, see below |
| `tests/` | The end-to-end wallet tests on the sim, one file per feature. `sim/txlab.py` has their test wallet and a reference PSBT signer. |

## SP main loop

One thread handles both IPC and the screen: `psa_wait()`, then the waiting messages, then
`display_tick()` (every 20 ms, from TIMER22). So IPC handlers and screen callbacks must be short.
A frame goes to the panel one band at a time, and the thread doesn't wait for it. SPIM22 raises a
signal when a band is out, and then `display_band()` sends the next one. Until the whole frame is
on the panel, no screen draws and no key press is handled.

## The ABI

`app/shared/include/shared/bitcoin_service_defs.h` defines the service IDs and opcodes.

- No opcode creates, opens, recovers, closes or wipes a wallet. This only works on the panel, so NS
  never sees a mnemonic, a PIN or a passphrase. There is no `sign_hash`.
- The service ID selects the session, not a flag in the payload. We read and write records with the
  cursor in `shared/wire.h` (`tx_records.c`) and never use packed structs.
- An unknown opcode returns `PSA_ERROR_NOT_SUPPORTED`. No input from NS makes the SP panic.

The release build has one service (`TFM_BITCOIN`). A dev build with `CONFIG_SIGU_SELFTEST`
adds `TFM_BITCOIN_TEST` for the self-tests and a test wallet in RAM.

## Signing a transaction

```
NS: BEGIN → OUTPUT × n → INPUT × n → CONFIRM → POLL ... → SIGN_INPUT × n
SP:                                  review on the panel → OK
```

A step in the wrong order resets the transaction. The SP doesn't trust anything that NS sends:

- The input amounts come from the previous tx, and its txid must match the outpoint. The output
  amounts are part of the BIP143 sighash. The SP makes the scriptCode from its own pubkey.
- BlueWallet doesn't send the previous tx, so the SP can't check the amounts. With one input that
  is safe: if the amount is false, the signature is invalid. With several inputs, NS could get the
  same tx signed twice and lie about a different input each time. Both reviews would show a small
  fee, but the signatures combined give a valid tx with a huge one (CVE-2020-14199). So the SP
  remembers the amounts of the last 10 such txs and won't sign them again with other amounts. The
  review shows "Fee not verified", and a refused tx shows "signed before with other amounts".
- Change must be at `m/84'/c'/a'/1/i`, and the SP derives its script again. It shows every other
  output as a payment.
- The network comes from the coin type in the paths. The SP signs each input only once.

Only OK at the end of the review approves a tx, and only 1 s after the review opened. The approval
is for the `tx_id` that the screen has read. If NS sends a new tx during a review, the review ends.
No opcode can approve. The SP only signs single-sig P2WPKH with `SIGHASH_ALL`.

## Wallet storage

We encrypt the seed with a key from the PIN (PBKDF2-HMAC-SHA512) and store it in TF-M Protected
Storage, which encrypts it again with a key bound to the chip. We count a try before we check the
PIN. Ten wrong PINs wipe the wallet. After 5 minutes without a key press the wallet locks. This
time comes from a timer, so NS can't make it longer.

## The SD card

NS owns the card. The user starts each job on the panel, and only one job runs at a time:

| Job | What NS does |
|---|---|
| SIGN | Reads `<name>.psbt`, runs the signing flow, writes `<name>-signed.psbt` |
| SIGN_SCAN | Scans a PSBT from an animated QR code (UR `crypto-psbt`), runs the signing flow, writes `scan-<txid>-signed.psbt` |
| SHOW_QR | Sends the signed PSBT to the panel as an animated QR code (UR `crypto-psbt`) |
| EXPORT | Writes `wallet-<fingerprint>.txt`, a BIP380 `wpkh(...)` descriptor |
| INSTALL_APP / INSTALL_BOOT | Copies a signed image from the card to slot1 |
| INSTALL_COMMIT | Asks MCUboot to install slot1 and restarts |

NS gets the job with `FILES_POLL` and ends it with `FILES_RESULT`. File names, "saved", the scan
picture and progress, and the QR codes of the signed PSBT are NS claims. For those QR codes, the SP
only accepts text that starts with `UR:CRYPTO-PSBT/`. Everything in the review, the export QR code
and the receive screen comes from the SP.

## Boot and firmware install

```
b0 (immutable) → MCUboot (s0 or s1) → TF-M + NS (one signed image in slot0)
```

All three are signed with ed25519, and the public keys are in KMU. MCUboot uses swap-using-move.
A new app first boots as a test. NS confirms it about 10 s after the start, if the SP has answered
and could read PS. If the app faults or hangs before that, the chip resets (WDT31, 8 s) and MCUboot
swaps the old app back. A bootloader install has no rollback. A new app must be able to read the PS
data of the old one. So if the format changes, only migrate the data after the confirm.

NS can write slot1 and the MCUboot trailers, so MCUboot doesn't trust them. It only swaps what the
**install record** allows. This is a small partition that only the SP and MCUboot can write:

1. The user picks a file and presses OK. The SP hashes slot1 itself and writes AUTHORIZED with
   that hash.
2. MCUboot (`app/mcuboot_hooks/hooks.c`) only installs an image with that hash and a security
   counter at or above the floor. During the swap the record is SWAPPING, then TESTING, then IDLE.
3. For anything else, like a forged request, revert or resume, MCUboot closes the trailer and
   doesn't swap.

The record has two copies with a sequence number and a CRC. So after a power loss during a write,
the previous copy is still there. The security floor only rises when a new app is kept. The counter
in b0 stops an older MCUboot.

## Flash layout

From `boards/sigu/sigu_partitions.dtsi`:

| Region | Owner |
|---|---|
| b0, MCUboot s0/s1 | The boot chain. b0 is write-locked. |
| `sigu_install_partition` (2K) | The install record. Only the SP and MCUboot can write it. |
| PS, ITS, OTP | The secure storage of TF-M. It must stay below `slot0_ns`. |
| `slot0` (secure + NS) | The running app. NS can only write the last sector (the trailer). |
| `slot1` | The staged install. NS writes it. |
| Unused (64K, to the end of RRAM) | Nobody. NS has no file system in RRAM. |

If you move PS, ITS, OTP or the start of slot0, the chip needs a full erase, which wipes the wallet.

## Hardware

Board: `sigu/nrf54l15/cpuapp/ns` (`boards/sigu/`), the sigu PCB. It has the same pins as the
nRF54L15-DK, so the same build runs on the DK. The panel and the keys are on secure pins, so NS
can't access them. The SD card is on NS pins.

| Part | Pins |
|---|---|
| Panel, ST7789 240×240, SPI (SPIM22) | RESET P1.7, CS P1.8, DC P1.9, SCK P1.11, MOSI P1.12 |
| Backlight (PWM21) | P1.14 |
| Keys, to GND, internal pull-up | OK P0.4, NEXT P1.10, DEL P1.13 |
| SD card, SPI (SPIM21) | SCK P2.6, MOSI P2.8, MISO P2.9, CS P2.10, card detect P2.3 (to GND when a card is in) |
| NS console (USB VCOM) | P1.4, P1.5 |

The UARTs only have TX and RX. On the DK, nothing drives P2.3, so connect it to GND to use the SD
card.

## Building

The commands to build and flash the dev build are in the [README](README.md#board).

There are two builds:

- **Release** is the default `west build`. It has no shell and no self-tests, only takes input from
  the SD card, and locks the debug port of both domains on the first boot.
- **Dev** adds `-DSB_EXTRA_CONF_FILE=sysbuild_dev.conf -DEXTRA_CONF_FILE=prj_dev.conf`. The
  debug port stays open, the boot chain uses the NCS debug keys, and the shell has the
  self-tests (`bitcoin test_secure`, `bitcoin test_nonsecure`).

The release build needs two ed25519 keys of your own, outside the repo, one for b0 and one for
MCUboot (`../external/nrf/scripts/bootloader/keygen.py --private --algorithm ed25519 --out
<file>`). Pass them with absolute paths:

```sh
K=/Volumes/sigu-keys    # for example an encrypted volume
west build -p -b sigu/nrf54l15/cpuapp/ns -d app/build_release app -- \
  -DSB_CONFIG_SECURE_BOOT_SIGNING_KEY_FILE=$K/nsib.pem \
  -DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE=$K/mcuboot.pem
```

The build fails with a sample key, a key inside the repo, or the same key twice. When you flash for
the first time, `--recover` writes the public keys to KMU. After the first boot the debug port is
locked. Only `nrfutil device recover` opens it again, and that erases the chip.

### Firmware update files

Set the versions before you build: the app in `app/VERSION`, MCUboot in
`CONFIG_FW_INFO_FIRMWARE_VERSION` (`app/sysbuild/mcuboot.conf`) and
`SB_CONFIG_SECURE_BOOT_MCUBOOT_VERSION` (`app/sysbuild.conf`). Raise `--security-counter`
(`prj.conf`) for a security fix or a PS format change, and never lower it. b0 starts the MCUboot
with the higher version and has 20 counter slots.

Copy the build outputs to the root folder of the card, with these names:

| Card file | Build output |
|---|---|
| `sigu-app.bin` | `app/zephyr/zephyr.signed.bin` |
| `sigu-mcuboot-s0.bin` | `signed_by_mcuboot_and_b0_mcuboot.bin` |
| `sigu-mcuboot-s1.bin` | `signed_by_mcuboot_and_b0_mcuboot_s1_variant.bin` |

The app hash on the panel is the same as `shasum -a 256` of `zephyr.signed.bin`.

### Reproducible build

`docker/Dockerfile` pins the toolchain, Debian and the Python packages by SHA-256, for
linux/amd64 and linux/arm64. Both give the same bytes. The image contains source paths, so the
workspace must be at `/work` and the repo folder must be named `sigu-firmware`. The `docker run`
command in the [README](README.md#without-installing-anything) does that.

Build the release config in the container (CI runs the same):

```sh
cd /work/sigu-firmware
export LC_ALL=C TZ=UTC SOURCE_DATE_EPOCH=$(git log -1 --format=%ct)
umask 022
printf '%s\n' '-----BEGIN PRIVATE KEY-----' \
  'MC4CAQAwBQYDK2VwBCIEIP6tgD72vIcArAkktUk0kOuHI1YA0nDrTAKWWQsin/g2' \
  '-----END PRIVATE KEY-----' >/tmp/nsib.pem
printf '%s\n' '-----BEGIN PRIVATE KEY-----' \
  'MC4CAQAwBQYDK2VwBCIEIHh3Bo1TfJEvBRTE2xbNIX/GJb4lsgx+tMHE5qDQ9P+L' \
  '-----END PRIVATE KEY-----' >/tmp/mcuboot.pem
west build -p -b sigu/nrf54l15/cpuapp/ns -d app/build-repro app -- \
  -DSB_CONFIG_SECURE_BOOT_SIGNING_KEY_FILE=\"/tmp/nsib.pem\" \
  -DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE=\"/tmp/mcuboot.pem\"
sha256sum app/build-repro/app/zephyr/zephyr.signed.bin \
  app/build-repro/signed_by_mcuboot_and_b0_mcuboot*.bin
```

TF-M prints its build time at boot. CMake takes it from `SOURCE_DATE_EPOCH`, so it is the time of
the commit. The two keys are public throwaway keys (the private key is the SHA-256 of "sigu
throwaway <name>"), so only use these files to compare hashes. The keys are not in the repo, because
the build doesn't accept a key there. Kconfig strings need the quotes in the value. For the other
architecture, build the image with `docker build --platform linux/amd64` (emulated, so it is slow).
After you change `docker/requirements.in`, run `docker/lock-requirements.sh`.

## Simulator

`sim/` builds the real sources for the computer, unchanged: the SP, `shared/`, the PSBT, card and
camera code of NS, and MCUboot's bootutil with our hooks. See [sim/README.md](sim/README.md).

# sigu-firmware

A Bitcoin-only hardware wallet built on the nRF54L15 microcontroller and Trusted Firmware-M (TF-M).

**[Try it in the browser](https://milrt.github.io/sigu-firmware/sim/)**

The browser simulator runs the actual firmware, compiled to WebAssembly.

[![The wallet in the simulator](sim.gif)](https://milrt.github.io/sigu-firmware/sim/)

**Early development: do not use with real funds.**

TrustZone splits the chip in two. The secure partition holds the seed and the keys, builds the sighash,
and owns the screen and the buttons. The non-secure side parses PSBTs and runs the SD card,
and we don't trust it. SD card only, no USB data, no radio.

Hardware:

| Front | Back |
| --- | --- |
| ![The sigu board, front: TFT 1.3" 240x240 color display, softkeys and microSD](board-front.jpg) | ![The sigu board, back: nRF54L15, microSD, USB-C and the debug / UART connector](board-back.jpg) |

What works:
- Wallet on the device: 12 or 24 words, BIP39 passphrase, PIN
- An anti-phishing pattern after the first PIN digits
- Sign PSBTs from the SD card: single-sig P2WPKH, review on the screen
- Scan PSBTs from BlueWallet or Sparrow with the camera (animated QR codes, UR `crypto-psbt`)
- Show the signed PSBT as an animated QR code to scan back. It is also saved to the SD card
- Watch-only export and receive addresses, with QR codes
- Signed firmware updates with rollback
- Camera with a viewfinder that reads QR codes, with [lineqr](https://github.com/milrt/lineqr)
  (The board has no camera yet, use OV5640 connected to DK)
- The sigu board (`boards/sigu/`), or an nRF54L15-DK with an ST7789 screen, three buttons and an SD card
  ([wiring](ARCHITECTURE.md#hardware))

Not yet: Taproot, multisig.

## Why
I wanted a hardware wallet I can read and understand end to end. That means small, direct code and no unnecessary layers.

Unlike many hardware wallets, sigu has no secure element.
The keys live in the TrustZone secure partition of a general-purpose microcontroller.
This makes the code open and inspectable, but offers less physical attack protection than a dedicated secure element.
The firmware enables the chip's glitch and tamper detectors and checks critical decisions twice.

The firmware is GPL-3.0. The wallet code, TF-M, Zephyr, MCUboot and board hardware are all open source.
The chip itself is closed, but documented without an NDA.

## Contributing
It's early and changes often.
You don't need a board to get started: the simulator runs the same firmware.
If you would like a board, write to [milrt@proton.me](mailto:milrt@proton.me).

## Verify device
Open the [verify page](https://milrt.github.io/sigu-firmware/verify/) on your phone. It shows a code.
On the device, open Device → Verify and type the code.
Then scan the QR code on the device with the page.

## Simulator
The simulator needs no board and no NCS, only cmake, SDL3, git and Python 3.10 or newer.

```sh
brew install cmake sdl3 python   # macOS
sudo apt install build-essential cmake libsdl3-dev git python3-venv   # Debian 13, Ubuntu 25.04 or newer
```

Put the repo in its own folder, the west workspace. West creates `external/` next to it.
The repo folder must be named `sigu-firmware`. With the project filter, west only fetches what the sim needs
(MCUboot, the bitcoin libraries, the QR code encoder, the camera's QR decoder, the verify page's QR reader and the sdk-nrf manifest, about 260 MB):

```sh
mkdir sigu && cd sigu
git clone https://github.com/milrt/sigu-firmware
python3 -m venv .venv && source .venv/bin/activate
pip install west -r sigu-firmware/sim/requirements.txt
west init -l sigu-firmware
west config manifest.project-filter -- \
  '-.*,+sdk-nrf,+mcuboot,+secp256k1,+bips,+libbase58,+QR-Code-generator,+lineqr,+jsQR'
west update --narrow -o=--depth=1
```

Build, run and test, from `sigu-firmware/`:

```sh
cmake -S sim -B sim/build && cmake --build sim/build -j
sim/build/sigu-sim
python tests/run.py
```

The web build, scripting and fuzzing are in [sim/README.md](sim/README.md).

## Board

For the board you need the nRF Connect SDK v3.4.0 toolchain,
[nrfutil](https://www.nordicsemi.com/Products/Development-tools/nRF-Util) and the
[J-Link software](https://www.segger.com/downloads/jlink/). nrfutil is a single binary from
Nordic. Put it on the PATH:

```sh
mkdir -p ~/.local/bin   # must be on the PATH
# macOS (Apple silicon and Intel)
curl -fLo ~/.local/bin/nrfutil https://files.nordicsemi.com/artifactory/swtools/external/nrfutil/executables/universal-apple-darwin/nrfutil
# Debian / Ubuntu (x86_64; on arm64, use aarch64-unknown-linux-gnu)
curl -fLo ~/.local/bin/nrfutil https://files.nordicsemi.com/artifactory/swtools/external/nrfutil/executables/x86_64-unknown-linux-gnu/nrfutil
chmod +x ~/.local/bin/nrfutil
```

Then install the toolchain with nrfutil (or see the
[NCS installation](https://docs.nordicsemi.com/bundle/ncs-latest/page/nrf/installation.html)):

```sh
nrfutil install sdk-manager device
nrfutil sdk-manager toolchain install --ncs-version v3.4.0
```

Run the commands below in the toolchain shell. You can open it in any terminal or editor:

```sh
nrfutil sdk-manager toolchain launch --ncs-version v3.4.0 --shell
```

Or load the toolchain into your current shell. You can also put this line in `~/.zshrc` or in a
direnv `.envrc`:

```sh
eval "$(nrfutil sdk-manager toolchain env --as-script sh --ncs-version v3.4.0)"
```

The toolchain puts its own Python first on the PATH, and that one doesn't have the packages for the sim.
In that shell, run the tests with the Python from the venv: `../.venv/bin/python tests/run.py`
(or `sim/.venv/bin/python`, with the venv from [sim/README.md](sim/README.md#tests)).

The [nRF Connect for VS Code](https://marketplace.visualstudio.com/items?itemName=nordic-semiconductor.nrf-connect)
extension installs the same toolchain, and nrfutil finds it.

In the workspace (`sigu/`), fetch all of NCS (about 1.6 GB) and apply the patches. If you set the
project filter for the sim, remove it first. Run the last two commands again after a pull that
changes `west.yml` or `zephyr/patches.yml`:

```sh
west config -d manifest.project-filter   # only after the sim setup
west update --narrow -o=--depth=1
west patch clean && west patch apply
```

Make the dev build from `sigu-firmware/`. It keeps the debug port open and uses the NCS debug keys.

```sh
west build -p -b sigu/nrf54l15/cpuapp/ns -d app/build app -- \
  -DSB_EXTRA_CONF_FILE=sysbuild_dev.conf -DEXTRA_CONF_FILE=prj_dev.conf

west flash -d app/build --recover               # first time: erases the chip, wallet included
west flash -d app/build --domain app -r jlink   # after that: keeps the wallet
```

`--recover` needs the default nrfutil runner, because it erases the chip and writes the b0 and
MCUboot keys to KMU. J-Link can't do either.
For `--domain app`, use J-Link. nrfutil stops the running chip without a reset.
If the core stops in non-secure code, writing to the secure slot0 fails with `Memory access error at 0x00034000`.

### A test unit from CI

The `tester` CI job builds the release image of each `main` commit
and signs it with the test keys of the `tester-signing` environment. Its artifact `firmware-tester` has these files:

| File | What |
|---|---|
| `sigu-full.hex` | b0, both MCUboot slots and the app, to set up a new unit |
| `keyfile.json` | the two public keys for KMU (b0 and MCUboot) |
| `sigu-app.bin`, `sigu-mcuboot-s0.bin`, `sigu-mcuboot-s1.bin` | the card files for an update |
| `SHA256SUMS` | the hashes of all of them |

You can set up a unit with any J-Link, for example the Debug out of a DK. Connect SWD, GND and VTref,
and power the board. This erases the chip, wallet included:

```sh
nrfutil device recover          --traits jlink
nrfutil device program          --traits jlink --firmware sigu-full.hex --options chip_erase_mode=ERASE_ALL
nrfutil device x-provision-keys --traits jlink --key-file keyfile.json
nrfutil device reset            --traits jlink
```

Write the firmware first and the keys after that, because an erase removes the keys. If you have more than one J-Link,
use `--serial-number <serial>` instead of `--traits jlink`.
The first boot locks the debug port. After that, you update from the SD card. Only `nrfutil device recover` opens the port again.

## Without installing anything

`docker/Dockerfile` has all tools for the firmware, the sim, the tests and the web build.
CI uses it too. From the workspace (`sigu/`):

```sh
docker build -t sigu-build -f sigu-firmware/docker/Dockerfile sigu-firmware
docker run --rm -it -u "$(id -u):$(id -g)" -e HOME=/tmp -v "$PWD:/work" -w /work sigu-build
```

West is in the image, so the west and build commands above work without changes.
The container has no display and no USB. Run the sim with `--headless` or use the web build,
and flash from a native build. A CMake build folder contains absolute paths,
so don't use the same build folders in the container and on the host.
The image has a user `dev` and keeps its PATH in login shells, so you can also use it as the base for your own dev container.

## Editor
Editors with clangd need one compile database. Build the board and the sim,
then run `./compdb.py`. It links the database into the workspace folder, so clangd also finds files in `external/`.
Start clangd with `--query-driver=**/arm-zephyr-eabi-gcc`.

The design, the threat model, the release build and firmware updates are in [ARCHITECTURE.md](ARCHITECTURE.md).

License: GPL-3.0-or-later ([LICENSE](LICENSE)). Third-party parts: [THIRD_PARTY.md](THIRD_PARTY.md).

# Simulator

The simulator builds the firmware sources for your computer. The panel is a window, the three keys
are on the keyboard, and the SD card is a folder. A PSBT signed here has the same bytes as on the
device.

## Build

```sh
brew install cmake sdl3              # macOS
sudo apt install cmake libsdl3-dev   # Debian 13, Ubuntu 25.04 or newer

cmake -S sim -B sim/build
cmake --build sim/build -j
```
`external/` from west must be next to this repo (`../external`), like for the firmware. If it is
somewhere else, pass `-DEXTERNAL_DIR=...`.

## Run
```sh
sim/build/sigu-sim
```

Options:
- `--ephemeral`: a new wallet in a temp folder that is removed at exit.
- `--ps DIR`, `--card DIR`: other folders.
- `--no-card`: start without a card in the slot.
- `--scale N`: window zoom, 1 to 4. The default 1 shows each panel pixel as one screen pixel.
- `--reboot`: keep all flash (slot0, slot1, s0, s1, the install record) in the PS folder between
  runs, and boot the real MCUboot (`sim/mcuboot`) before NS starts. So each run is one boot of the
  same device. MCUboot checks the SHA-256 TLV of an image here, not a signature like on the device.
- `--headless`: no window, for scripts.

## Camera

On the web page, "Use my camera" turns on your webcam for Device → Camera and Sign → Scan QR code.
The firmware makes the viewfinder picture and decodes the QR code, like on the device. The pictures
stay in the browser.

The desktop sim can't use a webcam. There, the command `camera <file>` shows a picture to the camera
while the Camera screen or a scan is open. The file has 480 x 480 gray bytes. A QR code needs a few
pictures. `camera unplug` simulates a device without a camera.

## Scripting

The sim reads one command per line from stdin and answers `ok ...` or `err ...`. This works with
and without the window. The most common commands:

```
key a|s|d [count]              press the left, middle or right key
wait <ms>
shot <file.png>                save the panel as a PNG
text                           the text on the panel
card in|out                    put the SD card in, or take it out
camera <file>                  show a picture to the camera, see Camera
cam ur [seconds]               the dev shell's cam command, its output goes to stderr
wallet setup <pin> <words...>  restore a wallet from a mnemonic (no opcode does this)
wallet open <pin> [passphrase]
quit
```

The full list is at the top of `src/control.c`. It also has the commands for the tests: boot, flash
and a malicious NS.

This example sets up a wallet with a known seed and takes a screenshot of the status screen:

```sh
printf '%s\n' "wallet setup 12345678 abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon about" \
  "wallet open 12345678" "wait 1200" "shot status.png" quit | sim/build/sigu-sim --headless --ephemeral
```

## Web

Emscripten builds the same code to WebAssembly.

```sh
brew install emscripten

emcmake cmake -S sim -B sim/build-web
cmake --build sim/build-web -j
python3 -m http.server -d sim/build-web 8000   # then open http://localhost:8000
```

To publish it, copy `index.html`, `style.css`, `example.psbt`, `sigu-sim.js` and `sigu-sim.wasm`
from `sim/build-web` to any static host. It needs no special headers, because the threads are fibers
on the one JS thread and not Web Workers. The wallet and the card stay in the browser's IndexedDB. On
the page you can add PSBTs to the card and download the signed files. "Create example" stores an
example wallet (PIN 12345678, no passphrase) and puts `example.psbt` for it on the card, so you can
try it without another wallet. In the browser console, `sigu.command("key d")` takes the same commands
as stdin above.

## Tests

`tests/` (in the repo root) has the end-to-end tests of the wallet firmware on this sim, one file per
feature. `sim.py` runs one sim, `case.py` is the base class and `images.py` makes the install images.
The tests press the keys of the panel, and call the SP like a malicious NS would. They sign the
example PSBT from `sim/txlab.py` (the test wallet and a reference signer) from the card and compare it
with the bytes that the device signed. `tests/test_txlab.py` checks txlab itself. The tests need
Python 3.10 or newer and `sim/requirements.txt`. The venv from the [README](../README.md#simulator)
has both, or you can make a new one:

```sh
python3 -m venv sim/.venv
sim/.venv/bin/pip install -r sim/requirements.txt
sim/.venv/bin/python tests/run.py
SIGU_SIM_WEB=1 sim/.venv/bin/python tests/run.py
```

The last line runs the same tests with the WebAssembly build in node (`sim/web/node_host.cjs`).
`run.py` runs the tests in parallel, one sim per test, because most of the time a test just waits for
the sim. So it takes about 40 s instead of 8 min. `-j N` sets how many run at once. You can pick tests
by name (`run.py wipe`) or a whole file (`run.py test_install.`, with the dot).
`python -m unittest discover -s tests` also works and runs one test after the other.

## Sanitizers and fuzzing

The sim build fails on any warning in our sources (`-Wall -Wextra -Werror`). If a newer compiler has
new warnings, turn this off with `-DSIGU_SIM_WERROR=OFF`.

To run the same tests with ASan and UBSan:

```sh
cmake -S sim -B sim/build-asan -DSIGU_SIM_SANITIZE=ON
cmake --build sim/build-asan -j
SIGU_SIM=sim/build-asan/sigu-sim sim/.venv/bin/python tests/run.py
```

`fuzz/` has libFuzzer targets for the code that reads NS input: `fuzz_psbt` (the PSBT parser and
writer), `fuzz_prev_tx` (`prev_tx_output()`), `fuzz_records` (the `tx_records` unpack),
`fuzz_files_set` (the `FILES_SET` handler), `fuzz_tx_session` (the tx session with a malicious NS),
`fuzz_install` (the slot1 image and the install record) and `fuzz_ur` (the PSBT of an animated QR
code). CI runs each for 60 s. They need clang with libFuzzer (Linux, or `brew install llvm` and
`-DCMAKE_C_COMPILER=$(brew --prefix llvm)/bin/clang`). Apple clang doesn't have libFuzzer, so there
the targets only replay files.

```sh
cmake -S sim -B sim/build-fuzz -DSIGU_SIM_FUZZ=ON
cmake --build sim/build-fuzz -j
sim/.venv/bin/python sim/fuzz/make_corpus.py sim/build-fuzz/corpus
sim/build-fuzz/fuzz/fuzz_psbt -dict=sim/fuzz/psbt.dict -max_total_time=60 sim/build-fuzz/corpus/fuzz_psbt
sim/build-fuzz/fuzz/fuzz_psbt crash-<hash>     # replay a crash, also with Apple clang
```

## How it works

| Device | Sim |
|---|---|
| TF-M IPC (`psa_wait`, `psa_call`, ...) | `src/ipc.c`: SP and NS are threads, one message at a time |
| Threads | `src/sched_pthread.c` on the desktop, `src/sched_fiber.c` (Asyncify fibers) on the web |
| TIMER22 tick | `src/tick.c`: a thread raises the IRQ signal every 20 ms |
| ST7789 panel | `src/panel_hw.c`: a framebuffer, shown by `src/window.c` (SDL3) |
| GPIO keys | `src/input.c`: a queue of key presses from the window, the page or stdin, one per tick |
| OV5640 and the FLPR | `src/camera.c`: a thread puts the lines of a webcam picture or a file in the ring |
| Protected Storage | `src/ps.c`: one file per UID |
| Oberon PSA crypto | Mbed TLS 3.6 PSA |
| Zephyr (NS) | `shim/zephyr/`, `src/kernel.c`, `src/heap.c`, `src/card.c` (FAT → folder) |
| RRAM partitions | `src/flash.c`: slot0, slot1, s0, s1 and the install record in RAM, one flash map API |
| MCUboot | the real bootutil from `external/`, with `app/mcuboot_hooks`, in `mcuboot/` |

The SP runs its real `tfm_bitcoin_init()` loop. NS starts when the SP waits in `psa_wait()`,
like on TF-M.

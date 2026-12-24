// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The functions that the parts of the sim call on each other. The firmware never sees this file.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The SP entry point from bitcoin_service.c.
void tfm_bitcoin_init(void);

// ipc.c. Raises an IRQ signal, like the hardware would. It has no effect before psa_irq_enable().
void sim_ipc_irq(uint32_t signal);
// Blocks until the SP waits in psa_wait() for the first time.
void sim_ipc_wait_ready(void);
// Blocks until the SP has finished `n` more display ticks.
void sim_ipc_wait_ticks(uint32_t n);

// Simulates slow calls for the tests:
// each psa_call keeps the SP thread busy for `ms` longer,
// like a call that derives keys on the device. 0 turns it off.
void sim_ipc_cost(uint32_t ms);
// Returns how many display ticks the SP has finished.
uint32_t sim_ipc_ticks(void);

// Runs `n` display ticks now, without the 20 ms between them.
void sim_tick_burst(uint32_t n);
// With `hold`, no IRQ reaches the SP, and one that is already raised is finished first.
// Without it, the IRQs that came in between are raised at once.
// So a test can send messages without a tick between them, like a fast NS.
void sim_ipc_hold_irqs(bool hold);
// Runs `fn` on the SP thread between two messages and blocks until it returns.
// This is how the sim calls SP functions that have no opcode.
void sim_ipc_run_on_sp(void (*fn)(void *arg), void *arg);

// ps.c. Sets where PS keeps its files. NULL means a temp dir that is removed at exit.
bool sim_ps_init(const char *dir);
// Simulates a failure at the `at`-th PS write from now.
// "cut" ends the process before the write is done (a power loss), "cutafter" ends it right after,
// and "fail" makes the write fail. "off" stops it.
void sim_ps_fault(const char *mode, uint32_t at);

// kernel.c. Starts the SP, and then the NS threads once the SP waits in psa_wait().
void sim_start(void);
// Stops the NS threads at their next k_msleep(), or lets them run again.
// So a script can play a malicious NS without the honest NS threads in its way.
void sim_ns_freeze(bool on);

// card.c. `dir` is the folder that is used as the SD card.
// With `in`, the card is in the slot at the start.
bool sim_card_init(const char *dir, bool in);
const char *sim_card_dir(void);
// Takes the card out of the slot or puts it in. NS sees it within a second.
void sim_card_set(bool in);
bool sim_card_in(void);

// flash.c. Sets which s0/s1 slot runs the bootloader and its b0 version.
void sim_boot_set(bool s0_active, uint32_t version);
// Makes the running app a test image that NS hasn't confirmed yet.
void sim_boot_unconfirmed(void);
// Writes slot1 to a host file. Returns false on an I/O error.
bool sim_slot1_dump(const char *path);
// Runs one boot of the real MCUboot with our hooks (sim/mcuboot) on the sim's flash.
// If `cut` is not 0, the power fails at that flash write (or erase), so only part of it is done.
void sim_mcuboot(uint32_t cut);
// Saves all flash, and restores it.
void sim_flash_snapshot(void);
bool sim_flash_restore(void);
// Writes slot0 to a host file. Returns false on an I/O error.
bool sim_slot0_dump(const char *path);
// Keeps the flash over a restart: loads every flash area from `dir` if it was saved there before,
// and saves them all there at exit.
void sim_flash_keep(const char *dir);
// Plays a broken NS: requests an install without the panel, or flips a byte of slot1.
void sim_forge_request(bool permanent);
void sim_forge_byte(uint32_t off);
// Plays a broken NS: makes the trailer of slot0 look like in the middle of a swap.
void sim_forge_resume(void);
// Plays an NS that never requests: removes the request from the trailer of slot1.
void sim_forge_clear(void);
// A power loss in the middle of the last write of the install record in this run.
void sim_forge_tear(void);
// Plays a malicious NS: writes a host file to the start of slot1.
// Returns false if it can't read the file.
bool sim_forge_slot1(const char *path);
// A power loss in the next install record write of the SP, after `words` 32-bit words.
void sim_forge_auth_cut(int words);
// For firmware_flash.c. Returns true once if such a power loss is set, with the number of words.
bool sim_auth_cut_take(uint32_t *words);

// panel_hw.c. Copies the panel to `out` (240*240 RGB565, host byte order).
// Returns the frame counter.
uint32_t sim_panel_read(uint16_t *out, uint8_t *light, bool *blank);
// Returns the backlight in percent.
uint8_t sim_panel_light(void);
// Writes the panel to a PNG file. Returns false on an I/O error.
bool sim_panel_png(const char *path);

// panel_text.c. Returns the text that is on the panel now, see there. Call this on the SP thread.
void sim_panel_text(char *out, size_t size);

// input.c. Puts key presses (INPUT_* bits) in the queue. The SP reads them on its next tick.
void sim_input_press(uint32_t keys);

// camera.c. The size of a camera picture: 480 x 480, 1 byte of gray per pixel.
#define SIM_CAMERA_SIZE (480 * 480)
// True while NS runs the camera and the last picture is read.
bool sim_camera_wants(void);
// Shows a picture to the camera. If the camera doesn't want one, it does nothing and returns false.
bool sim_camera_picture(const uint8_t *gray);
// Shows a file of SIM_CAMERA_SIZE bytes to the camera and blocks until it is read.
// Returns NULL, or what failed.
const char *sim_camera_file(const char *path);
// The sensor no longer answers, for the next start of the camera.
void sim_camera_unplug(void);

// shell.c. Starts a cam command of the dev build's shell. NULL or why it did not start.
const char *sim_shell_run(const char *args);

// window.c. Opens the window.
// After that, the main thread calls sim_window_frame() until it returns false,
// which means that the window is closed.
bool sim_window_open(int scale);
bool sim_window_frame(void);

// control.c. Runs one command line and prints the reply. Returns false on "quit".
bool sim_control_line(const char *line);

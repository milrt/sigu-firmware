// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// Nothing to do here.
// The SD card has its own thread (K_THREAD_DEFINE), and a dev build adds the shell thread.
// The panel and the keys belong to TFM_SP_BITCOIN.
int main(void)
{
    return 0;
}

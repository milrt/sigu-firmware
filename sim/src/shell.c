// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// Runs a shell command of the dev build on its own thread,
// so the control loop can still show camera pictures and press keys. One command at a time.

#include "sched.h"
#include "sim.h"
#include <stdio.h>
#include <string.h>
#include <zephyr/shell/shell.h>

#define ARGS_MAX 4

extern const struct sim_shell_cmd *const sim_shell_cam; // camera_shell.c

static const struct shell sh;
static const struct sim_shell_cmd *cmd;
static char text[64];
static char *argv[ARGS_MAX];
static size_t argc;
static bool busy; // under the lock

static void shell(void *arg)
{
    (void)arg;
    for (;;) {
        sched_lock();
        while (!busy) {
            sched_wait();
        }
        sched_unlock();
        fprintf(stderr, "[SHELL] cam %s: %d\n", cmd->name, cmd->handler(&sh, argc, argv));
        sched_lock();
        busy = false;
        sched_unlock();
    }
}

const char *sim_shell_run(const char *args)
{
    static bool started;

    sched_lock();
    bool was_busy = busy;
    sched_unlock();

    if (was_busy) {
        return "a command runs";
    }
    snprintf(text, sizeof(text), "%s", args);
    argc = 0;
    for (char *a = strtok(text, " \t\r\n"); a && argc < ARGS_MAX; a = strtok(NULL, " \t\r\n")) {
        argv[argc++] = a;
    }
    for (cmd = sim_shell_cam; argc && cmd->name; cmd++) {
        if (!strcmp(cmd->name, argv[0]) && argc >= cmd->mandatory &&
            argc <= cmd->mandatory + cmd->optional) {
            sched_lock();
            busy = true;
            sched_wake();
            sched_unlock();
            if (!started) {
                started = true;
                sched_start("shell", shell, NULL);
            }
            return NULL;
        }
    }
    return "no such cam command";
}

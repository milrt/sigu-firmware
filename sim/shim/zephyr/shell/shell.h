// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// Just enough of Zephyr's shell for camera_shell.c. Output goes to stderr with a [SHELL] prefix.
// sim_shell_run() in src/shell.c runs a command.

#pragma once

#include <stddef.h>
#include <stdio.h>

struct shell {
    int unused;
};

typedef int (*shell_cmd_handler)(const struct shell *sh, size_t argc, char **argv);

struct sim_shell_cmd {
    const char *name; // NULL ends a list
    shell_cmd_handler handler;
    size_t mandatory; // arguments, with the name
    size_t optional;
};

#define shell_print(sh, fmt, ...) ((void)(sh), fprintf(stderr, "[SHELL] " fmt "\n", ##__VA_ARGS__))
#define shell_error shell_print

#define SHELL_CMD_ARG(name, subcmds, help, handler, mandatory, optional)                           \
    {#name, handler, mandatory, optional}
#define SHELL_SUBCMD_SET_END {NULL, NULL, 0, 0}
#define SHELL_STATIC_SUBCMD_SET_CREATE(name, ...)                                                  \
    static const struct sim_shell_cmd name[] = {__VA_ARGS__}
#define SHELL_CMD_REGISTER(name, subcmds, help, handler)                                           \
    const struct sim_shell_cmd *const sim_shell_##name = *(subcmds)

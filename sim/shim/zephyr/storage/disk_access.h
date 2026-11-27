#pragma once

#include <stdint.h>

#define DISK_IOCTL_CTRL_INIT 5
#define DISK_IOCTL_CTRL_DEINIT 6

// Returns 0 if the card folder exists. Otherwise -EIO, like for a card that doesn't start.
int disk_access_ioctl(const char *pdrv, uint8_t cmd, void *buff);

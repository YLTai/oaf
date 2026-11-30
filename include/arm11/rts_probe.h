/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "types.h"

bool rtsProbeIsRom(const void *rom, u32 size);
bool rtsProbeMarkStarted(void);
void rtsProbeRun(void);

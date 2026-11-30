/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "types.h"
bool rtsDemoIsRom(const void *rom,u32 size);
void rtsDemoInit(void);
void rtsDemoUpdate(void);
void rtsDemoFinish(void);

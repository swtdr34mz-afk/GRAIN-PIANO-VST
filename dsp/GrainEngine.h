/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
/* The FM-1 mod's sound engine (dsp/grain.c, the same file but for two plugin changes: g_render writes floats, and a
 * forward declaration is gone, the loop's defaults come with g_seq_cfg, the compiler barrier is GP_BARRIER) as one C++ object per plugin instance. On the FM-1 there is one engine, so its state
 * lives in file statics; included inside this struct, every one of them becomes a member, every function a method,
 * and two instances in one DAW never share anything. */
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <atomic>
/* (the FM-1's compiler barrier, for every compiler: the queue is filled and read on the audio thread here anyway) */
#define GP_BARRIER() std::atomic_signal_fence(std::memory_order_seq_cst)
#ifndef PLAT_HOST
#define PLAT_HOST 1
#endif
#include "grain.h"
#include "fastmath.h"
#include "plat.h"
#include "SincRead.h"
#include "LiveGrand.h"
/* the loop's MIDI clock out (the FM-1 sends it on USB): the plugin sends none */
inline void plat_midi_send(uint32_t, uint32_t) {}

namespace gp {
struct Engine {
#define static
#include "grain.c"
#undef static
};
}

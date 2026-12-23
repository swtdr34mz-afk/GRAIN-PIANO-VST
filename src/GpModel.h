/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
/* GRAIN PIANO's instrument around the engine, as the FM-1 mod has it (app.c): the knobs, the eight presets with their
 * two macros each, the scales (microtonal ones too), the keys' layouts and the low split. Plain data and functions,
 * no JUCE: the processor and the tests share it. */
#pragma once
#include <cstdint>
#include <cmath>
#include "grain.h"

namespace gp {

/* the knobs, in the FM-1's order (a preset is one value 0..100, or a name's number, each) */
enum { K_TONE, K_DYN, K_MIX, K_SIZE, K_DENS, K_POS, K_SPRAY, K_ATK, K_REL, K_PEDAL, K_FREEZE, K_LRATE, K_LDEPTH,
       K_LTARGET, K_WOBBLE, K_RSIZE, K_RMIX, K_DELAY, K_FELT, K_REV, K_HALO, K_HAMT, K_WIDTH, K_TEX, K_TLEV, K_TCHAR,
       K_TREACT, K_PRESS, K_PAMT, K_MLEV, K_MSCAN, K_PULSE, K_BPM, K_SWING, K_PUMP, K_M1, K_M2, NK };
#define NPRESET 8

typedef struct { uint8_t k; int8_t d; uint8_t thr; } mac_ent_t;
typedef struct { const char *name; uint8_t n; mac_ent_t e[8]; } macro_t;
typedef struct { const char *name, *shrt; uint8_t n; float period; float c[13]; } scale_t;

#include "GpTables.inc"

constexpr int NSCALE = (int)(sizeof SCALES / sizeof SCALES[0]);
enum { KEYS_SNAP, KEYS_WHITE, KEYS_ALL, NKEYMODE };
inline const char *const KEYS_NAME[NKEYMODE] = {"SNAP", "WHITE", "ALL"};
inline const char *const ROOT_NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
inline const char *const LEN_NAME[5] = {"1 BAR", "2 BARS", "4 BARS", "8 BARS", "16 BARS"};
inline const char *const QUANT_NAME[4] = {"OFF", "1/16", "1/8", "1/8T"};
inline const char *const CLICK_NAME[NCLICK] = {"OFF", "REC", "ON"};
inline const char *const SOCT_NAME[4] = {"OFF", "-1 OCT", "-2 OCT", "-3 OCT"};
inline const uint8_t LEN_BARS[5] = {1, 2, 4, 8, 16};
inline const uint8_t QUANT_TICKS[4] = {0, 24, 48, 32};

/* a knob that picks from names: their list and count (0: a value 0..100) */
inline const char *const *knobNames(int k, int *n)
{
    switch (k) {
    case K_LTARGET: *n = NLFO_TARGET; return TARGET_NAME;
    case K_HALO: *n = NHALO; return HALO_NAME;
    case K_TEX: *n = NTEX; return TEX_NAME;
    case K_PRESS: *n = NPRESS; return PRESS_NAME;
    case K_PULSE: *n = NPULSE; return PULSE_NAME;
    default: *n = 0; return nullptr;
    }
}

/* PERFORM: four macros of the plugin, the same on every preset, on top of it and of its own two macros: each turns
 * many knobs at once and far, so one hand changes the whole world (0: the preset as it is). A threshold entry (thr)
 * switches its list knob from that value on. */
typedef struct { const char *name, *tip; uint8_t n; mac_ent_t e[10]; } wmacro_t;
constexpr int NWORLD = 4;
inline const wmacro_t WORLD[NWORLD] = {
    {"MELT", "the piano melts into a slow cloud of grains", 9,
     {{K_MIX, 85, 0}, {K_DENS, 55, 0}, {K_SIZE, 45, 0}, {K_FREEZE, 60, 0}, {K_ATK, 40, 0}, {K_REL, 45, 0},
      {K_RMIX, 25, 0}, {K_PEDAL, 40, 0}, {K_TONE, -10, 0}}},
    {"FLOW", "long grains drift slowly through the note, wide and soft", 9,
     {{K_SIZE, 45, 0}, {K_DENS, 40, 0}, {K_MIX, 45, 0}, {K_SPRAY, 15, 0}, {K_LTARGET, LFO_POS, 30}, {K_LDEPTH, 45, 0},
      {K_LRATE, -20, 0}, {K_ATK, 45, 0}, {K_WIDTH, 55, 0}}},
    {"INFINITE", "the room grows endless, a halo of octaves and fifths rises", 9,
     {{K_RSIZE, 75, 0}, {K_RMIX, 60, 0}, {K_DELAY, 55, 0}, {K_HALO, HALO_OCT5, 35}, {K_HAMT, 70, 0},
      {K_WIDTH, 45, 0}, {K_PEDAL, 50, 0}, {K_REL, 35, 0}, {K_TONE, 15, 0}}},
    {"GLOW", "warm and golden: felt, an octave halo, the pedal down", 9,
     {{K_FELT, 55, 0}, {K_TONE, -15, 0}, {K_HALO, HALO_OCT, 30}, {K_HAMT, 65, 0}, {K_PEDAL, 45, 0}, {K_RMIX, 30, 0},
      {K_REL, 30, 0}, {K_DELAY, 20, 0}, {K_MIX, 40, 0}}},
};

/* the engine's parameters from the knobs (0..100 or a name's number), the preset's two macros on top (at 0 the preset
 * as it is, turned up it comes to life), and the tempo (BPM) */
inline gparams_t makeParams(const int *kin, int preset, float bpm, const int *world = nullptr)
{
    int k[NK + NXF] = {};          /* (after the knobs: the grains that listen, K_PRISM ..) */
    for (int i = 0; i < NK; ++i) k[i] = kin[i];
    for (int m = 0; m < 2; ++m) {
        const macro_t *mc = &MACRO[(preset % NPRESET + NPRESET) % NPRESET][m];
        const int v = kin[K_M1 + m];
        for (int i = 0; i < mc->n; ++i) {
            const mac_ent_t *x = &mc->e[i];
            if (x->thr) { if (v >= x->thr) k[x->k] = x->d; }
            else { int y = k[x->k] + x->d * v / 100; k[x->k] = y < 0 ? 0 : y > 100 ? 100 : y; }
        }
    }
    const int atk0 = k[K_ATK];
    for (int m = 0; world && m < NWORLD; ++m) {
        const int v = world[m];
        for (int i = 0; i < WORLD[m].n && v > 0; ++i) {
            const mac_ent_t *x = &WORLD[m].e[i];
            if (x->thr) { if (v >= x->thr) k[x->k] = x->d; }
            else { int y = k[x->k] + x->d * v / 100; k[x->k] = y < 0 ? 0 : y > 100 ? 100 : y; }
        }
    }
    /* MELT and FLOW soften the attack, together by seconds: a key seemed dead. They stop at 0.17 s (the knob itself does not) */
    if (k[K_ATK] > 62) k[K_ATK] = atk0 > 62 ? atk0 : 62;
    gparams_t p{};
    auto F = [&](int i) { return (float)k[i] * 0.01f; };
    p.tone = F(K_TONE); p.dyn = F(K_DYN); p.mix = F(K_MIX);
    p.size = F(K_SIZE); p.dens = F(K_DENS); p.pos = F(K_POS); p.spray = F(K_SPRAY);
    p.atk = F(K_ATK); p.rel = F(K_REL); p.pedal = F(K_PEDAL); p.freeze = F(K_FREEZE);
    p.lrate = F(K_LRATE); p.ldepth = F(K_LDEPTH); p.wobble = F(K_WOBBLE); p.ltarget = (uint8_t)k[K_LTARGET];
    p.rsize = F(K_RSIZE); p.rmix = F(K_RMIX); p.delay = F(K_DELAY); p.felt = F(K_FELT);
    p.rev = F(K_REV); p.halo = (uint8_t)k[K_HALO]; p.hamt = F(K_HAMT); p.width = F(K_WIDTH);
    p.tex = (uint8_t)k[K_TEX]; p.tlev = F(K_TLEV); p.tchar = F(K_TCHAR); p.treact = F(K_TREACT);
    p.press = (uint8_t)k[K_PRESS]; p.pamt = F(K_PAMT); p.mlev = F(K_MLEV); p.mscan = F(K_MSCAN);
    p.pulse = (uint8_t)k[K_PULSE]; p.bpm = bpm; p.swing = F(K_SWING); p.pump = F(K_PUMP);
    for (int i = 0; i < NXF; ++i) p.xf[i] = F(NK + i);
    p.live = 1; p.lowg = 1.0f; p.top = 0.7f;
    return p;
}

/* a degree's pitch, MIDI (fractions too), from base */
inline float degreePitch(const scale_t &sc, float base, int d)
{
    const int per = d >= 0 ? d / sc.n : -((-d + sc.n - 1) / sc.n), st = d - per * sc.n;
    return base + ((float)per * sc.period + sc.c[st]) * 0.01f;
}

inline bool isWhite(int n) { static const bool W[12] = {1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 1}; return W[((n % 12) + 12) % 12]; }
inline int whiteIndex(int n)   /* white keys from C4 (60): C4 0, D4 1 ... (below: negative) */
{
    int w = 0;
    if (n >= 60) { for (int i = 60; i < n; ++i) w += isWhite(i); }
    else { for (int i = n; i < 60; ++i) w -= isWhite(i); }
    return w;
}

struct KeyMap { int scale = 0, root = 0, mode = KEYS_SNAP, splitOct = 0, splitPoint = 60, leftScale = 0; };

/* what MIDI note n plays: false = nothing (a black key in WHITE); the pitch (MIDI, fractions too). The scale's root sits
 * in the octave of C4; WHITE: the white keys are the scale's degrees in a row from C4, ALL: every key one degree,
 * SNAP: the key's own pitch, down to the scale's nearest step. SPLIT: below the split point the keys play splitOct
 * octaves lower, in their own scale (leftScale 1..15; 0 the same) */
inline bool keyPitch(const KeyMap &m, int n, float *pitch, bool *root = nullptr)
{
    const bool left = m.splitOct > 0 && n < m.splitPoint;
    const int si = left && m.leftScale > 0 ? m.leftScale - 1 : m.scale;
    const scale_t &sc = SCALES[((si % NSCALE) + NSCALE) % NSCALE];
    const float drop = left ? 12.0f * (float)m.splitOct : 0.0f;
    float base = 60.0f + (float)(((m.root % 12) + 12) % 12);
    if (base > 66.0f) base -= 12.0f;     /* (the root nearest C4) */
    if (m.mode == KEYS_WHITE || m.mode == KEYS_ALL) {
        int d;
        if (m.mode == KEYS_ALL) d = n - 60;
        else {
            if (!isWhite(n)) return false;
            d = whiteIndex(n);
        }
        *pitch = degreePitch(sc, base, d) - drop;
        if (root) *root = ((d % sc.n) + sc.n) % sc.n == 0;
        return true;
    }
    /* SNAP: the nearest step at or below the key */
    const float c = ((float)n - base) * 100.0f;
    const int per = (int)std::floor(c / sc.period);
    float best = -1e9f;
    int bd = 0;
    for (int i = -1; i <= 1; ++i)
        for (int s = 0; s < sc.n; ++s) {
            const float x = (float)(per + i) * sc.period + sc.c[s];
            if (x <= c + 0.5f && x > best) { best = x; bd = s; }
        }
    *pitch = base + best * 0.01f - drop;
    if (root) *root = bd == 0 && c - best < 0.5f;
    return true;
}

} // namespace gp

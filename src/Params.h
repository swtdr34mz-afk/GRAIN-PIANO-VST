/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
/* GRAIN PIANO's parameters for the host: the FM-1's knobs (gp::K_*, but BPM: one tempo for all), then the instrument's
 * own (scale, split, the loop, MEMORY, volume). A knob holds 0..100, a list its entry. */
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "GpModel.h"

namespace gpx {

enum {
    X_SCALE = gp::NK, X_ROOT, X_KEYS, X_SOCT, X_SPOINT, X_SLSC, X_LEN, X_QUANT, X_CLICK, X_TEMPO, X_MEMORY, X_VOLUME,
    X_W1, X_W2, X_W3, X_W4,          /* PERFORM: gp::WORLD's four macros */
    X_TUNE, X_BODY, X_STRINGS, X_HAMMER, X_RESON, X_CHAR,   /* INSTRUMENT */
    X_LOW, X_LPOINT, X_LLEV,         /* LOW SPLIT: the bass under its point, its level (50: as it is) */
    X_GRAND,                         /* the piano: 0 RECORDED, 1 LIVE (calculated) */
    X_VLIMIT,                        /* VOICE LIMIT: the notes at once (G_NV: off); the project's, not a sound's */
    NPARAM
};

inline bool exists(int p) { return p != gp::K_BPM; }   /* (the per-preset BPM of the FM-1 is the one TEMPO here) */
int listCount(int p);                                  /* 0: a value */
inline bool isList(int p) { return listCount(p) > 0; }
int minOf(int p);
int maxOf(int p);
int defaultOf(int p);
juce::String paramId(int p);
juce::String paramName(int p);
juce::String valueText(int p, int v, int preset = -1);   /* as the panel shows it (a macro: its name with the preset) */

juce::AudioProcessorValueTreeState::ParameterLayout layout();

} // namespace gpx

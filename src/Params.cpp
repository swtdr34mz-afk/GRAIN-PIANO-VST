/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
#include "Params.h"

namespace gpx {
using namespace gp;

static const char *const X_NAME[NPARAM - NK] = {"Scale", "Root", "Keys", "Split", "Split Point", "Left Scale",
                                                "Loop Length", "Quantize", "Click", "Tempo", "Memory Freeze", "Volume",
                                                "Melt", "Flow", "Infinite", "Glow",
                                                "Tuning", "Body", "Strings", "Hammer", "Resonance", "Character",
                                                "Low Split", "Low Split Point", "Low Split Level", "Grand", "Voice Limit"};
static const char *const X_ID[NPARAM - NK] = {"scale", "root", "keys", "split", "split_point", "left_scale",
                                              "loop_length", "quantize", "click", "tempo", "memory_freeze", "volume",
                                              "perform_melt", "perform_flow", "perform_infinite", "perform_glow",
                                              "tuning", "body", "strings", "hammer", "resonance", "character",
                                              "low_split", "low_split_point", "low_split_level", "grand", "voice_limit"};

int listCount(int p)
{
    if (p < NK) { int n; knobNames(p, &n); return n; }
    switch (p) {
    case X_SCALE: return NSCALE;
    case X_ROOT: return 12;
    case X_KEYS: return NKEYMODE;
    case X_SOCT: return 4;
    case X_SLSC: return NSCALE + 1;
    case X_LEN: return 5;
    case X_QUANT: return 4;
    case X_CLICK: return NCLICK;
    case X_MEMORY: return 2;
    case X_LOW: return NLOW;
    case X_GRAND: return 2;
    default: return 0;
    }
}

int minOf(int p) { return p == X_VLIMIT ? 1 : p == X_TEMPO ? 60 : p == X_SPOINT || p == X_LPOINT ? 24 : 0; }
int maxOf(int p)
{
    if (isList(p)) return listCount(p) - 1;
    if (p == X_TEMPO) return 200;
    if (p == X_VLIMIT) return G_NV;
    if (p == X_SPOINT || p == X_LPOINT) return 96;
    return 100;
}

int defaultOf(int p)
{
    if (p < NK) return PRESET_K[0][p];
    switch (p) {
    case X_LEN: return 2;          /* 4 bars */
    case X_QUANT: return 1;        /* 1/16 */
    case X_CLICK: return CLICK_REC;
    case X_TEMPO: return 120;
    case X_SPOINT: return 60;      /* C3 (MIDI 60), the standard split point */
    case X_LPOINT: return 48;      /* C2 (MIDI 48) */
    case X_LLEV: return 50;
    case X_GRAND: return 1;        /* LIVE (projects from before 2.1: RECORDED, see setStateInformation) */
    case X_VOLUME: return 80;
    case X_VLIMIT: return G_NV;    /* off */
    case X_BODY: return 50;        /* as recorded */
    case X_RESON: return 30;
    case X_CHAR: return 20;
    default: return 0;
    }
}

juce::String paramName(int p)
{
    if (p < NK) {
        if (p == K_M1) return "Macro 1";
        if (p == K_M2) return "Macro 2";
        return juce::String(K_NAME[p]).toLowerCase().replace(" ", " ").substring(0, 1).toUpperCase() +
               juce::String(K_NAME[p]).toLowerCase().substring(1);
    }
    return X_NAME[p - NK];
}

juce::String paramId(int p)
{
    if (p >= NK) return X_ID[p - NK];
    return juce::String(K_NAME[p]).toLowerCase().replaceCharacter(' ', '_');
}

static juce::String noteName(int n)
{
    return juce::String(ROOT_NAME[((n % 12) + 12) % 12]) + juce::String(n / 12 - 2);   /* (MIDI 60 = C3, as the DAWs mostly
                                                                                          name it) */
}

juce::String valueText(int p, int v, int preset)
{
    const int c = listCount(p);
    if (c > 0) v = juce::jlimit(0, c - 1, v);
    if (p < NK) {
        int n;
        if (auto *nm = knobNames(p, &n)) return nm[v];
        if ((p == K_M1 || p == K_M2) && preset >= 0)
            return juce::String(MACRO[preset % NPRESET][p - K_M1].name) + " " + juce::String(v);
        return juce::String(v);
    }
    switch (p) {
    case X_SCALE: return SCALES[v].name;
    case X_ROOT: return ROOT_NAME[v];
    case X_KEYS: return KEYS_NAME[v];
    case X_SOCT: return SOCT_NAME[v];
    case X_SPOINT: case X_LPOINT: return noteName(v);
    case X_LOW: { static const char *const N[NLOW] = {"OFF", "BASS", "DRY BASS"}; return N[v]; }
    case X_LLEV: return (v > 50 ? "+" : "") + juce::String((float)(v - 50) * 0.24f, 1) + " dB";
    case X_SLSC: return v == 0 ? juce::String("SAME") : juce::String(SCALES[v - 1].name);
    case X_LEN: return LEN_NAME[v];
    case X_QUANT: return QUANT_NAME[v];
    case X_CLICK: return CLICK_NAME[v];
    case X_TEMPO: return juce::String(v) + " BPM";
    case X_MEMORY: return v ? "ON" : "OFF";
    case X_GRAND: return v ? "LIVE" : "RECORDED";
    case X_VLIMIT: return v >= G_NV ? juce::String("OFF") : juce::String(v);
    case X_BODY: return (v < 40 ? "UPRIGHT " : v <= 60 ? "GRAND " : "CONCERT ") + juce::String(v);
    case X_STRINGS: return (v <= 15 ? "STEEL " : v <= 65 ? "BRONZE " : "GLASS ") + juce::String(v);
    case X_HAMMER: return (v <= 25 ? "FELT " : v <= 70 ? "WOOD " : "METAL ") + juce::String(v);
    case X_TUNE: return (v == 0 ? juce::String("CLEAN") : v < 60 ? "AGED " + juce::String(v) : "HONKY " + juce::String(v));
    case X_VOLUME: return v == 0 ? juce::String("-inf dB") : juce::String(juce::Decibels::gainToDecibels((float)v / 80.0f), 1) + " dB";
    default: return juce::String(v);
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout layout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    for (int p = 0; p < NPARAM; ++p) {
        if (!exists(p)) continue;
        auto attr = juce::AudioParameterIntAttributes().withStringFromValueFunction([p](int v, int) { return valueText(p, v); });
        l.add(std::make_unique<juce::AudioParameterInt>(juce::ParameterID(paramId(p), 1), paramName(p), minOf(p), maxOf(p),
                                                        defaultOf(p), attr));
    }
    return l;
}

} // namespace gpx

/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
/* GRAIN PIANO as a plugin (VST3, AU on the Mac, LV2 on Linux) and a standalone app: the FM-1 mod's engine
 * (dsp/grain.c, one object per instance: dsp/GrainEngine.h) at 44.1 kHz - the rate it was made at - brought to the
 * host's rate (dsp/Resampler.h). Its knobs are the host's parameters, its eight presets the host's programs (each with
 * its own two macros). MIDI notes play it through the scale; the keys' pressure, the sustain pedal and the host's
 * tempo (for PULSE and the LOOP) come along. */
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <atomic>
#include <memory>
#include "GrainEngine.h"
#include "Params.h"
#include "Resampler.h"
#include "SwtdMidiLearn.h"

// the piano's samples in the engine's format ("PNO2"), decoded once per process
struct GpPianoData
{
    GpPianoData();
    juce::HeapBlock<uint8_t> blob;
    uint32_t size = 0;
};

class GpProcessor : public juce::AudioProcessor, public swtd::MidiLearnHost
{
public:
    std::shared_ptr<void> uiKeep;   /* (the editor's drawn parts, kept while a window is open) */
    swtd::MidiLearn midiLearn;
    swtd::MidiLearn &getMidiLearn() override { return midiLearn; }

    GpProcessor();
    ~GpProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout &layouts) const override;
    void processBlock(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;

    juce::AudioProcessorEditor *createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "GRAIN PIANO"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }

    int getNumPrograms() override { return NPRESET; }
    int getCurrentProgram() override { return program.load(); }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override { return gp::PRESET_NAME[juce::jlimit(0, NPRESET - 1, index)]; }
    void changeProgramName(int, const juce::String &) override {}

    void getStateInformation(juce::MemoryBlock &destData) override;
    void setStateInformation(const void *data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    juce::RangedAudioParameter *param(int p) const { return params[(size_t)p]; }
    int value(int p) const { return params[(size_t)p] ? juce::roundToInt(params[(size_t)p]->convertFrom0to1(params[(size_t)p]->getValue())) : 0; }
    void setValue(int p, int v);                 /* (as one gesture: the host records it) */

    /* the player's own presets: files in Documents/swtdr34mz/GRAIN PIANO/Presets (the knobs and whose macros) */
    static juce::File presetFolder();
    bool savePresetFile(const juce::File &f);
    bool loadPresetFile(const juce::File &f);
    juce::String presetName() const;             /* the factory preset's name, or the file's */
    std::atomic<int> program{0};

    /* the LOOP, from the panel: PLAY starts it from the top / stops it; REC records (again: plays on); CLEAR */
    void loopPlay() { loopReq.store(1); }
    void loopRec() { loopReq.store(2); }
    void loopClear() { loopReq.store(3); }
    void panic() { panicReq.store(true); }       /* everything silent, now: notes, grains, room, texture; the LOOP stops */
    void preview(int note) { previewReq.store(note); }   /* the panel's keys */

    /* what the panel shows: a snapshot after each block */
    struct View {
        int ng = 0;
        uint8_t gpos[G_NG], glvl[G_NG], gvoice[G_NG];
        uint8_t vnote[G_NV], vpos[G_NV], von[G_NV];
        float level = 0.0f;
        int loopPlay = 0, loopRec = 0, loopBar = 0, loopBars = 4, nev = 0;
        float loopWhere = 0.0f;
        float evWhere[64]; uint8_t evKind[64]; float evPitch[64];
        int memory = 0;
        float bpm = 120.0f;
        bool hostTempo = false;
        uint8_t env[96];                         /* the last note's sample: its loudness along it (the outline) */
        int lastNote = 60;
        float key[88];                           /* how loud each key's string and grains are, 0..1 */
        float wave[256];                         /* the sound itself, the last 23 ms (every fourth sample, from a rising zero) */
    };
    void view(View &v) const { const juce::SpinLock::ScopedLockType l(viewLock); v = vw; }
    std::atomic<float> uiScale{0.0f};            /* 0: not set yet */
    std::atomic<juce::uint32> notesPlayed{0};    /* (tests) */

    float limiterGain() const { return limGain; }     // (the tools: how far the output's guard takes it down)
private:
    juce::SharedResourcePointer<GpPianoData> piano;   // (before the engine: it reads these frames)
    std::unique_ptr<gp::Engine> eng;
    std::array<float, 4096> heard{};                  // the engine's last samples, for the panel
    uint32_t heardAt = 0;
    ba::Resampler rs;
    std::array<juce::RangedAudioParameter *, gpx::NPARAM> params{};
    std::array<int, gpx::NPARAM> sent{};
    juce::String fileName;
    mutable juce::SpinLock viewLock, nameLock;
    View vw;

    int64_t rendered = 0;
    double pos = 0.0;
    static constexpr int BLOCK = 64;
    std::array<float, 2 * BLOCK> bl{};
    void renderTo(int64_t upto);

    struct Held { bool on = false, sustained = false; };
    std::array<Held, 128> held{};
    bool sustain = false;
    std::atomic<int> loopReq{0}, previewReq{-1};
    std::atomic<bool> panicReq{false};
    int panicState = 0, panicLeft = 0;           /* 1: the output fades (8 ms), 2: silent till the old sound is out, 3: back up */
    float panicG = 1.0f;
    int previewOn = -1, previewLeft = 0;
    int64_t quietSamples = 0;
    /* the limiter that looks ahead (1.5 ms): the lowest gain needed in the window (a deque), let go slowly, then
     * averaged over the window: it is down before the peak comes, without a corner */
    int laN = 64, laAt = 0;
    std::vector<float> laL, laR, laG;
    std::vector<std::pair<float, int64_t>> laQ;
    size_t laQh = 0, laQt = 0;
    int64_t laT = 0;
    double laSum = 0.0, laSum2 = 0.0;            /* (averaged twice, half a window each: the gain turns without a corner) */
    std::vector<float> laG2;
    int laAt1 = 0, laAt2 = 0;
    float limGain = 1.0f, dcX[2] = {}, dcY[2] = {};
    float hfLp[2] = {}, hfEnv = 0.0f, hfGain = 1.0f;
    float vol = 1.0f, volS = -1.0f, volA = 1.0f;              /* VOLUME, gliding there */
    float hostBpm = 0.0f;
    int sentProgram = -1;
    void applyParams(bool force = false);
    void resetEngine();
    void noteOn(int n, float vel);
    void noteOff(int n);
    void fillView();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GpProcessor)
};

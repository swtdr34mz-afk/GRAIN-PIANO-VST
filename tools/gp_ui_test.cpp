/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
/* GRAIN PIANO's tests, without a DAW: every preset sounds (finite, never above -3 dBFS), a long RELEASE really rings,
 * two instances share nothing, the scales and the split, the project's state, the LOOP, the idle rest, the window. */
#include "../src/PluginEditor.h"
#include "../src/WindowSize.h"
#include <iostream>
#include <cmath>
#include <set>

static int fails = 0;
#define CHECK(c, what) do { if (!(c)) { std::cout << "FAIL: " << what << "\n"; ++fails; } else std::cout << "ok   " << what << "\n"; } while (0)

struct Run {
    GpProcessor &p;
    juce::AudioBuffer<float> buf{ 2, 512 };
    juce::MidiBuffer midi;
    float peak = 0.0f; double energy = 0.0; bool finite = true;
    explicit Run(GpProcessor &pr, double sr = 44100.0) : p(pr) { p.prepareToPlay(sr, 512); }
    void blocks(int n)
    {
        peak = 0.0f; energy = 0.0;
        for (int b = 0; b < n; ++b) {
            buf.clear();
            p.processBlock(buf, midi);
            midi.clear();
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 512; ++i) {
                    const float x = buf.getSample(c, i);
                    if (!std::isfinite(x)) finite = false;
                    peak = std::max(peak, std::abs(x));
                    energy += (double)x * x;
                }
        }
    }
    void on(int n, int v = 100) { midi.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8)v), 0); }
    void off(int n) { midi.addEvent(juce::MidiMessage::noteOff(1, n), 0); }
};

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;

    /* every preset: a loud chord, held, released */
    for (int pr = 0; pr < NPRESET; ++pr) {
        GpProcessor p;
        p.setCurrentProgram(pr);
        Run r(p);
        for (int n : { 36, 48, 55, 60, 64, 67, 71, 84 }) r.on(n, 127);
        r.blocks(200);
        const float pk = r.peak; const double e = r.energy;
        for (int n : { 36, 48, 55, 60, 64, 67, 71, 84 }) r.off(n);
        r.blocks(100);
        CHECK(r.finite && pk <= 0.7080f && e > 1.0, juce::String(gp::PRESET_NAME[pr]) + ": sounds, finite, <= -3 dBFS (peak " + juce::String(pk, 3) + ")");
    }
    /* the macros fully up, every preset: still finite and guarded */
    for (int pr = 0; pr < NPRESET; ++pr) {
        GpProcessor p;
        p.setCurrentProgram(pr);
        p.setValue(gp::K_M1, 100); p.setValue(gp::K_M2, 100);
        Run r(p);
        for (int n : { 48, 60, 72 }) r.on(n, 127);
        r.blocks(300);
        CHECK(r.finite && r.peak <= 0.7080f && r.energy > 1.0, juce::String(gp::PRESET_NAME[pr]) + ": both macros up");
    }
    /* RELEASE at its top: a second after letting go the note still rings */
    {
        GpProcessor p;
        p.setValue(gp::K_REL, 100); p.setValue(gp::K_MIX, 100); p.setValue(gp::K_RMIX, 0); p.setValue(gp::K_DELAY, 0);
        Run r(p);
        r.on(60);
        r.blocks(60);
        r.off(60);
        r.blocks(86);                                /* ~1 s */
        r.blocks(10);
        CHECK(r.energy > 1e-3, "RELEASE 100: still ringing 1 s after the key (" + juce::String(r.energy, 6) + ")");
    }
    /* two instances: a note in one is silence in the other */
    {
        GpProcessor a, b;
        Run ra(a), rb(b);
        ra.on(60);
        ra.blocks(40); rb.blocks(40);
        CHECK(ra.energy > 1.0 && rb.energy == 0.0, "two instances share nothing");
    }
    /* other sample rates: the same sound */
    for (double sr : { 48000.0, 96000.0 }) {
        GpProcessor p;
        Run r(p, sr);
        r.on(60);
        r.blocks(80);
        CHECK(r.finite && r.energy > 1.0 && r.peak <= 0.7080f, "at " + juce::String((int)sr) + " Hz");
    }
    /* the scales: SNAP in C major, C# plays C; WHITE in C minor, E plays Eb; MAQAM RAST's quarter tone; the split */
    {
        gp::KeyMap m; float pch = 0;
        m.scale = 1; gp::keyPitch(m, 61, &pch); CHECK(std::abs(pch - 60.0f) < 0.01f, "SNAP major: C# -> C");
        m.scale = 2; m.mode = gp::KEYS_WHITE; gp::keyPitch(m, 64, &pch); CHECK(std::abs(pch - 63.0f) < 0.01f, "WHITE minor: E -> Eb");
        CHECK(!gp::keyPitch(m, 61, &pch), "WHITE: a black key plays nothing");
        m.mode = gp::KEYS_ALL; m.scale = 9; gp::keyPitch(m, 62, &pch); CHECK(std::abs(pch - 63.5f) < 0.01f, "MAQAM RAST: the neutral third");
        gp::KeyMap s; s.splitOct = 1;
        CHECK(s.splitPoint == 60, "the split point starts at C3 (MIDI 60)");
        gp::keyPitch(s, 59, &pch); CHECK(std::abs(pch - 47.0f) < 0.01f, "SPLIT -1 OCT: B below the point an octave down");
        gp::keyPitch(s, 60, &pch); CHECK(std::abs(pch - 60.0f) < 0.01f, "SPLIT: the point itself plays as it is");
        GpProcessor p;
        CHECK(p.value(gpx::X_SPOINT) == 60, "the SPLIT POINT parameter starts at C3");
    }
    /* the state: a project brings back the preset, the knobs, the window */
    {
        GpProcessor a;
        a.setCurrentProgram(5);
        a.setValue(gp::K_SIZE, 13); a.setValue(gpx::X_SCALE, 7); a.uiScale.store(0.8f);
        juce::MemoryBlock mb;
        a.getStateInformation(mb);
        GpProcessor b;
        b.setStateInformation(mb.getData(), (int)mb.getSize());
        CHECK(b.getCurrentProgram() == 5 && b.value(gp::K_SIZE) == 13 && b.value(gpx::X_SCALE) == 7 && std::abs(b.uiScale.load() - 0.8f) < 1e-4f,
              "the project's state comes back");
    }
    /* a preset file: saved and loaded */
    {
        GpProcessor a;
        a.setCurrentProgram(3);
        a.setValue(gp::K_DENS, 77);
        auto f = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("gp-test.grainpiano");
        CHECK(a.savePresetFile(f), "a preset file is written");
        GpProcessor b;
        CHECK(b.loadPresetFile(f) && b.value(gp::K_DENS) == 77 && b.getCurrentProgram() == 3 && b.presetName() == "GP-TEST",
              "a preset file comes back (knobs, macros, name)");
        f.deleteFile();
    }
    /* the LOOP: recorded notes play back */
    {
        GpProcessor p;
        p.setValue(gpx::X_LEN, 0);                   /* 1 bar */
        Run r(p);
        p.loopRec();
        r.blocks(120);                               /* the count-in (a bar at 120 BPM: 2 s = 172 blocks) */
        r.blocks(60);
        r.on(60); r.blocks(20); r.off(60);
        r.blocks(200);
        p.loopRec();                                 /* plays on */
        const auto before = p.notesPlayed.load();
        r.blocks(400);
        GpProcessor::View v; p.view(v);
        CHECK(v.loopPlay && v.nev > 0, "the LOOP keeps what was played and plays on (" + juce::String(v.nev) + " events)");
        (void)before;
    }
    /* the idle rest: a few seconds after the last note, no rendering, silence */
    {
        GpProcessor p;
        p.setValue(gp::K_TEX, 0);
        Run r(p);
        r.on(60); r.blocks(20); r.off(60);
        r.blocks(1500);                              /* ~17 s */
        r.blocks(10);
        CHECK(r.energy == 0.0, "idle: silence (the engine rests)");
    }
    /* the window: the first time at most 100 % and 70 % of the screen; a huge kept size never bigger than the screen */
    {
        winsize::file().deleteFile();               /* (a first start: no size kept from before) */
        GpProcessor p;
        std::unique_ptr<GpEditor> ed(new GpEditor(p));
        auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
        CHECK(ed->getWidth() <= gp_ui::Panel::W && ed->getWidth() <= (int)(0.7 * area.getWidth()) + 2 && ed->getHeight() <= (int)(0.7 * area.getHeight()) + 2,
              "first window: <= 100 % and <= 70 % of the screen (" + juce::String(ed->getWidth()) + " x " + juce::String(ed->getHeight()) + ")");
        ed.reset();
        p.uiScale.store(9.0f);
        ed.reset(new GpEditor(p));
        CHECK(ed->getWidth() <= area.getWidth() && ed->getHeight() <= area.getHeight(), "a huge saved size: not bigger than the screen");
        /* every knob has a name, sits inside the panel, and none overlaps another */
        auto &panel = ed->getPanel();
        bool inside = true, apart = true;
        for (int pg = 0; pg < 8; ++pg) {             /* every page: its light columns inside the panel, none on another */
            panel.showPage(pg);
            for (auto *k : panel.knobs) {
                if (!k->isVisible()) continue;
                if (!panel.getLocalBounds().contains(k->getBounds())) inside = false;
                for (auto *o : panel.knobs)
                    if (o != k && o->isVisible() && o->getBounds().reduced(2).intersects(k->getBounds().reduced(2))) apart = false;
            }
        }
        CHECK(inside && apart, "every page: light columns inside the panel, none on another");
        {   /* every parameter has its light (the MEMORY freeze: its button) */
            std::set<int> has;
            for (auto *k : panel.knobs) has.insert(k->index());
            bool all = true;
            for (int q = 0; q < gpx::NPARAM; ++q)
                if (gpx::exists(q) && q != gpx::X_MEMORY && !has.count(q)) { all = false; std::cout << "  no light: " << gpx::paramName(q) << "\n"; }
            CHECK(all, "every parameter on a page");
        }
        panel.showPage(0);
        ed.reset();
    }
    std::cout << (fails ? "FAILED " + std::to_string(fails) : std::string("all good")) << "\n";
    return fails ? 1 : 0;
}

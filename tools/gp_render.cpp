/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
/* The panel as a picture, and the sound as a file (checking without a DAW):
 *   gp_render out.png [preset] [scale] [lit]       lit 1: a chord played, the cloud alive
 *   gp_render out.wav [preset] [seconds]           a phrase played: four chords */
#include "../src/PluginEditor.h"
#include <iostream>
#include <cmath>

static void playChord(GpProcessor &p, std::initializer_list<int> notes, int blocks, bool off)
{
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    for (int n : notes) midi.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8)96), 0);
    for (int b = 0; b < blocks; ++b) {
        buf.clear();
        if (off && b == blocks - 1) for (int n : notes) midi.addEvent(juce::MidiMessage::noteOff(1, n), 0);
        p.processBlock(buf, midi);
        midi.clear();
    }
}

int main(int argc, char **argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::String out = argc > 1 ? argv[1] : "panel.png";
    const int prog = argc > 2 ? juce::String(argv[2]).getIntValue() : 0;
    const float scale = argc > 3 ? juce::String(argv[3]).getFloatValue() : 1.0f;
    const bool lit = argc > 4 && juce::String(argv[4]).getIntValue() != 0;
    GpProcessor proc;
    proc.setCurrentProgram(prog);
    if (auto *w = std::getenv("GP_PERFORM")) {  /* "melt,scatter,infinite,rust" (0..100) */
        auto t = juce::StringArray::fromTokens(w, ",", "");
        for (int i = 0; i < 4 && i < t.size(); ++i) proc.setValue(gpx::X_W1 + i, t[i].getIntValue());
    }
    if (auto *w = std::getenv("GP_SET")) {      /* "tuning=60,body=20" (parameter ids) */
        for (auto &t : juce::StringArray::fromTokens(w, ",", ""))
            for (int i = 0; i < gpx::NPARAM; ++i)
                if (gpx::exists(i) && gpx::paramId(i) == t.upToFirstOccurrenceOf("=", false, false))
                    proc.setValue(i, t.fromFirstOccurrenceOf("=", false, false).getIntValue());
    }
    const bool pedal = std::getenv("GP_PEDAL") != nullptr;   /* the pedal as a pianist uses it: lifted at each chord */
    proc.prepareToPlay(44100.0, 512);
    if (std::getenv("GP_FULL") && out.endsWithIgnoreCase(".wav")) {
        /* full playing: single notes, a legato line, then both hands with the pedal. Prints how far the limiter takes it all down */
        struct Ev { double at; int n, v; bool on; };
        std::vector<Ev> ev; std::vector<double> up;
        auto note = [&](double at, double len, int n, int v) { ev.push_back({ at, n, v, true }); ev.push_back({ at + len, n, 0, false }); };
        const int single[4] = { 57, 64, 72, 76 }, line[8] = { 69, 72, 71, 67, 64, 67, 69, 76 };
        for (int i = 0; i < 4; ++i) note(i * 0.75, 0.3, single[i], 92);
        for (int i = 0; i < 8; ++i) note(3.4 + i * 0.4, 0.46, line[i], 88);
        const int bass[4] = { 33, 41, 36, 43 }, ch[4][4] = { { 57, 60, 64, 67 }, { 57, 60, 65, 69 }, { 55, 60, 64, 67 }, { 55, 59, 62, 69 } };
        for (int c = 0; c < 4; ++c) {
            const double t = 7.4 + 2.2 * c;
            up.push_back(t);
            note(t, 2.0, bass[c], 104); note(t, 2.0, bass[c] + 12, 100);
            for (int n : ch[c]) note(t, 2.0, n, 96);
            for (int e = 1; e < 8; ++e) note(t + e * 0.275, 0.4, ch[c][(e * 3) & 3] + 12 * (1 + (e >> 2)), 104);
        }
        const int total = (int)(scale * 44100.0f / 64.0f);
        juce::AudioBuffer<float> all(2, total * 64), buf(2, 64);
        juce::MidiBuffer midi;
        double sum = 0.0; float least = 0.0f; int over = 0, n = 0;
        for (int b = 0; b < total; ++b) {
            const double t0 = b * 64 / 44100.0, t1 = (b + 1) * 64 / 44100.0;
            for (auto u : up) { if (u >= t0 && u < t1) midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 0); if (u + 0.08 >= t0 && u + 0.08 < t1) midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0); }
            for (int on = 0; on < 2; ++on)
                for (auto &e : ev) if (e.on == (on == 1) && e.at >= t0 && e.at < t1) midi.addEvent(e.on ? juce::MidiMessage::noteOn(1, e.n, (juce::uint8)e.v) : juce::MidiMessage::noteOff(1, e.n), 0);
            buf.clear(); proc.processBlock(buf, midi); midi.clear();
            for (int c = 0; c < 2; ++c) all.copyFrom(c, b * 64, buf, c, 0, 64);
            const float db = juce::Decibels::gainToDecibels(proc.limiterGain());
            if (t0 > 7.4 && t0 < 16.2) { sum += db; least = std::min(least, db); over += db < -1.0f; ++n; }
        }
        juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile(out);
        f.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(new juce::FileOutputStream(f), 44100.0, 2, 24, {}, 0));
        if (w) w->writeFromAudioSampleBuffer(all, 0, all.getNumSamples());
        std::cout << out << ": the limiter, both hands: mean " << juce::String(sum / juce::jmax(1, n), 1) << " dB, at most " << juce::String(least, 1) << " dB, over 1 dB " << 100 * over / juce::jmax(1, n) << " % of the time\n";
        return 0;
    }
    if (out.endsWithIgnoreCase(".wav")) {
        const int total = (int)(scale * 44100.0f / 512.0f);
        juce::AudioBuffer<float> all(2, total * 512), buf(2, 512);
        juce::MidiBuffer midi;
        const int chords[4][3] = { { 48, 55, 64 }, { 45, 52, 60 }, { 41, 48, 57 }, { 43, 50, 59 } };
        for (int b = 0; b < total; ++b) {
            const int per = total / 5, c = b / juce::jmax(1, per);
            if (std::getenv("GP_PHRASE")) {     /* a played phrase: bass, chords, a tune and rests (Am9 Fmaj9 C/E G6), 76 BPM */
                struct Ev { float at, len; int n, v; };
                static const Ev ph[] = {
                    {0,3.6f,45,72},{0.02f,3.5f,60,58},{0.04f,3.5f,64,56},{0.06f,3.5f,67,60},{1,0.9f,71,78},{2,0.45f,72,74},{2.5f,1.2f,76,84},
                    {4,3.6f,41,72},{4.02f,3.5f,57,56},{4.04f,3.5f,60,56},{4.06f,3.5f,64,58},{5,0.9f,72,76},{6,0.45f,69,70},{6.5f,1.2f,67,74},
                    {8,3.6f,40,74},{8.02f,3.5f,55,58},{8.04f,3.5f,60,56},{8.06f,3.5f,64,60},{9,0.9f,67,76},{10,0.45f,71,78},{10.5f,1.2f,72,86},
                    {12,5.5f,43,70},{12.02f,5.5f,59,56},{12.04f,5.5f,62,56},{12.06f,5.5f,64,58},{13,1.8f,74,76}};
                for (auto &e : ph) {
                    const auto on = (int64_t)(e.at * 44100.0 * 60.0 / 76.0), off = (int64_t)((e.at + e.len) * 44100.0 * 60.0 / 76.0);
                    const int64_t t0 = (int64_t)b * 512;
                    if (on >= t0 && on < t0 + 512) midi.addEvent(juce::MidiMessage::noteOn(1, e.n, (juce::uint8)e.v), (int)(on - t0));
                    if (off >= t0 && off < t0 + 512) midi.addEvent(juce::MidiMessage::noteOff(1, e.n), (int)(off - t0));
                }
            } else {
            if (pedal && b % juce::jmax(1, per) == 0 && c < 5) {
                midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 0);
                if (c < 4) midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 40);
            }
            if (b % juce::jmax(1, per) == 0 && c < 4) for (int n : chords[c]) midi.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8)90), 0);
            if (b % juce::jmax(1, per) == per - 8 && c < 4) for (int n : chords[c]) midi.addEvent(juce::MidiMessage::noteOff(1, n), 0);
            }
            buf.clear();
            proc.processBlock(buf, midi);
            midi.clear();
            for (int ch = 0; ch < 2; ++ch) all.copyFrom(ch, b * 512, buf, ch, 0, 512);
        }
        juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile(out);
        f.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(new juce::FileOutputStream(f), 44100.0, 2, 16, {}, 0));
        if (w) w->writeFromAudioSampleBuffer(all, 0, all.getNumSamples());
        std::cout << "wrote " << out << "\n";
        return 0;
    }
    if (lit) playChord(proc, { 48, 55, 64, 71 }, 120, false);
    if (lit) { proc.setValue(gp::K_M1, 45); proc.setValue(gp::K_M2, 25); }
    GpEditor ed(proc);
    auto &panel = ed.getPanel();
    panel.setTransform({});
    if (auto *pg = std::getenv("GP_PAGE")) panel.showPage(juce::String(pg).getIntValue());
    for (int i = 0; i < (lit ? juce::String(std::getenv("GP_FRAMES") ? std::getenv("GP_FRAMES") : "90").getIntValue() : 60); ++i) {
        if (lit) playChord(proc, {}, 2, false);
        panel.refresh();
    }
    for (int pass = 0; pass < 3; ++pass) {
        panel.createComponentSnapshot(panel.getLocalBounds(), true, scale);
        juce::Thread::sleep(1);
    }
    if (std::getenv("GP_BENCH")) {              /* what a frame costs while it plays: the window with its strings, at this scale */
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 100; ++i) { playChord(proc, {}, 2, false); panel.refresh(); }
        const double t1 = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 100; ++i) { playChord(proc, {}, 2, false); panel.refresh(); panel.cloud.createComponentSnapshot(panel.cloud.getLocalBounds(), true, scale); }
        const double t2 = juce::Time::getMillisecondCounterHiRes();
        std::cout << "a frame: sound and step " << (t1 - t0) / 100.0 << " ms, drawn " << (t2 - t1 - (t1 - t0)) / 100.0 << " ms\n";
    }
    auto img = panel.createComponentSnapshot(panel.getLocalBounds(), true, scale);
    if (std::getenv("GP_EDITOR")) {             /* the whole window: the ? and the Ko-fi button too */
        ed.setSize(gp_ui::Panel::W, gp_ui::Panel::H);
        img = ed.createComponentSnapshot(ed.getLocalBounds(), true, scale);
    }
    juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile(out);
    f.deleteFile();
    juce::FileOutputStream os(f);
    juce::PNGImageFormat png;
    if (!png.writeImageToStream(img, os)) { std::cerr << "could not write " << out << "\n"; return 1; }
    std::cout << "wrote " << out << " (" << img.getWidth() << " x " << img.getHeight() << ")\n";
    if (std::getenv("GP_ZOOM")) {               /* every section zoomed, as the section zoom shows it */
        int i = 0;
        for (auto &s : panel.zoomSections()) {
            auto z = panel.createComponentSnapshot(s.area.expanded(8.0f).toNearestInt(), true, 2.0f);
            juce::File zf = f.getSiblingFile(f.getFileNameWithoutExtension() + "-z" + juce::String(i++) + ".png");
            zf.deleteFile();
            juce::FileOutputStream zs(zf);
            png.writeImageToStream(z, zs);
        }
        std::cout << "zoomed " << i << " sections\n";
    }
    return 0;
}

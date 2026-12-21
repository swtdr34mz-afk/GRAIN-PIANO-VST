/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
/* The panel as a picture, and the sound as a file (checking without a DAW):
 *   gp_render out.png [preset] [scale] [lit]       lit 1: a chord played, the cloud alive
 *   gp_render out.wav [preset] [seconds]           a phrase played: four chords */
#include "../src/PluginEditor.h"
#include <iostream>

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
    if (out.endsWithIgnoreCase(".wav")) {
        const int total = (int)(scale * 44100.0f / 512.0f);
        juce::AudioBuffer<float> all(2, total * 512), buf(2, 512);
        juce::MidiBuffer midi;
        const int chords[4][3] = { { 48, 55, 64 }, { 45, 52, 60 }, { 41, 48, 57 }, { 43, 50, 59 } };
        for (int b = 0; b < total; ++b) {
            const int per = total / 5, c = b / juce::jmax(1, per);
            if (pedal && b % juce::jmax(1, per) == 0 && c < 5) {
                midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 0);
                if (c < 4) midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 40);
            }
            if (b % juce::jmax(1, per) == 0 && c < 4) for (int n : chords[c]) midi.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8)90), 0);
            if (b % juce::jmax(1, per) == per - 8 && c < 4) for (int n : chords[c]) midi.addEvent(juce::MidiMessage::noteOff(1, n), 0);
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
    for (int i = 0; i < (lit ? 90 : 1); ++i) {
        if (lit) playChord(proc, {}, 2, false);
        panel.refresh();
    }
    for (int pass = 0; pass < 3; ++pass) {
        panel.createComponentSnapshot(panel.getLocalBounds(), true, scale);
        juce::Thread::sleep(1);
    }
    auto img = panel.createComponentSnapshot(panel.getLocalBounds(), true, scale);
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

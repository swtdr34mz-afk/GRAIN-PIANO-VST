#include <thread>
#include <atomic>
/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
/* GRAIN PIANO's tests, without a DAW: every preset sounds (finite, never above -3 dBFS), a long RELEASE really rings,
 * two instances share nothing, the scales and the split, the project's state, the LOOP, the idle rest, the window. */
#include <vector>
#include <complex>
#include <cstring>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#define private public   /* (the test reaches MIDI Learn's timer) */
#include "../src/SwtdMidiLearn.h"
#undef private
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
    /* no voice hangs while it fades: the four macros up, 400 quick notes with the pedal, then a second: none is still on
     * its way out, and a new note sounds at once (voices with only grains left never ended: silent until loaded again) */
    {
        GpPianoData d;
        for (int pr = 0; pr < NPRESET; ++pr) {
            auto e = std::make_unique<gp::Engine>();
            e->g_init();
            e->g_samples(d.blob.get(), d.size);
            int k[gp::NK] = {}, w[4] = { 60, 50, 70, 40 };
            for (int i = 0; i < gp::NK; ++i) k[i] = gp::PRESET_K[pr][i];
            auto p = gp::makeParams(k, pr, 90.0f, w);
            p.body = 0.5f;
            p.live = pr & 1;                    /* (both pianos) */
            e->g_params(&p);
            juce::Random q(pr);
            float buf[128];
            for (int n = 0; n < 400; ++n) {
                const int key = 30 + q.nextInt(24);
                if (n % 40 == 0) e->g_pedal((n / 40) & 1);
                e->g_note_on(key, (float)key, 0.4f + 0.5f * q.nextFloat());
                for (int b = 0; b < 60 + q.nextInt(120); ++b) e->g_render(buf, 64, 1.0f);
                if (q.nextInt(3)) e->g_note_off(key);
            }
            e->g_pedal(0);
            for (int b = 0; b < 700; ++b) e->g_render(buf, 64, 1.0f);
            int hang = 0;
            for (auto &v : e->E.v) hang += v.on && v.kill;
            CHECK(hang == 0, juce::String(gp::PRESET_NAME[pr]) + ": voices hanging in their fade: " + juce::String(hang));
        }
    }
    /* the LIVE piano: as loud as the recording on every key and touch, in tune, its end, its load */
    {
        GpPianoData d;
        auto eng = [&](int live) {
            auto e = std::make_unique<gp::Engine>();
            e->g_init(); e->g_samples(d.blob.get(), d.size);
            int k[gp::NK] = {}, w[4] = {};
            for (int i = 0; i < gp::NK; ++i) k[i] = gp::PRESET_K[0][i];
            auto p = gp::makeParams(k, 0, 90.0f, w);
            p.body = 0.5f; p.mix = 0.0f; p.dens = 0.0f; p.rmix = 0.0f; p.delay = 0.0f; p.tone = 1.0f; p.dyn = 1.0f; p.pedal = 0.0f; p.live = (uint8_t)live;
            e->g_params(&p);
            return e;
        };
        float buf[64], worst = 0.0f, sum = 0.0f; int cnt = 0;
        for (int key = 22; key < 108; key += 5)
            for (float vel : { 0.2f, 0.5f, 0.9f }) {
                double s[2] = {};
                for (int l = 0; l < 2; ++l) {
                    auto e = eng(l);
                    e->g_note_on(key, (float)key, vel);
                    for (int b = 0; b < 400; ++b) { e->g_render(buf, 32, 1.0f); for (float q : buf) s[l] += (double)q * q; }
                }
                const float db = (float)(10.0 * std::log10(s[1] / s[0]));
                if (std::getenv("GP_LEVELS")) std::cout << key << " " << vel << " " << db << "\n";
                worst = std::max(worst, std::abs(db)); sum += db; ++cnt;
            }
        CHECK(worst < 6.0f && std::abs(sum / (float)cnt) < 2.0f, "LIVE is as loud as RECORDED: " + juce::String(sum / (float)cnt, 1) + " dB, one note at most " + juce::String(worst, 1) + " dB");
        for (int l = 0; l < 2; ++l) {
            auto e = eng(l);
            e->g_pedal(1);
            for (int n = 0; n < 64; ++n) e->g_note_on(24 + n, (float)(24 + n), 0.8f);
            const auto t = juce::Time::getMillisecondCounterHiRes();
            double worstBlock = 0.0;
            for (int b = 0; b < 2756; ++b) { const auto a = juce::Time::getMillisecondCounterHiRes(); e->g_render(buf, 32, 1.0f); worstBlock = std::max(worstBlock, juce::Time::getMillisecondCounterHiRes() - a); }
            const double load = (juce::Time::getMillisecondCounterHiRes() - t) / 20.0;
            std::cout << "     " << (l ? "LIVE" : "RECORDED") << ", 64 notes under the pedal: " << load << " % of a core, the longest 32 samples " << worstBlock << " ms\n";
            e->g_pedal(0);
            for (int n = 0; n < 64; ++n) e->g_note_off(24 + n);
            for (int b = 0; b < 20000; ++b) e->g_render(buf, 32, 1.0f);
            int on = 0; float pk = 0.0f;
            for (auto &v : e->E.v) on += v.on;
            for (float q : buf) pk = std::max(pk, std::abs(q));
            CHECK(on == 0 && pk < 1e-4f, juce::String(l ? "LIVE" : "RECORDED") + ": every voice ends (" + juce::String(on) + " left, " + juce::String(pk, 6) + ")");
        }
        {   /* in tune at any pitch, between the keys too: the ground tone's cents, by its phase over a second */
            float off = 0.0f;
            for (float m : { 40.0f, 52.37f, 57.0f, 60.5f, 64.14f, 69.0f, 74.86f }) {
                auto e = eng(1);
                e->g_note_on(1, m, 0.6f);
                const double f = 440.0 * std::pow(2.0, (m - 69.0) / 12.0);
                std::complex<double> z[2] = {};
                int64_t n = 0;
                for (int b = 0; b < 1378 + 690; ++b) { e->g_render(buf, 32, 1.0f); for (int i = 0; i < 32; ++i, ++n) { const int w = n >= 13230 && n < 26460 ? 0 : n >= 26460 && n < 39690 ? 1 : -1; if (w >= 0) { const double h = 0.5 - 0.5 * std::cos(2.0 * juce::MathConstants<double>::pi * (double)(n % 13230) / 13230.0); z[w] += h * (double)buf[2 * i] * std::polar(1.0, -2.0 * juce::MathConstants<double>::pi * f * (double)n / 44100.0); } } }
                const double df = std::arg(z[1] / z[0]) / (2.0 * juce::MathConstants<double>::pi * 0.3);
                off = std::max(off, (float)std::abs(1200.0 * std::log2(1.0 + df / f)));
            }
            CHECK(off < 9.0f, "LIVE in tune, between the keys too: " + juce::String(off, 1) + " cents at most");
        }
        {   /* a project from before LIVE keeps the recording; a new one is LIVE and comes back so */
            GpProcessor a, b, c;
            juce::MemoryBlock mb, old;
            a.getStateInformation(mb);
            auto x = juce::AudioProcessor::getXmlFromBinary(mb.getData(), (int)mb.getSize());
            for (auto *q : x->getChildIterator()) if (q->getStringAttribute("id") == "grand") { x->removeChildElement(q, true); break; }
            juce::AudioProcessor::copyXmlToBinary(*x, old);
            b.setStateInformation(old.getData(), (int)old.getSize());
            c.setStateInformation(mb.getData(), (int)mb.getSize());
            CHECK(a.value(gpx::X_GRAND) == 1 && b.value(gpx::X_GRAND) == 0 && c.value(gpx::X_GRAND) == 1, "GRAND: new projects LIVE, old ones RECORDED");
        }
    }
    if (auto *zz = std::getenv("GP_LIVE")) {        /* as it is played: the audio on its own thread, the panel's clicks from here */
        const int rounds = juce::String(zz).getIntValue();
        int dead = 0, weak = 0, n = 0;
        for (int r = 0; r < rounds; ++r) {
            juce::Random rnd(1000 + r);
            GpProcessor p;
            const double rate = rnd.nextBool() ? 44100.0 : 48000.0;
            const int maxb = (const int[]){ 256, 480, 1024, 4096, 8192 }[r % 5];
            p.prepareToPlay(rate, maxb);
            std::atomic<bool> stop{ false }, probe{ false }, quietKeys{ false };
            std::atomic<float> peak{ 0.0f };
            std::atomic<int> blocks{ 0 };
            std::thread audio([&] {
                juce::Random q(r);
                juce::AudioBuffer<float> b(2, maxb);
                std::vector<int> down;
                bool ped = false;
                while (!stop) {
                    const int N = q.nextInt(4) ? maxb : 1 + q.nextInt(maxb);
                    juce::AudioBuffer<float> v(b.getArrayOfWritePointers(), 2, N);
                    juce::MidiBuffer m;
                    if (!quietKeys) {
                        for (int e = 0; e < 1 + N / 2000; ++e) if (q.nextInt(1 + 2500 / N) == 0) { const int k = 28 + q.nextInt(60); m.addEvent(juce::MidiMessage::noteOn(1, k, (juce::uint8)(30 + q.nextInt(97))), q.nextInt(N)); down.push_back(k); }
                        if ((int)down.size() > 5 || (!down.empty() && q.nextInt(6) == 0)) { m.addEvent(juce::MidiMessage::noteOff(1, down.front()), N - 1); down.erase(down.begin()); }
                        if (q.nextInt(60) == 0) { ped = !ped; m.addEvent(juce::MidiMessage::controllerEvent(1, 64, ped ? 127 : 0), 0); }
                    } else {
                        for (int k : down) m.addEvent(juce::MidiMessage::noteOff(1, k), 0);
                        down.clear();
                        if (ped) { ped = false; m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 0); }
                    }
                    if (probe.exchange(false)) { m.addEvent(juce::MidiMessage::noteOff(1, 60), 0); m.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100), N > 1 ? 1 : 0); peak = 0.0f; }
                    v.clear();
                    p.processBlock(v, m);
                    peak = std::max(peak.load(), v.getMagnitude(0, N));
                    blocks += N;
                }
            });
            auto wait = [&](double sec) { const int t = blocks + (int)(sec * rate); while (blocks < t) juce::Thread::sleep(1); };
            for (int s = 0; s < 12; ++s) {
                for (int w = 0; w < 4; ++w) if (rnd.nextBool()) { const int to = rnd.nextInt(101); for (int v = p.value(gpx::X_W1 + w); v != to; v += v < to ? 1 : -1) { p.setValue(gpx::X_W1 + w, v); if (v % 8 == 0) wait(0.01); } }
                if (rnd.nextInt(5) == 0) p.setValue(gp::K_PULSE, rnd.nextInt(gpx::maxOf(gp::K_PULSE) + 1));
                wait(0.3 + rnd.nextFloat());
                p.setCurrentProgram((p.program.load() + 1) % NPRESET);
                quietKeys = true;
                wait(rnd.nextInt(3) ? 0.1 : 5.0);
                probe = true;
                wait(0.45);
                const float a = peak;
                ++n;
                if (a < 0.02f) {
                    for (int w = 0; w < 4; ++w) p.setValue(gpx::X_W1 + w, 0);
                    wait(0.5); probe = true; wait(0.6);
                    const float c = peak;
                    c < 0.02f ? ++dead : ++weak;
                    std::cout << (c < 0.02f ? "DEAD " : "weak ") << r << "/" << s << " preset " << p.program.load() << " " << a << " then " << c << " block " << maxb << std::endl;
                }
                quietKeys = false;
            }
            stop = true;
            audio.join();
        }
        std::cout << "live: " << n << " switches, dead " << dead << ", weak " << weak << std::endl;
        return 0;
    }
    /* a preset picked while MELT, FLOW, INFINITE, GLOW are up (a YouTube report: silent until the plugin is loaded again):
     * it always sounds, whatever was turned before, played on or paused, at every rate and block */
    {
        juce::Random rnd(20261222);
        const int rounds = std::getenv("GP_FUZZ") ? juce::String(std::getenv("GP_FUZZ")).getIntValue() : 12;
        juce::String bad;
        for (int r = 0; r < rounds && bad.isEmpty(); ++r) {
            GpProcessor p;
            const double rate = (const double[]){ 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 }[rnd.nextInt(5)];
            const int block = (const int[]){ 32, 64, 128, 441, 512, 1024, 2048 }[rnd.nextInt(7)];
            p.prepareToPlay(rate, block);
            juce::AudioBuffer<float> b(2, block);
            juce::MidiBuffer m;
            juce::String log;
            auto go = [&](double sec) { float pk = 0.0f; for (int n = 0; n < (int)(sec * rate / block) + 1; ++n) { b.clear(); p.processBlock(b, m); m.clear();
                for (int c = 0; c < 2; ++c) for (int i = 0; i < block; ++i) { const float x = b.getSample(c, i); pk = std::isfinite(x) ? std::max(pk, std::abs(x)) : 1e9f; } } return pk; };
            for (int step = 0; step < 14 && bad.isEmpty(); ++step) {
                const int notes = 1 + rnd.nextInt(6), low = 30 + rnd.nextInt(45);
                for (int w = 0; w < 4; ++w) if (rnd.nextInt(3)) { const int v = rnd.nextInt(5) ? 25 + rnd.nextInt(76) : 0; p.setValue(gpx::X_W1 + w, v); log << "W" << w << "=" << v << " "; }
                if (rnd.nextInt(4) == 0) for (int w = 0; w < 4; ++w) p.setValue(gpx::X_W1 + w, 0);
                if (rnd.nextInt(3) == 0) { p.setValue(gp::K_M1, rnd.nextInt(101)); p.setValue(gp::K_M2, rnd.nextInt(101)); }
                const bool pedal = rnd.nextInt(3) == 0, holdOver = rnd.nextBool();
                if (pedal) m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
                for (int n = 0; n < notes; ++n) m.addEvent(juce::MidiMessage::noteOn(1, low + n * 4, (juce::uint8)(40 + rnd.nextInt(88))), rnd.nextInt(block));
                go(0.05 + rnd.nextFloat() * 1.2);
                if (!holdOver) for (int n = 0; n < notes; ++n) m.addEvent(juce::MidiMessage::noteOff(1, low + n * 4), 0);
                if (rnd.nextInt(3) == 0) go(rnd.nextFloat() * 6.0);
                const int pr = rnd.nextInt(NPRESET);
                p.setCurrentProgram(pr);
                log << "-> " << pr << " | ";
                if (rnd.nextBool()) go(rnd.nextFloat() * 0.5);
                if (holdOver) for (int n = 0; n < notes; ++n) m.addEvent(juce::MidiMessage::noteOff(1, low + n * 4), 0);
                if (pedal) m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 0);
                go(rnd.nextInt(3) ? 0.05 : 7.0);
                go(0.02);
                m.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100), 0);
                const float pk = go(0.4);
                m.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
                if (std::getenv("GP_FUZZ") && !(pk > 0.02f && pk < 1.0f)) {
                    for (int w = 0; w < 4; ++w) p.setValue(gpx::X_W1 + w, 0);
                    go(1.0);
                    m.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100), 0);
                    const float again = go(0.5);
                    m.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
                    p.setCurrentProgram(0); go(0.5);
                    m.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100), 0);
                    const float grand = go(0.5);
                    m.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
                    std::cout << (grand > 0.02f ? "quiet " : "DEAD  ") << r << "/" << step << " preset " << pr << " peak " << pk << " macros down " << again << " grand " << grand << " " << rate << "/" << block << "\n";
                    if (grand > 0.02f) continue;
                }
                if (!(pk > 0.02f && pk < 1.0f)) bad << "round " << r << ", step " << step << ", " << rate << "/" << block << ", peak " << pk << ": " << log;
            }
        }
        CHECK(bad.isEmpty(), "a preset picked with the PERFORM macros up always sounds (" + juce::String(rounds) + " rounds) " + bad);
        if (std::getenv("GP_FUZZ")) return fails ? 1 : 0;
    }
    /* crackle: chords ringing while something is done. A click is a jump of the slope far above its own neighbourhood */
    {
        struct Act { juce::String name; std::function<void(GpProcessor &, int k, juce::MidiBuffer &)> f; };
        /* 14 s would hide nothing a shorter run shows: 1100 blocks of 128; notes at 0 and 560, the act from 90 on */
        auto run = [](int prog, const std::vector<int> &notes, bool pedal, double rate, const Act &a, int &where) {
            GpProcessor p;
            p.setCurrentProgram(prog);
            if (prog == 7) p.setValue(gp::K_TLEV, 0);       /* (STARDUST's vinyl ticks by itself) */
            p.setValue(gpx::X_CLICK, 0);                    /* (the metronome clicks, it should) */
            if (auto *z = std::getenv("GP_KNOBS")) for (auto &t : juce::StringArray::fromTokens(z, ",", "")) p.setValue(t.upToFirstOccurrenceOf("=", false, false).getIntValue(), t.fromFirstOccurrenceOf("=", false, false).getIntValue());
            p.prepareToPlay(rate, 128);
            juce::AudioBuffer<float> b(2, 128);
            juce::MidiBuffer m;
            std::vector<double> x[2];
            std::vector<char> skip;
            for (int k = 0; k < 1100; ++k) {
                if (pedal && k == 0) m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
                if (k == 0 || k == 560) for (int n : notes) m.addEvent(juce::MidiMessage::noteOn(1, k ? n + 2 : n, (juce::uint8)75), 0);
                if (k == 540) for (int n : notes) m.addEvent(juce::MidiMessage::noteOff(1, n), 0);
                if (k >= 90 && a.f) a.f(p, k, m);
                bool struck = false;
                for (const auto e : m) struck = struck || e.getMessage().isNoteOn();
                b.clear(); p.processBlock(b, m); m.clear();
                skip.push_back(struck ? 1 : 0);
                for (int c = 0; c < 2; ++c) for (int i = 0; i < 128; ++i) x[c].push_back(b.getSample(c, i));
            }
            int n = 0;
            where = -1;
            for (auto &y : x) {
                std::vector<double> d(y.size(), 0.0), c(y.size() + 1, 0.0);
                /* the sixth difference: a piano has next to nothing up there, a jump of 0.0002 shows */
                for (size_t i = 6; i < y.size(); ++i) d[i] = std::abs(y[i] + y[i - 6] - 6.0 * (y[i - 1] + y[i - 5]) + 15.0 * (y[i - 2] + y[i - 4]) - 20.0 * y[i - 3]);
                for (size_t i = 0; i < d.size(); ++i) c[i + 1] = c[i] + d[i];
                for (size_t i = 88 * 128; i + 220 < d.size(); ++i) {
                    bool near = false;                              /* (a strike is a strike: 30 blocks after it) */
                    for (int q = 0; q < 30 && !near; ++q) near = (int)(i / 128) - q >= 0 && skip[i / 128 - (size_t)q];
                    if (near) { i += 127 - i % 128; continue; }
                    const double avg = (c[i + 221] - c[i - 220] - d[i]) / 440.0;
                    if (d[i] > 0.003 && d[i] > 9.0 * avg) {
                        ++n; if (where < 0) where = (int)(i / 128);
                        if (std::getenv("GP_CRACKLE")) { std::cout << "  " << i << " (" << (double)i / rate << " s): slope " << d[i] << ", around " << avg << " |";
                            for (int q = -8; q <= 8; ++q) std::cout << " " << juce::String(y[i + (size_t)q], 5); std::cout << "\n   d:"; for (int q = -14; q <= 14; ++q) std::cout << " " << juce::String(1e4 * d[i + (size_t)q], 1); std::cout << "\n"; }
                        i += 32;
                    }
                }
            }
            return n;
        };
        auto tri = [](int k, int len) { const double t = std::fmod((k - 90) / (double)len, 2.0); return t < 1.0 ? t : 2.0 - t; };
        auto turned = [&](int knob) { return [knob, tri](GpProcessor &p, int k, juce::MidiBuffer &) {
            const int lo = gpx::minOf(knob), hi = gpx::maxOf(knob); p.setValue(knob, lo + juce::roundToInt(tri(k, 230) * (hi - lo))); }; };
        auto thrown = [&](int knob) { return [knob](GpProcessor &p, int k, juce::MidiBuffer &) {
            if ((k - 90) % 130 == 0) p.setValue(knob, ((k - 90) / 130) & 1 ? gpx::minOf(knob) : gpx::maxOf(knob)); }; };
        std::vector<Act> acts { { "nothing", {} } };
        for (int k = 0; k < gpx::NPARAM; ++k) {
            if (!gpx::exists(k) || k == gpx::X_CLICK) continue;
            if (k != gp::K_TEX) acts.push_back({ gpx::paramName(k) + " turned", turned(k) });   /* (TEXTURE passes VINYL: that one crackles) */
            acts.push_back({ gpx::paramName(k) + " thrown", thrown(k) });
        }
        auto ev = [&](const char *n, std::function<void(GpProcessor &, int, juce::MidiBuffer &)> f) { acts.push_back({ n, std::move(f) }); };
        ev("the four PERFORM macros at once", [tri](GpProcessor &p, int k, juce::MidiBuffer &) { for (int i = 0; i < 4; ++i) p.setValue(gpx::X_W1 + i, juce::roundToInt(100 * tri(k + 40 * i, 90 + 37 * i))); });
        ev("INFINITE full and every knob of SPACE", [tri](GpProcessor &p, int k, juce::MidiBuffer &) { p.setValue(gpx::X_W3, 100);
            for (int q : { gp::K_RSIZE, gp::K_RMIX, gp::K_DELAY, gp::K_REV, gp::K_HAMT }) p.setValue(q, juce::roundToInt(100 * tri(k + 17 * q, 60 + 3 * q))); });
        ev("presets switched", [](GpProcessor &p, int k, juce::MidiBuffer &) { if (k % 100 == 0) p.setCurrentProgram((p.program.load() + 1 == 7 ? 0 : p.program.load() + 1) % 7); });
        ev("pedal up and down", [](GpProcessor &, int k, juce::MidiBuffer &m) { if (k % 60 == 0) m.addEvent(juce::MidiMessage::controllerEvent(1, 64, (k / 60) & 1 ? 0 : 127), 40); });
        ev("half pedal, sliding", [tri](GpProcessor &, int k, juce::MidiBuffer &m) { m.addEvent(juce::MidiMessage::controllerEvent(1, 64, juce::roundToInt(127 * tri(k, 70))), 0); });
        ev("pressure", [tri](GpProcessor &p, int k, juce::MidiBuffer &m) { if (k == 90) p.setValue(gp::K_PAMT, 100); if (k % 220 == 90) p.setValue(gp::K_PRESS, (k / 220) % 5); m.addEvent(juce::MidiMessage::channelPressureChange(1, juce::roundToInt(127 * tri(k, 50))), 0); });
        ev("pitch bend, controllers", [tri](GpProcessor &, int k, juce::MidiBuffer &m) { m.addEvent(juce::MidiMessage::pitchWheel(1, juce::roundToInt(16383 * tri(k, 80))), 0); m.addEvent(juce::MidiMessage::controllerEvent(1, 1, juce::roundToInt(127 * tri(k, 60))), 0); });
        ev("PANIC", [](GpProcessor &p, int k, juce::MidiBuffer &) { if (k == 300) p.panic(); });
        ev("all notes off", [](GpProcessor &, int k, juce::MidiBuffer &m) { if (k == 300) m.addEvent(juce::MidiMessage::allNotesOff(1), 0); });
        ev("70 keys over the pedal then silence", [](GpProcessor &, int k, juce::MidiBuffer &m) { if (k == 90) m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
            if (k >= 100 && k < 240 && k % 2 == 0) { const int n = 28 + ((k - 100) / 2 * 37) % 70; m.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8)70), 0); m.addEvent(juce::MidiMessage::noteOff(1, n), 100); } });
        ev("LOOP recorded, played, cleared", [](GpProcessor &p, int k, juce::MidiBuffer &) { if (k == 100 || k == 420) p.loopRec(); if (k == 700) p.loopPlay(); if (k == 900) p.loopClear(); });
        ev("DRY BASS on and off", [](GpProcessor &p, int k, juce::MidiBuffer &) { if (k % 120 == 0) p.setValue(gpx::X_LOW, (k / 120) % 3); });

        if (auto *q = std::getenv("GP_CRACKLE")) {     /* one of them: "preset many rate name" */
            auto t = juce::StringArray::fromTokens(q, ",", "");
            int wh = 0;
            for (auto &a : acts) if (a.name == t[3])
                std::cout << a.name << ": " << run(t[0].getIntValue(), t[1].getIntValue() ? std::vector<int>{ 28, 33, 36, 40, 43, 45, 48, 52, 55, 57, 60, 64, 67, 69, 72, 76, 79, 81, 84, 88 } : std::vector<int>{ 45, 57, 60, 64, 69 },
                                                  t[1].getIntValue() != 0, t[2].getDoubleValue(), a, wh) << " at block " << wh << "\n";
            return 0;
        }
        const bool all = std::getenv("GP_STRESS") != nullptr;          /* everything: a quarter of an hour; else a cross-section */
        const int part = all ? juce::String(std::getenv("GP_STRESS")).getIntValue() : 0;
        const std::vector<int> five { 45, 57, 60, 64, 69 };
        const std::vector<int> twenty { 28, 33, 36, 40, 43, 45, 48, 52, 55, 57, 60, 64, 67, 69, 72, 76, 79, 81, 84, 88 };
        juce::String bad;
        int runs = 0, w = 0;
        for (int pr = 0; pr < NPRESET; ++pr) {
            for (size_t a = 0; a < acts.size(); ++a) {
                if (all ? (pr % 2 != part % 2) : ((int)a + pr) % NPRESET != 0) continue;
                if (pr == 7 && (acts[a].name.startsWith("Level") || acts[a].name.startsWith("Texture level"))) continue;
                for (int many = 0; many < 2; ++many) {
                    if (!all && many != (int)((a / 3 + (size_t)pr) & 1u)) continue;
                    const double rate = (a + (size_t)pr) % 5 == 0 ? 96000.0 : (a + (size_t)pr) % 2 ? 48000.0 : 44100.0;
                    int wh = -1;
                    const int n = run(pr, many ? twenty : five, many != 0, rate, acts[a], wh);
                    ++runs;
                    if (n > 0) { ++w; bad << "\n      " << gp::PRESET_NAME[pr] << (many ? ", 20 notes: " : ", 5 notes: ") << acts[a].name << ": " << n << " (block " << wh << ", " << juce::roundToInt(rate) << ")"; }
                }
            }
        }
        CHECK(w == 0, "crackle: " + juce::String(runs) + " runs, 5 and 20 notes, every knob turned and thrown, everything pressed: " + juce::String(w) + " with a click" + bad);
        if (all) { std::cout << (fails ? "FAILED" : "all good") << "\n"; return fails ? 1 : 0; }
    }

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
    /* the piano: all 30 notes x 4 layers, stereo, decoded and taken by the engine */
    {
        GpPianoData d;
        uint32_t n = 0;
        if (d.size >= 16) std::memcpy(&n, d.blob.get() + 4, 4);
        auto e = std::make_unique<gp::Engine>();   /* (on the heap: it is big) */
        e->g_init();
        CHECK(n == 152 && d.size > 100000000u && e->g_samples(d.blob.get(), d.size) == 1,
              "the piano: " + juce::String((int)n) + " samples (120 notes, 32 sounds), " + juce::String((int)(d.size >> 20)) + " MB, taken");
    }
    /* the HALO in the SCALE: C minor, a major third over C, D and Eb lands on the scale's third */
    {
        auto e = std::make_unique<gp::Engine>();
        e->g_init();
        const auto &sc = gp::SCALES[2];     /* MINOR */
        e->E.p.sn = (uint8_t)sc.n; e->E.p.sper = sc.period; e->E.p.sbase = 60.0f;
        for (int i = 0; i < sc.n; ++i) e->E.p.sc[i] = sc.c[i];
        const float a1 = e->snap_iv(60.0f, 4.0f), a2 = e->snap_iv(62.0f, 4.0f), a3 = e->snap_iv(63.0f, 4.0f),
                    a4 = e->snap_iv(67.0f, 11.0f), a5 = e->snap_iv(60.0f, 12.0f);
        CHECK(std::abs(a1 - 3) < 0.01f && std::abs(a2 - 3) < 0.01f && std::abs(a3 - 4) < 0.01f && std::abs(a4 - 10) < 0.01f &&
                  std::abs(a5 - 12) < 0.01f,
              "HALO in C minor: +" + juce::String(a1) + " +" + juce::String(a2) + " +" + juce::String(a3) + " +" + juce::String(a4) + " +" + juce::String(a5));
    }
    /* no key given: the HALO lands on the chord being held (A minor: over A a minor third, not C#) */
    {
        auto e = std::make_unique<gp::Engine>();
        e->g_init();
        e->E.p.sn = 12; e->E.p.sper = 1200.0f; e->E.p.sbase = 60.0f;
        const float ch[3] = { 57.0f, 60.0f, 64.0f };
        for (int i = 0; i < 3; ++i) { e->E.v[i].on = 1; e->E.v[i].held = 1; e->E.v[i].m = ch[i]; }
        const float a1 = e->snap_iv(57.0f, 4.0f), a2 = e->snap_iv(60.0f, 4.0f), a3 = e->snap_iv(57.0f, 12.0f);
        for (int i = 0; i < 3; ++i) e->E.v[i].on = 0;
        e->E.v[0].on = 1; e->E.v[0].held = 1; e->E.v[0].m = 50.0f;
        const float a4 = e->snap_iv(50.0f, 4.0f);   /* one note alone: its fifth or octave, never a third */
        CHECK(std::abs(a1 - 3) < 0.01f && std::abs(a2 - 4) < 0.01f && std::abs(a3 - 12) < 0.01f && (std::abs(a4 - 7) < 0.01f || std::abs(a4 - 12) < 0.01f || std::abs(a4 - 5) < 0.01f),
              "HALO on the held chord (A minor): +" + juce::String(a1) + " +" + juce::String(a2) + " +" + juce::String(a3) + ", one note: +" + juce::String(a4));
    }
    /* PERFORM: all four up, every preset: finite and guarded; each alone changes the sound a lot */
    for (int pr = 0; pr < NPRESET; ++pr) {
        GpProcessor p;
        p.setCurrentProgram(pr);
        for (int w = gpx::X_W1; w <= gpx::X_W4; ++w) p.setValue(w, 100);
        Run r(p);
        for (int n : { 48, 60, 72 }) r.on(n, 127);
        r.blocks(300);
        CHECK(r.finite && r.peak <= 0.7080f && r.energy > 1.0, juce::String(gp::PRESET_NAME[pr]) + ": PERFORM all up");
    }
    for (int w = 0; w < gp::NWORLD; ++w) {
        auto render = [&](int v) {
            GpProcessor p;
            p.setCurrentProgram(0);
            p.setValue(gpx::X_W1 + w, v);
            p.prepareToPlay(44100.0, 512);
            juce::AudioBuffer<float> b(2, 512);
            juce::MidiBuffer m;
            std::vector<float> out;
            m.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100), 0);
            m.addEvent(juce::MidiMessage::noteOn(1, 67, (juce::uint8)100), 0);
            for (int k = 0; k < 250; ++k) {
                b.clear(); p.processBlock(b, m); m.clear();
                for (int i = 0; i < 512; ++i) out.push_back(b.getSample(0, i) + b.getSample(1, i));
            }
            return out;
        };
        const auto a0 = render(0), a1 = render(100);
        auto spec = [](const std::vector<float> &x, double &lo, double &hi, double &all) {   /* loudness, highs, steadiness */
            lo = hi = all = 0.0;
            for (size_t i = 1; i < x.size(); ++i) { all += (double)x[i] * x[i]; hi += (double)(x[i] - x[i - 1]) * (x[i] - x[i - 1]); }
            lo = all > 0 ? hi / all : 0.0;
        };
        double b0, h0, e0, b1, h1, e1;
        spec(a0, b0, h0, e0); spec(a1, b1, h1, e1);
        double d = 0.0;
        for (size_t i = 0; i < a0.size(); ++i) d += (double)(a1[i] - a0[i]) * (a1[i] - a0[i]);
        const double rel = d / std::max(1e-9, e0);
        CHECK(rel > 0.35, juce::String(gp::WORLD[w].name) + ": up, a different world (change " + juce::String(rel, 2) +
                              ", brightness " + juce::String(b0, 3) + " -> " + juce::String(b1, 3) + ")");
    }
    /* INSTRUMENT: each knob changes the piano; all at 0 and all at 100 on every preset stay finite and guarded */
    {
        auto render = [&](int prog, std::initializer_list<std::pair<int, int>> set, bool pedal) {
            GpProcessor p;
            p.setCurrentProgram(prog);
            for (auto &kv : set) p.setValue(kv.first, kv.second);
            p.prepareToPlay(44100.0, 512);
            juce::AudioBuffer<float> b(2, 512);
            juce::MidiBuffer m;
            std::vector<float> out;
            if (pedal) m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
            for (int n : { 48, 55, 64 }) m.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8)90), 1);
            bool fin = true;
            for (int k = 0; k < 260; ++k) {
                if (k == 60) for (int n : { 48, 55, 64 }) m.addEvent(juce::MidiMessage::noteOff(1, n), 0);
                if (k == 200 && pedal) m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 0);
                b.clear(); p.processBlock(b, m); m.clear();
                for (int i = 0; i < 512; ++i) {
                    const float l = b.getSample(0, i), r = b.getSample(1, i);
                    if (!std::isfinite(l) || !std::isfinite(r) || std::abs(l) > 0.708f || std::abs(r) > 0.708f) fin = false;
                    out.push_back(l); out.push_back(r);
                }
            }
            return std::make_pair(out, fin);
        };
        auto diff = [](const std::vector<float> &a, const std::vector<float> &b) {
            double d = 0.0, e = 0.0;
            for (size_t i = 0; i < a.size(); ++i) { d += (double)(a[i] - b[i]) * (a[i] - b[i]); e += (double)a[i] * a[i]; }
            return d / std::max(1e-9, e);
        };
        const auto base = render(0, {}, true);
        const int ks[6] = { gpx::X_TUNE, gpx::X_BODY, gpx::X_STRINGS, gpx::X_HAMMER, gpx::X_RESON, gpx::X_CHAR };
        for (int k : ks) {
            const auto up = render(0, { { k, 100 } }, true), zero = render(0, { { k, 0 } }, true);
            const double d = std::max(diff(base.first, up.first), diff(base.first, zero.first));
            CHECK(up.second && zero.second && d > 0.02, gpx::paramName(k) + ": changes the piano (" + juce::String(d, 3) + "), finite, guarded");
        }
        for (int pr = 0; pr < NPRESET; ++pr) {
            const auto hi = render(pr, { { gpx::X_TUNE, 100 }, { gpx::X_BODY, 100 }, { gpx::X_STRINGS, 100 }, { gpx::X_HAMMER, 100 }, { gpx::X_RESON, 100 }, { gpx::X_CHAR, 100 } }, true);
            const auto lo = render(pr, { { gpx::X_TUNE, 0 }, { gpx::X_BODY, 0 }, { gpx::X_STRINGS, 0 }, { gpx::X_HAMMER, 0 }, { gpx::X_RESON, 0 }, { gpx::X_CHAR, 0 } }, false);
            CHECK(hi.second && lo.second, juce::String(gp::PRESET_NAME[pr]) + ": INSTRUMENT all up / all down: finite, guarded");
        }
        /* RESONANCE with the pedal: after the keys, the strings still ring (more than without) */
        {
            const auto r0 = render(0, { { gpx::X_RESON, 0 }, { gp::K_MIX, 0 }, { gp::K_RMIX, 0 }, { gp::K_DELAY, 0 } }, true);
            const auto r1 = render(0, { { gpx::X_RESON, 100 }, { gp::K_MIX, 0 }, { gp::K_RMIX, 0 }, { gp::K_DELAY, 0 } }, true);
            double e0 = 0.0, e1 = 0.0;
            for (size_t i = 120 * 1024; i < 190 * 1024; ++i) { e0 += (double)r0.first[i] * r0.first[i]; e1 += (double)r1.first[i] * r1.first[i]; }
            CHECK(e1 > e0 * 1.15, "RESONANCE 100 with the pedal: the strings ring along (" + juce::String(e1 / std::max(1e-9, e0), 2) + "x)");
        }
    }
    /* two hands, fast (the preset as it starts): a bass line in 8ths, 5-note chords in 16ths at 90 BPM; no clicks.
     * A click: a jump in the signal's slope far above what the music around it has */
    {
        auto clicks = [](bool fast) {
            GpProcessor p;
            p.setCurrentProgram(0);
            p.prepareToPlay(44100.0, 256);
            juce::AudioBuffer<float> b(2, 256);
            juce::MidiBuffer m;
            std::vector<float> x;
            const double s16 = 44100.0 * 60.0 / 90.0 / 4.0;
            const int bass[8] = { 36, 43, 48, 43, 41, 48, 53, 48 };
            const int ch[4][5] = { { 60, 64, 67, 71, 74 }, { 57, 60, 64, 67, 72 }, { 53, 57, 60, 64, 69 }, { 55, 59, 62, 65, 67 } };
            int64_t t = 0;
            for (int blk = 0; blk < 2000; ++blk) {
                for (int i = 0; i < 256; ++i, ++t) {
                    const int st = (int)((double)t / s16), ph = (int)std::fmod((double)t, s16);
                    if (st >= 140) continue;
                    if (ph == 0) {
                        const int c = (st / 16) % 4;
                        if (fast || st % 2 == 0) for (int n : ch[c]) m.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8)(80 + (st % 3) * 15)), i);
                        if (st % 2 == 0) m.addEvent(juce::MidiMessage::noteOn(1, bass[(st / 2) % 8], (juce::uint8)100), i);
                    }
                    if (ph == (int)(s16 * 0.8)) {
                        const int c = (st / 16) % 4;
                        for (int n : ch[c]) m.addEvent(juce::MidiMessage::noteOff(1, n), i);
                        if (st % 2 == 1) m.addEvent(juce::MidiMessage::noteOff(1, bass[(st / 2) % 8]), i);
                    }
                }
                b.clear(); p.processBlock(b, m); m.clear();
                for (int i = 0; i < 256; ++i) x.push_back(b.getSample(0, i));
            }
            /* the second difference against its own neighbourhood (5 ms) */
            double worst = 0.0;
            std::vector<double> d2(x.size(), 0.0);
            for (size_t i = 2; i < x.size(); ++i) d2[i] = std::abs((double)x[i] - 2.0 * x[i - 1] + x[i - 2]);
            for (size_t i = 220; i + 220 < d2.size(); i += 1) {
                if (d2[i] < 0.01) continue;
                double s = 0.0;
                for (size_t k = i - 220; k < i + 220; ++k) s += d2[k];
                const double avg = (s - d2[i]) / 439.0;
                worst = std::max(worst, d2[i] / std::max(1e-5, avg));
            }
            return worst;
        };
        const double w8 = clicks(false), w16 = clicks(true);
        CHECK(w8 < 12.0 && w16 < 12.0, "two hands, chords in 8ths and 16ths at 90: no clicks (worst " + juce::String(w8, 1) + ", " + juce::String(w16, 1) + ")");
    }
    /* MIDI Learn: every parameter (PERFORM, INSTRUMENT ... too) takes a controller and follows it */
    {
        GpProcessor p;
        p.prepareToPlay(44100.0, 512);
        juce::AudioBuffer<float> b(2, 512);
        int bad = 0;
        juce::String badNames;
        for (int k = 0; k < gpx::NPARAM; ++k) {
            if (!gpx::exists(k) || gpx::isList(k)) continue;   /* (list parameters snap to their steps) */
            auto *prm = p.param(k);
            p.midiLearn.learn(prm->getParameterIndex());
            juce::MidiBuffer m;
            const float want = prm->getValue() > 0.5f ? 0.1f : 0.9f;
            m.addEvent(juce::MidiMessage::controllerEvent(1, 21, (int)(want * 127.0f)), 0);
            p.processBlock(b, m);
            p.midiLearn.timerCallback();
            if (std::abs(prm->getValue() - (float)(int)(want * 127.0f) / 127.0f) > 0.02f) { ++bad; badNames << prm->getName(40) << " "; }
            p.midiLearn.forget(prm->getParameterIndex());
        }
        CHECK(bad == 0, "MIDI Learn on every parameter" + (bad ? ": not " + badNames : juce::String()));
    }
    /* the grains that listen: each alone and all at once under fast two-hand playing: every grain on a note of the
     * chord held (LIQUID: from one played note to another), all finite, no clicks, silence in the end; at 0 no grain */
    {
        auto run = [&](int which, float amt) {
            struct R { int grains = 0, off = 0; double worst = 0.0, late = 0.0, peak = 0.0; bool fin = true; } r;
            auto e = std::make_unique<gp::Engine>();
            GpPianoData d;
            e->g_init();
            e->g_samples(d.blob.get(), d.size);
            int k[gp::NK] = {};
            for (int i = 0; i < gp::NK; ++i) k[i] = gp::PRESET_K[0][i];
            auto p = gp::makeParams(k, 0, 90.0f);
            p.body = 0.5f; p.mix = 0.0f; p.rmix = 0.0f; p.delay = 0.0f;
            for (int i = 0; i < NXF; ++i) p.xf[i] = which < 0 || which == i ? amt : 0.0f;
            e->g_params(&p);
            const int ch[4][5] = { { 60, 63, 67, 70, 74 }, { 56, 60, 63, 67, 72 }, { 53, 56, 60, 63, 68 }, { 55, 58, 62, 65, 67 } };
            const int bs[4] = { 36, 44, 41, 43 };
            std::vector<float> x;
            float buf[2 * 64];
            const int s16 = 7350;
            for (int t = 0; t < 44100 * 24; t += 64) {
                const int st = t / s16, c = (st / 16) % 4;
                const bool playing = st < 64;
                if (playing && t % s16 < 64) {
                    if (st % 16 == 0) { for (int n : ch[(c + 3) % 4]) e->g_note_off(n); e->g_note_off(bs[(c + 3) % 4]); }
                    if (st % 4 == 0) e->g_note_on(bs[c], (float)bs[c], 0.8f);
                    if (st % 2 == 0) for (int n : ch[c]) e->g_note_on(n, (float)n, 0.7f);
                }
                if (st == 64 && t % s16 < 64) { for (auto &q : ch) for (int n : q) e->g_note_off(n); for (int n : bs) e->g_note_off(n); }
                std::vector<char> was(72);
                for (int i = 0; i < 72; ++i) was[(size_t)i] = e->X.g[i].on && e->X.g[i].ph > 0.004f;
                e->g_render(buf, 64, 1.0f);
                for (int i = 0; i < 72; ++i) {
                    const auto &g = e->X.g[i];
                    if (!g.on || was[(size_t)i] || g.ph > 0.004f) continue;
                    ++r.grains;
                    if (std::abs(g.st0 - g.st1) > 1e-6f) continue;          /* (LIQUID: a slide) */
                    /* which pitch: the reader's rate against each sample's root */
                    bool ok = false;
                    for (int q = 0; q < e->X.npc && !ok; ++q)
                        for (int s = 0; s < e->smp_n && !ok; ++s) {
                            if (e->smp_e[s].kind || e->smp_pcm + 2u * e->smp_e[s].off != g.d.d) continue;
                            const float m = (float)e->smp_e[s].root + 12.0f * std::log2(g.st0 / e->smp_ratio);
                            const float dd = std::fmod(m - e->X.pc[q] + 120.0f, 12.0f);
                            ok = dd < 0.05f || dd > 11.95f;
                        }
                    if (!ok) ++r.off;
                }
                for (int i = 0; i < 64; ++i) {
                    if (!std::isfinite(buf[2 * i]) || !std::isfinite(buf[2 * i + 1])) r.fin = false;
                    x.push_back(buf[2 * i]);
                    r.peak = std::max(r.peak, (double)std::abs(buf[2 * i]));
                }
            }
            std::vector<double> d2(x.size(), 0.0);
            for (size_t i = 2; i < x.size(); ++i) d2[i] = std::abs((double)x[i] - 2.0 * x[i - 1] + x[i - 2]);
            for (size_t i = 220; i + 220 < d2.size(); ++i) {
                if (d2[i] < 0.02 * r.peak) continue;
                double s = 0.0;
                for (size_t q = i - 220; q < i + 220; ++q) s += d2[q];
                r.worst = std::max(r.worst, d2[i] / std::max(1e-5, (s - d2[i]) / 439.0));
            }
            for (size_t i = x.size() - 22050; i < x.size(); ++i) r.late = std::max(r.late, (double)std::abs(x[i]));
            return r;
        };
        const char *nm[5] = { "PRISM", "LIQUID", "GHOSTS", "MIRROR", "AFTERGLOW" };
        const auto none = run(-1, 0.0f);
        CHECK(none.grains == 0, "the listening grains at 0: none");
        for (int w = -1; w < 5; ++w) {
            const auto r = run(w, 1.0f);
            CHECK(r.fin && r.grains > 10 && r.off == 0 && r.worst < std::max(12.0, none.worst * 1.15),
                  juce::String(w < 0 ? "all five" : nm[w]) + ": " + juce::String(r.grains) + " grains, " + juce::String(r.off) + " off the chord, click "
                      + juce::String(r.worst, 1) + " (piano alone " + juce::String(none.worst, 1) + "), peak " + juce::String(r.peak, 2) + " (" + juce::String(none.peak, 2)
                      + "), end " + juce::String(r.late, 4));
        }
    }
    /* 64 voices: the pedal down, a deep note, then 100 notes over it: the bass and the last ones are still there, and
     * what gave way was quiet; half a pedal rings shorter than a whole one, longer than none; the pedal caught in time */
    {
        GpPianoData d;
        auto eng = [&] {
            auto e = std::make_unique<gp::Engine>();
            e->g_init();
            e->g_samples(d.blob.get(), d.size);
            int k[gp::NK] = {};
            for (int i = 0; i < gp::NK; ++i) k[i] = gp::PRESET_K[0][i];
            auto p = gp::makeParams(k, 0, 90.0f);
            p.body = 0.5f; p.mix = 0.0f; p.rmix = 0.0f; p.delay = 0.0f; p.pedal = 0.0f;
            e->g_params(&p);
            return e;
        };
        auto sounds = [](gp::Engine &e, int n) { for (auto &v : e.E.v) if (v.on && !v.kill && v.note == n && v.dry_on) return true; return false; };
        float buf[128];
        auto e = eng();
        e->g_pedal(1);
        e->g_note_on(28, 28.0f, 0.8f);
        int most = 0;
        float lost = 0.0f;
        for (int i = 0; i < 80; ++i) {
            const int n = 29 + (i * 37) % 80;
            float before[128] = {};
            for (auto &v : e->E.v) if (v.on && !v.kill) before[v.note & 127] = e->voice_loud(&v);
            e->g_note_on(n, (float)n, 0.6f);
            for (int b = 0; b < 40; ++b) e->g_render(buf, 64, 1.0f);
            int on = 0;
            for (auto &v : e->E.v) on += v.on != 0;
            most = std::max(most, on);
            for (int q = 0; q < 128; ++q) if (q != n && before[q] > 0.0f && !sounds(*e, q)) lost = std::max(lost, before[q]);
        }
        float loud = 0.0f;
        for (auto &v : e->E.v) if (v.on && !v.kill) loud = std::max(loud, e->voice_loud(&v));
        CHECK(most == 64 && sounds(*e, 28) && lost < 0.25f * loud, "64 voices under the pedal (" + juce::String(most) + "), the bass stays, the loudest note lost "
              + juce::String(lost / loud, 3) + " of the loudest");
        for (int cap : {1, 4, 9}) {     /* VOICE LIMIT: turned down under the pedal, then never more than that (LOW SPLIT: its bass and one more) */
            for (int low = 0; low < 2; ++low) {
                auto x = eng();
                int k[gp::NK] = {};
                for (int i = 0; i < gp::NK; ++i) k[i] = gp::PRESET_K[0][i];
                auto p = gp::makeParams(k, 0, 90.0f);
                p.body = 0.5f; p.mix = 0.5f; p.pedal = 0.0f;
                p.low = low ? LOW_BASS : LOW_OFF; p.lowpt = 48;
                x->g_params(&p);
                x->g_pedal(1);
                auto count = [&] { int n = 0; for (auto &v : x->E.v) n += v.on != 0; return n; };
                for (int i = 0; i < 40; ++i) { x->g_note_on(36 + i, (float)(36 + i), 0.6f); for (int b = 0; b < 8; ++b) x->g_render(buf, 64, 1.0f); }
                const int before = count();
                p.vmax = (uint8_t)cap;
                x->g_params(&p);
                for (int b = 0; b < 60; ++b) x->g_render(buf, 64, 1.0f);
                const int after = count(), least = low ? 2 : 1;
                int top = 0;
                double en = 0.0;
                for (int i = 0; i < 60; ++i) {
                    const int n = 40 + (i * 7) % 48;
                    x->g_note_on(n, (float)n, 0.6f);
                    for (int b = 0; b < 30; ++b) { x->g_render(buf, 64, 1.0f); for (float s : buf) en += (double)s * s; }
                    top = std::max(top, count());
                }
                CHECK(before > 20 && after <= std::max(cap, least) && top <= std::max(cap, least) && en > 0.5,
                      "VOICE LIMIT " + juce::String(cap) + (low ? ", LOW SPLIT" : "") + ": " + juce::String(before) + " voices, then " + juce::String(after) + ", at most " + juce::String(top) + ", still heard");
            }
        }
        auto ring = [&](float pos, bool late) {     /* a note let go: what is left half a second later */
            auto x = eng();
            x->g_note_on(48, 48.0f, 0.8f);
            for (int b = 0; b < 200; ++b) x->g_render(buf, 64, 1.0f);
            if (!late) x->g_pedal_pos(pos);
            x->g_note_off(48);
            for (int b = 0; b < 40; ++b) x->g_render(buf, 64, 1.0f);
            if (late) x->g_pedal_pos(pos);
            double s = 0.0;
            for (int b = 0; b < 700; ++b) { x->g_render(buf, 64, 1.0f); if (b > 600) for (float q : buf) s += (double)q * q; }
            return s;
        };
        const double r0 = ring(0.0f, false), rh = ring(0.45f, false), r1 = ring(1.0f, false), rc = ring(1.0f, true);
        CHECK(r0 < rh * 0.5 && rh < r1 * 0.5 && rc > r0 * 4.0 && rc < r1, "the pedal: none < half < whole; pressed just after the key, it catches the note");
    }
    /* PANIC: a loud held chord on every preset, all effects long: silent within 60 ms, no click, stays silent, plays again;
     * without PANIC every preset is quiet 9 s after the keys, the rain and the sea too */
    for (int pr = 0; pr < NPRESET; ++pr) {
        GpProcessor p;
        p.setCurrentProgram(pr);
        p.prepareToPlay(44100.0, 256);
        juce::AudioBuffer<float> b(2, 256);
        juce::MidiBuffer m;
        float pk = 0.0f, last = 0.0f, jump = 0.0f;
        auto go = [&](int n) { pk = 0.0f; for (int k = 0; k < n; ++k) { b.clear(); p.processBlock(b, m); m.clear();
            for (int i = 0; i < 256; ++i) { const float x = b.getSample(0, i); pk = std::max(pk, std::abs(x)); jump = std::max(jump, std::abs(x - last)); last = x; } } return pk; };
        auto chord = [&](bool on) { for (int n : { 40, 52, 59, 64 }) m.addEvent(on ? juce::MidiMessage::noteOn(1, n, (juce::uint8)100) : juce::MidiMessage::noteOff(1, n), 0); };
        m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
        chord(true);
        go(340);
        const float before = jump;
        jump = 0.0f;
        if (pr & 1) m.addEvent(juce::MidiMessage::controllerEvent(1, 120, 0), 0); else p.panic();
        go(10);
        const float j = jump, quiet = go(400);
        chord(true);
        const float again = go(100);
        m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 0);
        chord(false);
        const float loud = go(20);
        go(1530);
        const float tail = go(20);
        CHECK(quiet < 1e-4f && again > 0.05f && j <= before * 1.05f && tail < 0.012f * std::max(loud, again),
              juce::String(gp::PRESET_NAME[pr]) + ": PANIC silent (" + juce::String(quiet, 6) + "), plays again (" + juce::String(again, 2) + "); 9 s after the keys "
                  + juce::String(juce::Decibels::gainToDecibels(tail / std::max(loud, again)), 0) + " dB");
    }
    /* LOW SPLIT: starts at C2, off; below it one note at a time, the pedal too, above it chords; the dry bass sends no grains */
    {
        GpProcessor d;
        CHECK(d.value(gpx::X_LPOINT) == 48 && d.value(gpx::X_LOW) == 0 && gpx::valueText(gpx::X_LPOINT, 48) == "C2", "LOW SPLIT: off, its point starts at C2");
        GpPianoData pd;
        for (int mode : { (int)LOW_BASS, (int)LOW_DRY }) {
            auto e = std::make_unique<gp::Engine>();
            e->g_init();
            e->g_samples(pd.blob.get(), pd.size);
            int k[gp::NK] = {};
            for (int i = 0; i < gp::NK; ++i) k[i] = gp::PRESET_K[2][i];
            auto p = gp::makeParams(k, 2, 90.0f);
            p.body = 0.5f; p.low = (uint8_t)mode; p.lowpt = 48; p.lowg = 1.0f;
            e->g_params(&p);
            float buf[128];
            e->g_pedal(1);
            for (int n : { 36, 40, 43, 47 }) { e->g_note_on(n, (float)n, 0.8f); for (int b = 0; b < 200; ++b) e->g_render(buf, 64, 1.0f); }
            int lows = 0, highs = 0, ng = 0, which = 0;
            for (auto &v : e->E.v) if (v.on && !v.kill) { ++lows; which = v.note; ng += v.ng; }
            for (int n : { 48, 60, 64, 67 }) e->g_note_on(n, (float)n, 0.8f);
            for (int b = 0; b < 200; ++b) e->g_render(buf, 64, 1.0f);
            for (auto &v : e->E.v) if (v.on && !v.kill && v.note >= 48) ++highs;
            CHECK(lows == 1 && which == 47 && highs == 4 && (ng > 0) == (mode == LOW_BASS),
                  juce::String(mode == LOW_DRY ? "DRY BASS" : "BASS") + ": " + juce::String(lows) + " bass note, " + juce::String(highs) + " above, grains " + juce::String(ng));
        }
    }
    /* the limiter: ten notes as hard as they go, VOLUME up: never above -3 dBFS, and no flattened peaks */
    {
        GpProcessor p;
        p.setValue(gpx::X_VOLUME, 100);
        p.prepareToPlay(48000.0, 480);
        juce::AudioBuffer<float> b(2, 480);
        juce::MidiBuffer m;
        double pk = 0.0; int flat = 0, run = 0; float last = 0.0f;
        for (int k = 0; k < 400; ++k) {
            if (k % 80 == 0) for (int n : { 33, 45, 52, 57, 60, 64, 69, 72, 76, 81 }) m.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8)127), 0);
            b.clear(); p.processBlock(b, m); m.clear();
            for (int i = 0; i < 480; ++i) {
                const float x = b.getSample(0, i);
                pk = std::max(pk, (double)std::abs(x));
                run = std::abs(x) > 0.6f && std::abs(x - last) < 1e-6f ? run + 1 : 0;
                if (run >= 2) ++flat;
                last = x;
            }
        }
        CHECK(pk > 0.4 && pk <= 0.7080 && flat == 0, "the limiter looks ahead: peak " + juce::String(pk, 3) + ", flattened " + juce::String(flat));
    }
    /* RELEASE at its top: a second after letting go the note still rings */
    {
        GpProcessor p;
        p.setValue(gp::K_REL, 100); p.setValue(gp::K_MIX, 100); p.setValue(gp::K_RMIX, 0); p.setValue(gp::K_DELAY, 0); p.setValue(gp::K_DENS, 60);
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
        for (int pg = 0; pg < 11; ++pg) {             /* every page: its light columns inside the panel, none on another */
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

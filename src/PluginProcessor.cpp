/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
#include "PluginProcessor.h"
#include "SwtdFolder.h"
#include "SwtdGesture.h"
#include "BinaryData.h"
#include <cmath>
#include <cstring>

namespace {
constexpr double ER = 44100.0;                  /* the engine's rate */
/* the engine runs this far ahead of what the host hears (engine samples): a note lands on its sample */
constexpr int LAT = ba::Resampler::HALF + 1 + 64;
constexpr float CEIL = 0.7079f;                 /* -3 dBFS: the output never goes louder */
}

GpProcessor::GpProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "GRAINPIANO", gpx::layout())
{
    for (int p = 0; p < gpx::NPARAM; ++p)
        params[(size_t)p] = gpx::exists(p) ? apvts.getParameter(gpx::paramId(p)) : nullptr;
    eng = std::make_unique<gp::Engine>();
    resetEngine();
    setCurrentProgram(0);
}

// the piano (res/piano.idx + res/piano.flac, tools/make_piano.py): decoded once, shared by every instance
GpPianoData::GpPianoData()
{
    const auto ni = (size_t)BinaryData::piano_idxSize;
    juce::FlacAudioFormat fmt;
    std::unique_ptr<juce::AudioFormatReader> r(fmt.createReaderFor(
        new juce::MemoryInputStream(BinaryData::piano_flac, (size_t)BinaryData::piano_flacSize, false), true));
    if (r == nullptr || r->numChannels != 2 || r->lengthInSamples <= 0) return;
    const auto frames = (size_t)r->lengthInSamples;
    blob.allocate(ni + frames * 4, true);
    std::memcpy(blob.get(), BinaryData::piano_idx, ni);
    auto *out = reinterpret_cast<int16_t *>(blob.get() + ni);
    constexpr int CH = 1 << 16;
    juce::HeapBlock<int> l(CH), rr(CH);
    int *dst[2] = {l.get(), rr.get()};
    for (size_t at = 0; at < frames;) {
        const int n = (int)std::min<size_t>((size_t)CH, frames - at);
        if (!r->read(dst, 2, (juce::int64)at, n, false)) return;
        for (int i = 0; i < n; ++i) {   // (integer readers give 32 bits, left-justified)
            out[2 * (at + (size_t)i)] = (int16_t)(l[i] >> 16);
            out[2 * (at + (size_t)i) + 1] = (int16_t)(rr[i] >> 16);
        }
        at += (size_t)n;
    }
    size = (uint32_t)(ni + frames * 4);
}

void GpProcessor::resetEngine()
{
    eng->g_init();
    eng->g_samples(piano->blob.get(), piano->size);
    sent.fill(-1000);
    for (auto &h : held) h = Held{};
}

bool GpProcessor::isBusesLayoutSupported(const BusesLayout &l) const
{
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() || l.getMainOutputChannelSet() == juce::AudioChannelSet::mono();
}

void GpProcessor::prepareToPlay(double sampleRate, int)
{
    rs.prepare(sampleRate, 2);
    rendered = 0;
    pos = (double)LAT;
    laN = juce::jmax(16, juce::roundToInt(0.0015 * sampleRate));
    laL.assign((size_t)laN, 0.0f); laR.assign((size_t)laN, 0.0f); 
    laG.assign((size_t)((laN + 1) / 2), 1.0f); laG2.assign((size_t)(laN + 1 - (laN + 1) / 2), 1.0f);
    laAt1 = laAt2 = 0;
    laQ.assign((size_t)laN + 2, {});
    laQh = laQt = 0; laAt = 0; laT = 0; laSum = (double)laG.size(); laSum2 = (double)laG2.size();
    setLatencySamples(juce::roundToInt((LAT + ba::Resampler::HALF) * sampleRate / ER) + laN - 1);
    limGain = 1.0f;
}

void GpProcessor::setValue(int p, int v)
{
    auto *pr = param(p);
    if (pr == nullptr) return;
    swtd::gestureBegin(pr);
    pr->setValueNotifyingHost(pr->convertTo0to1((float)juce::jlimit(gpx::minOf(p), gpx::maxOf(p), v)));
    swtd::gestureEnd(pr);
}

/* ------------------------------------------------------------------------------------------ presets --- */
void GpProcessor::setCurrentProgram(int index)
{
    index = juce::jlimit(0, NPRESET - 1, index);
    program.store(index);
    for (int k = 0; k < gp::NK; ++k)
        if (gpx::exists(k)) setValue(k, gp::PRESET_K[index][k]);
    const juce::SpinLock::ScopedLockType l(nameLock);
    fileName = {};
}

juce::String GpProcessor::presetName() const
{
    const juce::SpinLock::ScopedLockType l(nameLock);
    return fileName.isNotEmpty() ? fileName : juce::String(gp::PRESET_NAME[program.load() % NPRESET]);
}

juce::File GpProcessor::presetFolder()
{
    auto d = swtd::folder::of("GRAIN PIANO").getChildFile("Presets");
    d.createDirectory();
    return d;
}

/* a preset file: XML, the knobs by their ids and the preset whose macros they use */
bool GpProcessor::savePresetFile(const juce::File &f)
{
    juce::XmlElement x("GRAINPIANO_PRESET");
    x.setAttribute("version", 1);
    x.setAttribute("macros", program.load());
    for (int k = 0; k < gp::NK; ++k)
        if (gpx::exists(k)) x.setAttribute(gpx::paramId(k), value(k));
    for (int k = gpx::X_W1; k <= gpx::X_CHAR; ++k) x.setAttribute(gpx::paramId(k), value(k));
    x.setAttribute(gpx::paramId(gpx::X_GRAND), value(gpx::X_GRAND));
    if (!x.writeTo(f)) return false;
    const juce::SpinLock::ScopedLockType l(nameLock);
    fileName = f.getFileNameWithoutExtension().toUpperCase();
    return true;
}

bool GpProcessor::loadPresetFile(const juce::File &f)
{
    auto x = juce::XmlDocument::parse(f);
    if (x == nullptr || !x->hasTagName("GRAINPIANO_PRESET")) return false;
    program.store(juce::jlimit(0, NPRESET - 1, x->getIntAttribute("macros", 0)));
    for (int k = 0; k < gp::NK; ++k)
        if (gpx::exists(k)) setValue(k, x->getIntAttribute(gpx::paramId(k), gpx::defaultOf(k)));
    for (int k = gpx::X_W1; k <= gpx::X_CHAR; ++k) setValue(k, x->getIntAttribute(gpx::paramId(k), gpx::defaultOf(k)));
    setValue(gpx::X_GRAND, x->getIntAttribute(gpx::paramId(gpx::X_GRAND), 0));   /* (a sound from before LIVE: the recording) */
    const juce::SpinLock::ScopedLockType l(nameLock);
    fileName = f.getFileNameWithoutExtension().toUpperCase();
    return true;
}

/* ------------------------------------------------------------------------------------------- engine --- */
void GpProcessor::applyParams(bool force)
{
    using namespace gpx;
    bool knobs = force, loop = force;
    for (int p = 0; p < NPARAM; ++p) {
        if (!exists(p)) continue;
        const int v = value(p);
        if (v == sent[(size_t)p]) continue;
        if (p == X_MEMORY && sent[(size_t)p] != -1000) eng->g_memory(v);
        sent[(size_t)p] = v;
        if (p < gp::NK || p == X_TEMPO || p == X_SCALE || p == X_ROOT || (p >= X_W1 && p <= X_VLIMIT)) knobs = true;
        if (p == X_LEN || p == X_QUANT || p == X_CLICK) loop = true;
    }
    if (program.load() != sentProgram) { sentProgram = program.load(); knobs = true; }   /* (another preset's macros) */
    if (knobs) {
        int k[gp::NK];
        for (int i = 0; i < gp::NK; ++i) k[i] = exists(i) ? sent[(size_t)i] : 50;
        const int w[gp::NWORLD] = {sent[X_W1], sent[X_W2], sent[X_W3], sent[X_W4]};
        auto gpar = gp::makeParams(k, program.load(), (float)sent[X_TEMPO], w);
        {   /* the SCALE the keys play in: the HALO's and SPRAY's intervals land on its steps */
            const auto &sc = gp::SCALES[((sent[X_SCALE] % gp::NSCALE) + gp::NSCALE) % gp::NSCALE];
            float base = 60.0f + (float)(((sent[X_ROOT] % 12) + 12) % 12);
            if (base > 66.0f) base -= 12.0f;
            gpar.sn = (uint8_t)std::min(13, (int)sc.n); gpar.sper = sc.period; gpar.sbase = base;
            for (int i = 0; i < gpar.sn; ++i) gpar.sc[i] = sc.c[i];
        }
        gpar.tune = (float)sent[X_TUNE] * 0.01f; gpar.body = (float)sent[X_BODY] * 0.01f;
        gpar.strings = (float)sent[X_STRINGS] * 0.01f; gpar.hammer = (float)sent[X_HAMMER] * 0.01f;
        gpar.reson = (float)sent[X_RESON] * 0.01f; gpar.chr = (float)sent[X_CHAR] * 0.01f;
        gpar.low = (uint8_t)sent[X_LOW]; gpar.lowpt = (uint8_t)sent[X_LPOINT];
        gpar.live = (uint8_t)sent[X_GRAND];
        gpar.vmax = (uint8_t)(sent[X_VLIMIT] >= G_NV ? 0 : sent[X_VLIMIT]);
        gpar.top = CEIL / juce::jmax(0.05f, (float)sent[X_VOLUME] / 80.0f);
        gpar.lowg = juce::Decibels::decibelsToGain((float)(sent[X_LLEV] - 50) * 0.24f);
        eng->g_params(&gpar);
    }
    if (loop)
        eng->g_seq_cfg(gp::LEN_BARS[sent[X_LEN] % 5], gp::QUANT_TICKS[sent[X_QUANT] & 3], sent[X_CLICK] % NCLICK);
    vol = (float)sent[X_VOLUME] / 80.0f;
}

void GpProcessor::noteOn(int n, float vel)
{
    gp::KeyMap m;
    m.scale = value(gpx::X_SCALE); m.root = value(gpx::X_ROOT); m.mode = value(gpx::X_KEYS);
    m.splitOct = value(gpx::X_SOCT); m.splitPoint = value(gpx::X_SPOINT); m.leftScale = value(gpx::X_SLSC);
    float pitch;
    if (!gp::keyPitch(m, n, &pitch)) return;
    eng->g_note_on(n, pitch, vel);
    held[(size_t)n].on = true;
    held[(size_t)n].sustained = false;
    notesPlayed.fetch_add(1);
    const juce::SpinLock::ScopedLockType l(viewLock);
    vw.lastNote = juce::jlimit(0, 127, (int)std::lround(pitch));
}

void GpProcessor::noteOff(int n)
{
    if (!held[(size_t)n].on) return;
    if (sustain) { held[(size_t)n].sustained = true; return; }
    held[(size_t)n].on = false;
    eng->g_note_off(n);
}

void GpProcessor::renderTo(int64_t upto)
{
    while (rendered < upto) {
        int n = (int)juce::jmin<int64_t>(BLOCK, upto - rendered);
        n = juce::jmin(n, ba::Resampler::room(rendered));
        eng->g_render(bl.data(), (uint32_t)n, 1.0f);
        float *L = rs.writePtr(0, rendered), *R = rs.writePtr(1, rendered);
        bool bad = false;
        for (int i = 0; i < 2 * n; ++i)
            if (!std::isfinite(bl[(size_t)i])) bad = true;
        if (bad) {                               /* broken numbers: silence, and the engine starts clean */
            resetEngine();
            applyParams(true);
            std::memset(L, 0, sizeof(float) * (size_t)n);
            std::memset(R, 0, sizeof(float) * (size_t)n);
        } else
            for (int i = 0; i < n; ++i) { L[i] = bl[(size_t)(2 * i)]; R[i] = bl[(size_t)(2 * i + 1)]; heard[heardAt++ & 4095u] = 0.5f * (L[i] + R[i]); }
        rendered += n;
    }
}

void GpProcessor::processBlock(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int N = buffer.getNumSamples();
    const double fs = getSampleRate() > 0.0 ? getSampleRate() : ER;
    const double r = rs.step();
    applyParams();

    /* the host's tempo: PULSE and the LOOP follow it (the panel's TEMPO without one, e.g. the standalone) */
    float hb = 0.0f;
    if (auto *ph = getPlayHead())
        if (auto info = ph->getPosition())
            if (auto b = info->getBpm()) hb = (float)juce::jlimit(30.0, 300.0, *b);
    if (wrapperType == wrapperType_Standalone) hb = 0.0f;
    if (std::abs(hb - hostBpm) > 0.01f) { hostBpm = hb; eng->g_tempo(hb); }

    switch (loopReq.exchange(0)) {
    case 1: { int pl, rc, bar; float w; eng->g_seq_state(&pl, &rc, &w, &bar); eng->g_seq(pl ? SEQ_STOP : SEQ_PLAY); quietSamples = 0; break; }
    case 2: { int pl, rc, bar; float w; eng->g_seq_state(&pl, &rc, &w, &bar); eng->g_seq(rc ? SEQ_REC_OFF : SEQ_REC_ON); quietSamples = 0; break; }
    case 3: eng->g_seq(SEQ_CLEAR); break;
    default: break;
    }
    int pl = 0, rc = 0, bar = 0;
    float wh = 0.0f;
    eng->g_seq_state(&pl, &rc, &wh, &bar);

    /* PANIC, a: a short fade; b: the engine cleared, silence until its last samples are out; then on */
    if (panicReq.exchange(false)) panicState = 1;
    else if (panicState == 1 && panicG <= 0.0f) {
        if (pl || rc) eng->g_seq(SEQ_STOP);
        eng->g_panic();
        for (auto &h : held) h = Held{};
        sustain = false;
        previewOn = -1;
        panicState = 2;
        panicLeft = getLatencySamples() + laN + 256;
    }

    /* nothing playing, nothing coming and a second of silence behind: the engine rests (no CPU while idle) */
    bool anyHeld = false;
    for (auto &h : held) anyHeld |= h.on;
    if (midi.isEmpty() && !anyHeld && !pl && !rc && previewOn < 0 && previewReq.load() < 0 && panicState == 0 && value(gpx::X_MEMORY) == 0 &&
        quietSamples > (int64_t)(2.0 * fs)) {
        buffer.clear();
        fillView();
        return;
    }

    if (int pn = previewReq.exchange(-1); pn >= 0) {   /* the panel's key: heard for a moment */
        if (previewOn >= 0) noteOff(previewOn);
        noteOn(pn, 0.7f);
        previewOn = pn;
        previewLeft = (int)(0.6 * fs);
    } else if (previewOn >= 0 && (previewLeft -= N) <= 0) {
        noteOff(previewOn);
        previewOn = -1;
    }

    auto at = [&](double h) { return (int64_t)std::floor(pos + r * h) + LAT; };
    int64_t lastAt = rendered;
    for (const auto m : midi) {
        const auto msg = m.getMessage();
        if (midiLearn.handle(msg, *this, false)) continue;
        const int64_t t = at(m.samplePosition);
        if (t > lastAt) { renderTo(t); lastAt = t; }
        if (msg.isNoteOn()) noteOn(msg.getNoteNumber(), msg.getFloatVelocity());
        else if (msg.isNoteOff()) noteOff(msg.getNoteNumber());
        else if (msg.isAftertouch()) eng->g_press(msg.getNoteNumber(), (float)msg.getAfterTouchValue() / 127.0f);
        else if (msg.isChannelPressure()) {
            for (int n = 0; n < 128; ++n)
                if (held[(size_t)n].on) eng->g_press(n, (float)msg.getChannelPressureValue() / 127.0f);
        } else if (msg.isSustainPedalOn()) { sustain = true; eng->g_pedal_pos((float)msg.getControllerValue() / 127.0f); }
        else if (msg.isSustainPedalOff() || msg.isResetAllControllers()) {      /* (a pedal that sends its way: half down, the dampers just touch) */
            sustain = false;
            eng->g_pedal_pos(msg.isSustainPedalOff() ? (float)msg.getControllerValue() / 127.0f : 0.0f);
            for (int n = 0; n < 128; ++n)
                if (held[(size_t)n].on && held[(size_t)n].sustained) { held[(size_t)n] = Held{}; eng->g_note_off(n); }
        } else if (msg.isAllSoundOff()) panicReq.store(true);   /* (CC 120: the DAW's own panic) */
        else if (msg.isAllNotesOff()) {
            for (auto &h : held) h = Held{};
            sustain = false;
            eng->g_pedal(0);
            eng->g_all_off();
        }
    }
    midi.clear();
    renderTo(at(N) + ba::Resampler::HALF + 2);

    /* read at the host's rate; the output's guard: no DC, no shrill highs too loud, never above -3 dBFS */
    const float rel = 1.0f - std::exp(-1.0f / (0.12f * (float)fs));
    const float hfK = 1.0f - std::exp(-2.0f * juce::MathConstants<float>::pi * 5000.0f / (float)fs);
    const float hfAtt = 1.0f - std::exp(-1.0f / (0.001f * (float)fs)), hfRel = 1.0f - std::exp(-1.0f / (0.15f * (float)fs));
    const float dcR = 1.0f - (float)(2.0 * juce::MathConstants<double>::pi * 5.0 / fs);
    float *outL = buffer.getWritePointer(0), *outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;
    float pk = 0.0f;
    for (int i = 0; i < N; ++i) {
        if (volS < 0.0f) volS = volA = vol;
        volA += (vol - volA) * (180.0f / (float)fs);     /* (twice: no corner) */
        volS += (volA - volS) * (180.0f / (float)fs);
        float x[2] = { rs.read(0, pos) * volS, rs.read(1, pos) * volS };
        for (int c = 0; c < 2; ++c) {
            const float y = x[c] - dcX[c] + dcR * dcY[c];
            dcX[c] = x[c];
            dcY[c] = y;
            x[c] = y;
        }
        {
            float hf[2];
            for (int c = 0; c < 2; ++c) { hfLp[c] += (x[c] - hfLp[c]) * hfK; hf[c] = x[c] - hfLp[c]; }
            const float lvl = juce::jmax(std::abs(hf[0]), std::abs(hf[1]));
            hfEnv += (lvl - hfEnv) * (lvl > hfEnv ? hfAtt : hfRel);
            const float g = hfEnv > 0.1f ? 0.1f / hfEnv : 1.0f;
            hfGain += (g - hfGain) * (g < hfGain ? hfAtt : hfRel);
            for (int c = 0; c < 2; ++c) x[c] = hfLp[c] + hf[c] * hfGain;
        }
        const float a = juce::jmax(std::abs(x[0]), std::abs(x[1]));
        const float want = a > CEIL ? CEIL / a : 1.0f;
        {
            const size_t cap = laQ.size();
            while (laQh != laQt && laQ[(laQt + cap - 1) % cap].first >= want) laQt = (laQt + cap - 1) % cap;
            laQ[laQt] = { want, laT };
            laQt = (laQt + 1) % cap;
            while (laQ[laQh].second <= laT - laN) laQh = (laQh + 1) % cap;
            const float low = laQ[laQh].first;
            limGain = low < limGain ? low : limGain + (low - limGain) * rel;
            auto mean = [](std::vector<float> &v, int &q, double &sum, float in) {
                sum += (double)in - (double)v[(size_t)q];
                v[(size_t)q] = in;
                if (++q == (int)v.size()) { q = 0; sum = 0.0; for (float e : v) sum += e; }   /* (afresh each round: no drift) */
                return (float)(sum / (double)v.size());
            };
            const float g = mean(laG2, laAt2, laSum2, mean(laG, laAt1, laSum, limGain));
            laL[(size_t)laAt] = x[0]; laR[(size_t)laAt] = x[1];
            if (++laAt == laN) laAt = 0;
            ++laT;
            /* the oldest in the window comes out now */
            x[0] = juce::jlimit(-CEIL, CEIL, laL[(size_t)laAt] * g);
            x[1] = juce::jlimit(-CEIL, CEIL, laR[(size_t)laAt] * g);
        }
        if (panicState != 0) {
            if (panicState == 1) panicG = juce::jmax(0.0f, panicG - 125.0f / (float)fs);
            else if (panicState == 2) { 
                --panicLeft;                        /* (the engine is silent by laN + 64: the filters emptied, then the limiter runs out) */
                if (panicLeft == laN + 64) for (int c = 0; c < 2; ++c) dcX[c] = dcY[c] = hfLp[c] = 0.0f;
                if (panicLeft <= 0) panicState = 3;
            }
            else if ((panicG += 500.0f / (float)fs) >= 1.0f) { panicG = 1.0f; panicState = 0; }
            const float g = panicG * panicG * (3.0f - 2.0f * panicG);
            x[0] *= g; x[1] *= g;
        }
        if (outR) { outL[i] = x[0]; outR[i] = x[1]; }
        else outL[i] = 0.5f * (x[0] + x[1]);
        pk = juce::jmax(pk, a);
        pos += r;
    }
    for (int c = 2; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, N);
    quietSamples = pk < 1.0e-5f ? quietSamples + N : 0;
    fillView();
}

void GpProcessor::fillView()
{
    View v;
    {
        const juce::SpinLock::ScopedLockType l(viewLock);
        v.lastNote = vw.lastNote;
    }
    v.ng = eng->g_grains(v.gpos, v.glvl, v.gvoice, G_NG);
    for (int i = 0; i < G_NV; ++i) v.von[i] = (uint8_t)eng->g_voice_pos(i, &v.vnote[i], &v.vpos[i]);
    v.level = eng->g_level();
    eng->g_keys(v.key);
    {   /* it starts where the sound rises through zero, so the wave stands instead of jumping */
        uint32_t at = heardAt - 1100u;
        for (int i = 0; i < 1800; ++i, --at) if (heard[(at - 1u) & 4095u] < 0.0f && heard[at & 4095u] >= 0.0f) break;
        for (uint32_t i = 0; i < 256; ++i) v.wave[i] = heard[(at + i * 4u) & 4095u];
    }
    v.loopBars = eng->g_seq_state(&v.loopPlay, &v.loopRec, &v.loopWhere, &v.loopBar);
    for (int i = 0; i < 64; ++i) {
        int kind;
        if (!eng->g_seq_event(i, &v.evWhere[i], &kind, &v.evPitch[i])) break;
        v.evKind[i] = (uint8_t)kind;
        v.nev = i + 1;
    }
    v.memory = eng->g_memory_on();
    v.hostTempo = hostBpm > 0.0f;
    v.bpm = hostBpm > 0.0f ? hostBpm : (float)value(gpx::X_TEMPO);
    for (int i = 0; i < 96; ++i) v.env[i] = (uint8_t)eng->g_env(v.lastNote, i * 255 / 95);
    const juce::SpinLock::ScopedLockType l(viewLock);
    vw = v;
}

/* --------------------------------------------------------------------------------------------- state --- */
void GpProcessor::getStateInformation(juce::MemoryBlock &destData)
{
    auto state = apvts.copyState();
    midiLearn.save(state, *this);
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    xml->setAttribute("program", program.load());
    {
        const juce::SpinLock::ScopedLockType l(nameLock);
        if (fileName.isNotEmpty()) xml->setAttribute("presetName", fileName);
    }
    if (uiScale.load() > 0.0f) xml->setAttribute("uiScale", (double)uiScale.load());
    copyXmlToBinary(*xml, destData);
}

void GpProcessor::setStateInformation(const void *data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml == nullptr || !xml->hasTagName(apvts.state.getType())) return;
    program.store(juce::jlimit(0, NPRESET - 1, xml->getIntAttribute("program", 0)));
    {
        const juce::SpinLock::ScopedLockType l(nameLock);
        fileName = xml->getStringAttribute("presetName");
    }
    uiScale.store((float)xml->getDoubleAttribute("uiScale", 0.0));
    for (auto *a : { "program", "presetName", "uiScale" }) xml->removeAttribute(a);
    auto st = juce::ValueTree::fromXml(*xml);
    /* a project from before the LIVE piano keeps the recording it was made with */
    if (!st.getChildWithProperty("id", gpx::paramId(gpx::X_GRAND)).isValid()) {
        juce::ValueTree old("PARAM");
        old.setProperty("id", gpx::paramId(gpx::X_GRAND), nullptr);
        old.setProperty("value", 0.0f, nullptr);
        st.appendChild(old, nullptr);
    }
    midiLearn.load(st, *this);
    apvts.replaceState(st);
}

juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() { return new GpProcessor(); }

/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 swtdr34mz (from FLUEGELSCHLAG) */
/* The rendered pictures of the instrument, brought to the window's exact pixel size (area average, so nothing flickers or saws). */
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <thread>
#include <atomic>
#include "BinaryData.h"
#include "../common/SwtdPicture.h"

namespace pics {
struct Rgb { int w = 0, h = 0; std::vector<uint8_t> p; };
inline juce::MemoryBlock data(const juce::String &name)
{
    int n = 0; const char *d = BinaryData::getNamedResource(name.toRawUTF8(), n); jassert(d != nullptr); return juce::MemoryBlock(d, (size_t)n);
}
inline juce::Image load(const juce::String &name) { const auto m = data(name); return swtd::soft(juce::ImageFileFormat::loadFrom(m.getData(), m.getSize())); }
/* one axis: for every new pixel the old ones it covers and their shares */
struct Axis { std::vector<int> from, n; std::vector<float> w; int most = 0;
    Axis(int a, int b)
    {
        const double k = (double)a / b, r = juce::jmax(1.0, k); most = (int)std::ceil(r) * 2 + 2; from.resize((size_t)b); n.resize((size_t)b); w.assign((size_t)(b * most), 0);
        for (int i = 0; i < b; i++) {
            const double c = (i + 0.5) * k - 0.5; int f = juce::jmax(0, (int)std::ceil(c - r)), l = juce::jmin(a - 1, (int)std::floor(c + r)); if (l < f) l = f; l = juce::jmin(l, f + most - 1);
            double sum = 0; for (int j = f; j <= l; j++) { const double v = juce::jmax(1e-6, 1.0 - std::abs(j - c) / r); w[(size_t)(i * most + j - f)] = (float)v; sum += v; }
            for (int j = f; j <= l; j++) w[(size_t)(i * most + j - f)] /= (float)sum;
            from[(size_t)i] = f; n[(size_t)i] = l - f + 1;
        }
    } };
/* CH channels, premultiplied if there is alpha */
inline void scale(const uint8_t *s, int sw, int sh, int stride, uint8_t *d, int dw, int dh, int ch)
{
    const Axis ax(sw, dw), ay(sh, dh); std::vector<float> t((size_t)(dw * sh * ch));
    for (int y = 0; y < sh; y++) { const uint8_t *r = s + (size_t)y * (size_t)stride; float *o = &t[(size_t)(y * dw * ch)];
        for (int x = 0; x < dw; x++) { const float *w = &ax.w[(size_t)(x * ax.most)]; const int f = ax.from[(size_t)x], n = ax.n[(size_t)x]; for (int c = 0; c < ch; c++) { float v = 0; for (int j = 0; j < n; j++) v += w[j] * r[(f + j) * ch + c]; *o++ = v; } } }
    std::vector<float> row((size_t)(dw * ch));
    for (int y = 0; y < dh; y++) { std::fill(row.begin(), row.end(), 0.5f); const float *w = &ay.w[(size_t)(y * ay.most)];
        for (int j = 0; j < ay.n[(size_t)y]; j++) { const float *r = &t[(size_t)((ay.from[(size_t)y] + j) * dw * ch)]; for (int x = 0; x < dw * ch; x++) row[(size_t)x] += w[j] * r[x]; }
        uint8_t *o = d + (size_t)(y * dw * ch); for (int x = 0; x < dw * ch; x++) o[x] = (uint8_t)juce::jlimit(0.0f, 255.0f, row[(size_t)x]); }
}
inline Rgb unpack(const juce::Image &im)
{
    Rgb r; r.w = im.getWidth(); r.h = im.getHeight(); r.p.resize((size_t)(r.w * r.h * 3)); const juce::Image::BitmapData b(im, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < r.h; y++) { uint8_t *o = &r.p[(size_t)(y * r.w * 3)]; for (int x = 0; x < r.w; x++) { const auto c = b.getPixelColour(x, y); *o++ = c.getRed(); *o++ = c.getGreen(); *o++ = c.getBlue(); } }
    return r;
}
inline Rgb sized(const juce::String &name, int w, int h) { const Rgb a = unpack(load(name)); Rgb r; r.w = w; r.h = h; r.p.resize((size_t)(w * h * 3)); scale(a.p.data(), a.w, a.h, a.w * 3, r.p.data(), w, h, 3); return r; }
inline juce::Image image(const Rgb &a)
{
    juce::Image im(juce::Image::RGB, a.w, a.h, false, juce::SoftwareImageType()); juce::Image::BitmapData b(im, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < a.h; y++) { const uint8_t *s = &a.p[(size_t)(y * a.w * 3)]; for (int x = 0; x < a.w; x++, s += 3) ((juce::PixelRGB *)b.getPixelPointer(x, y))->setARGB(255, s[0], s[1], s[2]); }
    return im;
}
/* jobs side by side; all are done when it returns */
template <class F> void each(int n, F f)
{
    const int cores = juce::jlimit(1, 8, (int)std::thread::hardware_concurrency()); std::atomic<int> next { 0 }; std::vector<std::thread> t;
    auto work = [&] { for (int i; (i = next++) < n;) f(i); };
    for (int i = 1; i < juce::jmin(n, cores); i++) t.emplace_back(work);
    work(); for (auto &x : t) x.join();
}
}

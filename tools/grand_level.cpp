/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
/* Makes dsp/grand/Level.h: how loud each measured key is at each of its five strokes, so that the LIVE piano is levelled as the
 * recordings are (tools/make_piano.py: RMS 0.2 over the first 0.3 s).
 *   echo 'inline constexpr float LEVEL[30][5] = {};' > dsp/grand/Level.h   (first: unlevelled)
 *   g++ -O2 -std=c++17 tools/grand_level.cpp -o /tmp/lv && /tmp/lv > /tmp/Level.h && mv /tmp/Level.h dsp/grand/Level.h */
#include "../dsp/LiveGrand.h"
#include <cstdio>
#include <memory>
int main()
{
    using namespace gp::grandlive;
    auto v = std::make_unique<Voice>();
    std::printf("// loudness of each measured key at each of the five strokes (RMS of the first 0.3 s, dB), made by tools/grand_level.cpp\n"
                "inline constexpr float LEVEL[30][5] = {\n");
    for (int k = 0; k < NKEY; ++k) {
        std::printf("{ ");
        for (int c = 0; c < 5; ++c) {
            v->strike((float)table().k[k].midi, (float)c, 0, 0, 7);
            double e = 0; float l[CH], r[CH];
            const int n = 13230 / CH;
            for (int i = 0; i < n; ++i) { v->run(l, r, CH, 0, 0, 0); for (int j = 0; j < CH; ++j) e += l[j] * l[j] + r[j] * r[j]; }
            std::printf("%.2ff%s", 10 * std::log10(e / (2. * n * CH) / .04), c < 4 ? ", " : " },\n");
        }
    }
    std::printf("};\n");
}

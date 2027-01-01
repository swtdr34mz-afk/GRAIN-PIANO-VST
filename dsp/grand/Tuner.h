// The piano tuner, also used by GRAIN PIANO. Included inside a namespace that knows grand:: (Grand.h), cplx and the standard library.
// The grand that was measured had faults of its own, and since only every third key was measured, the keys beside it got them too: B4, C5 and
// G5 sounded out of tune (#559). Two things are put right while the keys are built, from key 48 up. Levels and phases stay as measured, so
// every note still starts at silence, all of it together:
// - a string beside its neighbours (C5: 6 to 8 cents low) is drawn towards the strongest one, the further the more. Small differences stay,
//   they are what makes it sing
// - what rang on close beside a partial (C5: 28 Hz above, nearly a C#) was no string of this key at all. It belongs to the knock and is gone with it
struct Tuner {
    static constexpr double KNOCK = 30; // 1/s: 26 dB down after a tenth of a second
    double centre[16]{}, hand = 0, loose = 1; int centres = 0;
    static bool partial(const grand::Part &P) { return P.n > 0 && P.n <= 14 && P.ratio > .9 && std::fabs(P.ratio / P.n - 1) < .08; }
    // base: the ground tone its ratios count from; up: how much higher than the measured key it is built
    void listen(const grand::Key &g, double base, double up, int m) {
        centres = 0; hand = std::clamp((m - 47) / 8., 0., 1.); loose = 1 + std::max(0, m - 79) / 4.; // at the top the small differences are most of the length of the tone
        for (int p = 0; p < g.parts && centres < 16; p++) { const auto &P = grand::PART[g.part + p]; if (!partial(P)) continue; double b = 0, s = 0;
            for (int a = 0; a < P.count; a++) { const auto &M = grand::MODE[P.first + a]; const double e = std::hypot(M.lr, M.li) + std::hypot(M.rr, M.ri); if (e > b) { b = e; s = M.shift; } }
            centre[centres++] = base * P.ratio + s * up; } }
    double pitch(double f, double loss) const {
        if (loss > 20) return f; // a knock, no string
        for (int i = 0; i < centres; i++) { const double d = f - centre[i]; if (std::fabs(d) < NEAR) { const double most = (.3 + f / 1500) * loose; return f + hand * (most * std::tanh(d / most) - d); } }
        return f; }
    double loss(int n, double f, double was) const {
        if (was >= KNOCK || (n > 14 && n < 1000)) return was; // a real partial further up
        bool beside = false; for (int i = 0; i < centres; i++) { const double d = std::fabs(f - centre[i]); if (d < NEAR) return was; beside |= d < std::min(.12 * centre[i], 70.); }
        return beside ? was + hand * (KNOCK - was) : was; }
private:
    static constexpr double NEAR = 6.5; // Hz
};

// Duotone: framework-independent DSP core.
#pragma once
#include <algorithm>
#include <cmath>

namespace duo {

constexpr double kPi = 3.14159265358979323846;

struct OnePole {
    double a = 1.0, z = 0.0;
    void set(double hz, double sr) { a = 1.0 - std::exp(-2.0 * kPi * std::min(hz, 0.45 * sr) / sr); }
    double lp(double x) { z += a * (x - z); return z; }
    double hp(double x) { return x - lp(x); }
    void reset() { z = 0.0; }
};

struct ChannelSettings {
    double drive2 = 0, level2 = 0;      // drive in dB, level 0..1
    double drive3 = 0, level3 = 0;
    double lowCut = 20, highCut = 20000; // band that feeds the generators (Hz)
    double shape = 20000;                // low-pass on generated harmonics (Hz)
};

// Generates harmonics only; the caller adds them to the dry signal.
class Channel {
public:
    void prepare(double sampleRate) {
        sr = sampleRate;
        envCoef = 1.0 - std::exp(-1.0 / (0.050 * sr));
        for (auto* f : { &dc2, &dc3 }) f->set(8.0, sr);
        set(s);
        reset();
    }
    void set(const ChannelSettings& n) {
        s = n;
        inHp.set(s.lowCut, sr);
        inLp.set(s.highCut, sr);
        for (auto* f : { &sh2a, &sh2b, &sh3a, &sh3b }) f->set(s.shape, sr);
        g2 = std::pow(10.0, s.drive2 / 20.0);
        g3 = std::pow(10.0, s.drive3 / 20.0);
    }
    void reset() {
        for (auto* f : { &inHp, &inLp, &dc2, &dc3, &sh2a, &sh2b, &sh3a, &sh3b }) f->reset();
        power = 0.0;
    }
    double process(double x, bool serial) {
        double band = x;
        if (s.lowCut > 20.5)     band = inHp.hp(band);
        if (s.highCut < 19999.0) band = inLp.lp(band);

        // Even generator: a squared term gives a pure 2nd harmonic until the
        // driven signal reaches the clipping point.
        const double u = std::clamp(band * g2, -1.5, 1.5);
        double h2 = dc2.hp(u * u) / std::sqrt(g2);
        h2 = shapeFilter(h2, sh2a, sh2b) * s.level2;

        // Odd generator: cubic term with the fundamental removed, using a
        // running estimate of the squared peak amplitude.
        const double in3 = serial ? band + h2 : band;
        const double v = std::clamp(in3 * g3, -1.5, 1.5);
        power += envCoef * (v * v - power);
        double h3 = dc3.hp(4.0 / 3.0 * (v * v * v - 1.5 * power * v)) / std::sqrt(g3);
        h3 = shapeFilter(h3, sh3a, sh3b) * s.level3;

        return h2 + h3;
    }
private:
    double shapeFilter(double x, OnePole& a, OnePole& b) const {
        return s.shape < 19999.0 ? b.lp(a.lp(x)) : x;
    }
    ChannelSettings s;
    double sr = 48000, envCoef = 0, power = 0, g2 = 1, g3 = 1;
    OnePole inHp, inLp, dc2, dc3, sh2a, sh2b, sh3a, sh3b;
};

enum class Solo { off, a, b }; // a = Left/Mid, b = Right/Side

struct GlobalSettings {
    bool midSide = false, serial = false, distortionSolo = false;
    Solo solo = Solo::off;
    double mix = 1.0, outputGain = 1.0;
};

class Engine {
public:
    Channel a, b;
    void prepare(double sr) { a.prepare(sr); b.prepare(sr); }
    void process(double& l, double& r, const GlobalSettings& g) {
        double x = l, y = r;
        if (g.midSide) { x = 0.5 * (l + r); y = 0.5 * (l - r); }

        const double hx = a.process(x, g.serial) * g.mix;
        const double hy = b.process(y, g.serial) * g.mix;
        double ox = g.distortionSolo ? hx : x + hx;
        double oy = g.distortionSolo ? hy : y + hy;

        if (g.solo == Solo::a) oy = 0.0;
        if (g.solo == Solo::b) ox = 0.0;

        if (g.midSide) { l = ox + oy; r = ox - oy; }
        else           { l = ox;      r = oy; }
        l *= g.outputGain;
        r *= g.outputGain;
    }
};

} // namespace duo

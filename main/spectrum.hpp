#pragma once
#include "model.hpp"
#include <cmath>
#include <cstddef>

namespace dial {
// A Hann-windowed Goertzel bank. Input 16 kHz mono PCM; output is just
// a set of relative band heights. There is no file or network sink.
class Meter {
    static constexpr unsigned count = 256;
    float win_[count]{}, coeff_[18]{}, prev_[18]{};

  public:
    static constexpr unsigned samples = count;
    Meter() {
        constexpr float tau = 6.28318530718f;
        constexpr int bins[] = {1, 2, 3, 4, 5, 6, 8, 10, 13, 16, 20, 25, 32, 40, 50, 63, 79, 100};
        for (unsigned j = 0; j < count; j++)
            win_[j] = 0.5f - 0.5f * std::cos(tau * j / (count - 1));
        for (unsigned i = 0; i < 18; i++)
            coeff_[i] = 2.0f * std::cos(tau * bins[i] / count);
    }
    void reset() { std::fill_n(prev_, 18, 0.0f); }
    Spectrum analyze(const int16_t *pcm) {
        float avg = 0;
        for (unsigned j = 0; j < count; j++)
            avg += pcm[j];
        avg /= count;
        Spectrum out;
        out.ready = true;
        for (unsigned i = 0; i < 18; i++) {
            float a = 0, b = 0;
            for (unsigned j = 0; j < count; j++) {
                const float v = (pcm[j] - avg) * win_[j] + coeff_[i] * a - b;
                b = a;
                a = v;
            }
            const float energy = std::max(0.0f, a * a + b * b - coeff_[i] * a * b);
            const float db = 10.0f * std::log10(1.0f + energy / 4096.0f);
            prev_[i] = std::clamp(std::max((db - 25.0f) * 1.65f, prev_[i] * 0.89f), 0.0f, 100.0f);
            out.levels[i] = uint8_t(prev_[i]);
        }
        return out;
    }
};
Spectrum localSpectrum(bool enable);
} // namespace dial

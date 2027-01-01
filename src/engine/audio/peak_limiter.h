#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

// Linked-channel feed-forward sample-peak guard. It is not a compressor or
// loudening effect: below the ceiling, an idle limiter is exactly transparent.
// Instantaneous attack bounds unexpected summed peaks; the exponential release
// avoids a gain step back up on every sample between those peaks.
class PeakLimiter {
public:
    static constexpr float kCeiling = .98f;
    static constexpr float kReleaseSeconds = .05f;

    void prepare(unsigned sampleRate) {
        release_ = -std::expm1(-1. / (double(kReleaseSeconds) * std::max(sampleRate, 1u)));
        reset();
    }
    void reset() { gain_ = 1; }
    float gain() const { return float(gain_); }

    void silence(size_t frames) {
        gain_ = 1. - (1. - gain_) * std::pow(1. - release_, double(frames));
        settle();
    }

    // Interleaved float PCM, same number of input/output channels. Safe for
    // both separate buffers and in-place processing, no allocation or lock.
    void process(const float* in, float* out, size_t frames, size_t channels) {
        if (!channels) return;
        for (size_t frame = 0; frame < frames; ++frame) {
            float peak = 0;
            for (size_t c = 0; c < channels; ++c) {
                const float sample = clean(in[frame * channels + c]);
                peak = std::max(peak, std::abs(sample));
            }
            const float allowed = peak > kCeiling ? kCeiling / peak : 1.f;
            gain_ = std::min(double(allowed), gain_ + (1. - gain_) * release_);
            if (allowed == 1) settle();
            const float scale = clean(float(gain_));
            for (size_t c = 0; c < channels; ++c) {
                const float sample = clean(in[frame * channels + c]);
                out[frame * channels + c] = clean(std::clamp(sample * scale, -kCeiling, kCeiling));
            }
        }
    }
private:
    // Discard nonfinite and subnormal samples, which carry no audible content
    // and could propagate NaNs or trigger denormal DSP slow paths.
    static float clean(float x) { return std::isfinite(x) && std::abs(x) >= std::numeric_limits<float>::min() ? x : 0.f; }
    void settle() { if (gain_ >= .9999f) gain_ = 1; }
    // At 96 kHz and above a float release increment can round away before settle().
    double gain_ = 1., release_ = .00041658; // 48 kHz until prepared
};

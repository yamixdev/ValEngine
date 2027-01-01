#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

// Linear, per-channel sample peak and maximum 20 ms RMS. This is a local
// transient/energy measure, not integrated LUFS or reconstructed audio.
struct AudioLevels { float peak = 0, rms = 0; };
struct PcmLevels : AudioLevels { double seconds = 0; };

inline PcmLevels measurePcm(std::span<const short> pcm, int channels, int rate) {
    PcmLevels r;
    if (channels < 1 || channels > 2 || rate < 1) return r;
    const size_t frames = pcm.size() / size_t(channels);
    const size_t window = size_t(std::max(1, rate / 50));
    r.seconds = double(frames) / rate;
    // One scan per channel, constant storage. Shorter sounds are zero-padded
    // for the RMS window; their isolated peaks are still limited independently.
    uint64_t highestEnergy = 0;
    int peak = 0;
    for (size_t c = 0; c < size_t(channels); ++c) {
        uint64_t energy = 0;
        for (size_t f = 0; f < frames; ++f) {
            const int sample = pcm[f * channels + c];
            peak = std::max(peak, std::abs(sample));
            energy += uint64_t(int64_t(sample) * sample);
            if (f >= window) {
                const int old = pcm[(f - window) * channels + c];
                energy -= uint64_t(int64_t(old) * old);
            }
            highestEnergy = std::max(highestEnergy, energy);
        }
    }
    r.peak = float(peak) / 32768;
    r.rms = float(std::sqrt(double(highestEnergy) / window) / 32768);
    return r;
}

// Build the sweep directly, without allocating span and edge vectors on
// each delayed play. Only unusually large events need heap storage.
class AudioLevelSweep {
    struct Edge { double at, peak, energy; };
    static constexpr size_t kLocalLayers = 16;
    Edge local_[kLocalLayers * 2];
    std::vector<Edge> large_;
    size_t count_ = 0;
public:
    explicit AudioLevelSweep(size_t layers) {
        if (layers > kLocalLayers) large_.reserve(layers * 2);
    }
    void add(double begin, double end, double peak, double energy) {
        if (!(end > begin)) return;
        const Edge start{begin, peak, energy}, stop{end, -peak, -energy};
        if (count_ < kLocalLayers * 2 && !large_.capacity()) {
            local_[count_++] = start;
            local_[count_++] = stop;
        } else {
            if (count_) {
                large_.assign(local_, local_ + count_);
                count_ = 0;
            }
            large_.push_back(start);
            large_.push_back(stop);
        }
    }
    AudioLevels levels() {
        // Bound the simultaneously audible layers, not a sum of every clip in a
        // long sequence. For peak assume coherent addition; for RMS use the
        // energy estimate of independent layers. The final limiter remains a
        // guard for correlated material, resampling, and simultaneous events.
        auto edges = count_ ? std::span<Edge>(local_, count_) : std::span<Edge>(large_);
        std::sort(edges.begin(), edges.end(), [](const Edge& a, const Edge& b) { return a.at < b.at; });
        double peak = 0, power = 0, largestPeak = 0, largestPower = 0;
        for (size_t i = 0; i < edges.size();) {
            const double at = edges[i].at;
            // A clip ending when another begins does not overlap.
            do { peak += edges[i].peak; power += edges[i++].energy; }
            while (i < edges.size() && edges[i].at == at);
            largestPeak = std::max(largestPeak, peak);
            largestPower = std::max(largestPower, power);
        }
        return {float(largestPeak), float(std::sqrt(largestPower))};
    }
};

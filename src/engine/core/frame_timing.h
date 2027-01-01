#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

// Wall clock intervals and simulated time deliberately have different units and sources.
struct FrameTiming {
    std::uint64_t id = 0;
    bool warmed = false;
    double wallMs = 0, simMs = 0, gameMs = 0, uiMs = 0, renderMs = 0, presentMs = 0, limiterMs = 0;
};

// Only a subsequent start proves the previous start-to-start interval. In particular, a final
// render followed by a blocking screenshot is not an observed interval.
inline std::optional<FrameTiming> completedInterval(FrameTiming previous, double from, double to, double limiterMs) {
    if (!previous.id || !std::isfinite(to - from) || to <= from) return std::nullopt;
    previous.wallMs = (to - from) * 1000;
    previous.limiterMs = limiterMs;
    return previous;
}

struct TimingDistribution {
    std::size_t count = 0, over16 = 0, over33 = 0, over100 = 0;
    double sum = 0;
    std::optional<double> p50, p95, p99, max;
    std::optional<double> average() const { return count ? std::optional<double>(sum / count) : std::nullopt; }
    std::optional<double> fps() const { return sum > 0 ? std::optional<double>(1000 * count / sum) : std::nullopt; }
    std::optional<double> lowFps() const { return p99 && *p99 > 0 ? std::optional<double>(1000 / *p99) : std::nullopt; }
};

inline TimingDistribution distribution(std::vector<double> ms) {
    TimingDistribution r;
    ms.erase(std::remove_if(ms.begin(), ms.end(), [](double m) { return !std::isfinite(m) || m < 0; }), ms.end());
    if (ms.empty()) return r;
    std::sort(ms.begin(), ms.end());
    r.count = ms.size();
    for (double m : ms) {
        r.sum += m;
        r.over16 += m > 16.7;
        r.over33 += m > 33.3;
        r.over100 += m > 100;
    }
    const auto rank = [&](double q) { return ms[std::size_t(std::ceil(q * ms.size())) - 1]; };
    r.p50 = rank(.5); r.p95 = rank(.95); r.p99 = rank(.99); r.max = ms.back();
    return r;
}

inline TimingDistribution frameDistribution(const std::vector<FrameTiming>& frames, bool warmedOnly = false) {
    std::vector<double> ms;
    ms.reserve(frames.size());
    for (const auto& frame : frames)
        if (!warmedOnly || frame.warmed) ms.push_back(frame.wallMs);
    return distribution(std::move(ms));
}

enum class GpuStatus { Valid, Disjoint, Unavailable, Failed, Invalid, Pending, Count };
struct GpuSample {
    std::uint64_t frame = 0, observedAt = 0;
    bool warmed = false;
    GpuStatus status = GpuStatus::Pending;
    std::optional<double> ms;
};

// Frequency and timestamps are meaningful only after all three queries are ready.
inline GpuSample gpuTimestamp(GpuSample sample, bool disjoint, std::uint64_t frequency, std::uint64_t start, std::uint64_t finish) {
    sample.ms.reset();
    if (disjoint) sample.status = GpuStatus::Disjoint;
    else if (!frequency || finish < start) sample.status = GpuStatus::Invalid;
    else {
        sample.status = GpuStatus::Valid;
        sample.ms = double(finish - start) * 1000 / double(frequency);
    }
    return sample;
}

enum class QueryRead { Ready, Pending, Failed };

// A pending read produces no event, so the caller retains its original frame and polls later.
// A failed read is terminal even if another query is still pending.
inline std::optional<GpuSample> gpuReadResult(GpuSample sample, QueryRead clock, QueryRead start, QueryRead finish,
    bool disjoint, std::uint64_t frequency, std::uint64_t first, std::uint64_t last) {
    if (clock == QueryRead::Failed || start == QueryRead::Failed || finish == QueryRead::Failed) {
        sample.status = GpuStatus::Failed;
        sample.ms.reset();
        return sample;
    }
    if (clock == QueryRead::Pending || start == QueryRead::Pending || finish == QueryRead::Pending) return std::nullopt;
    return gpuTimestamp(sample, disjoint, frequency, first, last);
}

inline const char* gpuStatusName(GpuStatus status) {
    switch (status) {
    case GpuStatus::Valid: return "valid";
    case GpuStatus::Disjoint: return "disjoint";
    case GpuStatus::Unavailable: return "unavailable";
    case GpuStatus::Failed: return "failed";
    case GpuStatus::Invalid: return "invalid";
    case GpuStatus::Pending: return "pending";
    default: return "unknown";
    }
}

struct GpuTotals {
    std::array<std::size_t, std::size_t(GpuStatus::Count)> counts{};
    double sum = 0;
    void add(const GpuSample& sample) {
        // Every terminal result (or a final pending snapshot) belongs to its original frame,
        // and only valid timestamp pairs can contribute to the average.
        if (sample.status == GpuStatus::Valid && (!sample.ms || !std::isfinite(*sample.ms) || *sample.ms < 0)) {
            ++counts[std::size_t(GpuStatus::Invalid)];
            return;
        }
        ++counts[std::size_t(sample.status)];
        if (sample.status == GpuStatus::Valid) sum += *sample.ms;
    }
    std::optional<double> average() const {
        const auto n = counts[std::size_t(GpuStatus::Valid)];
        return n ? std::optional<double>(sum / n) : std::nullopt;
    }
};

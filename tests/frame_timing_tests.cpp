#include "engine/core/frame_timing.h"
#include <iostream>

#define CHECK(x) do { if (!(x)) { std::cerr << "line " << __LINE__ << ": " << #x << '\n'; return 1; } } while (false)

int main() {
    CHECK(!completedInterval({}, 1, 2, 0));
    FrameTiming f{1, false, 0, 100, 2, 3, 4, 5, 0};
    const auto first = completedInterval(f, 1, 1.25, 7);
    f.id = 2; f.warmed = true;
    const auto second = completedInterval(f, 1.25, 1.7, 8);
    CHECK(first && second);
    CHECK(first->wallMs == 250 && std::abs(second->wallMs - 450) < 1e-8);
    CHECK(first->simMs == 100 && second->simMs == 100);  // no wall-time clipping
    CHECK(first->limiterMs == 7 && second->presentMs == 5);
    CHECK(!completedInterval(f, 2, 2, 0));
    const std::vector<FrameTiming> frames{*first, *second};
    const auto all = frameDistribution(frames), warm = frameDistribution(frames, true);
    CHECK(all.count == 2 && all.over100 == 2 && all.over33 == 2 && all.over16 == 2);
    CHECK(all.p50 == 250 && all.p95 == second->wallMs && all.p99 == second->wallMs && all.max == second->wallMs);
    CHECK(warm.count == 1 && warm.max == second->wallMs);
    CHECK(std::abs(*all.fps() - 2000.0 / 700) < 1e-10);
    CHECK(!frameDistribution({}).fps() && !frameDistribution({}).max);
    std::vector<double> percentiles(100);
    for (size_t i = 0; i < percentiles.size(); ++i) percentiles[i] = double(i + 1);
    const auto ranked = distribution(percentiles);
    CHECK(ranked.p50 == 50 && ranked.p95 == 95 && ranked.p99 == 99 && ranked.max == 100);

    const GpuSample delayed{12, 14, false, GpuStatus::Pending, std::nullopt};
    using enum QueryRead;
    CHECK(!gpuReadResult(delayed, Pending, Ready, Ready, false, 1000, 10, 12));
    CHECK(!gpuReadResult(delayed, Ready, Ready, Pending, false, 1000, 10, 12));
    const auto failed = gpuReadResult(delayed, Pending, Failed, Pending, false, 0, 0, 0);
    CHECK(failed && failed->status == GpuStatus::Failed && !failed->ms && failed->frame == 12);
    auto readyLater = delayed;
    readyLater.observedAt = 18;
    const auto decoded = gpuReadResult(readyLater, Ready, Ready, Ready, false, 1000, 10, 14);
    CHECK(decoded && decoded->status == GpuStatus::Valid && decoded->ms == 4);
    CHECK(decoded->frame == 12 && decoded->observedAt == 18 && !decoded->warmed);
    GpuTotals gpu;
    const auto valid = gpuTimestamp({3, 6, false, GpuStatus::Pending, std::nullopt}, false, 1000, 10, 12);
    const auto disjoint = gpuTimestamp({4, 6, true, GpuStatus::Pending, std::nullopt}, true, 1000, 10, 30);
    const auto invalid = gpuTimestamp({5, 6, true, GpuStatus::Pending, std::nullopt}, false, 0, 10, 30);
    const auto invalidOrder = gpuTimestamp({6, 8, true, GpuStatus::Pending, std::nullopt}, false, 1000, 30, 10);
    const auto later = gpuTimestamp({7, 10, true, GpuStatus::Pending, std::nullopt}, false, 1000, 10, 18);
    CHECK(valid.frame == 3 && valid.observedAt == 6 && valid.ms == 2);
    CHECK(disjoint.status == GpuStatus::Disjoint && !disjoint.ms);
    CHECK(invalid.status == GpuStatus::Invalid && invalidOrder.status == GpuStatus::Invalid);
    gpu.add(disjoint); gpu.add(invalid); gpu.add(invalidOrder);
    gpu.add({8, 8, true, GpuStatus::Unavailable, std::nullopt}); gpu.add({9, 10, true, GpuStatus::Failed, std::nullopt});
    gpu.add({10, 10, true, GpuStatus::Pending, std::nullopt});
    CHECK(!gpu.average());
    gpu.add(valid); gpu.add(later);
    CHECK(gpu.average() == 5 && gpu.counts[size_t(GpuStatus::Valid)] == 2);
    CHECK(gpu.counts[size_t(GpuStatus::Pending)] == 1 && gpu.counts[size_t(GpuStatus::Invalid)] == 2);
    const auto zero = gpuTimestamp({11, 12, true, GpuStatus::Pending, std::nullopt}, false, 1000, 10, 10);
    CHECK(zero.status == GpuStatus::Valid && zero.ms == 0);
    std::cout << "Frame timing regression tests passed\n";
}

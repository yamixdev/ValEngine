#include "game/ui/shooting_error.h"
#include <algorithm>
#include <cmath>

namespace {
    float clean(float v) { return std::isfinite(v) ? std::max(0.f, v) : 0.f; }
}

void ShootingErrorGraph::add(float firing, float movement) {
    if (shots_.size() >= kMost) shots_.erase(shots_.begin());
    shots_.push_back({clean(firing), clean(movement), 0});
}

void ShootingErrorGraph::advance(float dt) {
    if (!(dt > 0) || !std::isfinite(dt)) return;
    std::erase_if(shots_, [dt](ShotError& s) {
        s.age += dt;
        return s.age >= kHistory;
    });
}

float ShootingErrorGraph::peak() const {
    float most = 0;
    for (const ShotError& s : shots_) most = std::max(most, s.total());
    return most;
}

float ShootingErrorGraph::scale() const { return std::clamp(peak(), kMinScale, kMaxScale); }

ShotError ShootingErrorGraph::current() const { return !empty() && shots_.back().age < kCurrent ? shots_.back() : ShotError{}; }

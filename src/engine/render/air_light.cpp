#include "engine/render/air_light.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>

bool AirLight::load(const std::wstring& file) {
    samples_.clear();
    std::ifstream in(std::filesystem::path(file), std::ios::binary);
    char mark[4];
    unsigned n = 0;
    if (!in.read(mark, 4) || std::memcmp(mark, "TRL1", 4) || !in.read(reinterpret_cast<char*>(&n), 4) || n > 1000000) return false;
    static_assert(sizeof(Sample) == 28);
    std::vector<Sample> s(n);
    if (!in.read(reinterpret_cast<char*>(s.data()), std::streamsize(n * sizeof(Sample)))) return false;
    samples_ = std::move(s);
    sort();
    return true;
}

void AirLight::set(std::vector<Sample> samples, const Vec3& scale) {
    samples_ = std::move(samples);
    scale_ = scale;
    sort();
}

void AirLight::sort() {
    constexpr float kWide = 1200;
    constexpr double kMost = 2e6;  // cubes
    start_.clear();
    inside_.clear();
    wide_.clear();
    if (samples_.empty()) return;
    Vec3 high{-1e9f, -1e9f, -1e9f};
    low_ = high * -1;
    const auto isWide = [&](const Sample& s) { return !(s.radius <= kWide); };
    for (const Sample& s : samples_) {
        if (isWide(s)) continue;
        low_ = {std::min(low_.x, s.pos.x - s.radius), std::min(low_.y, s.pos.y - s.radius), std::min(low_.z, s.pos.z - s.radius)};
        high = {std::max(high.x, s.pos.x + s.radius), std::max(high.y, s.pos.y + s.radius), std::max(high.z, s.pos.z + s.radius)};
    }
    if (low_.x > high.x) low_ = high = {};
    const Vec3 size = high - low_;
    for (cube_ = 400; (double(size.x) / cube_ + 1) * (double(size.y) / cube_ + 1) * (double(size.z) / cube_ + 1) > kMost;) cube_ *= 1.5f;
    const auto cubes = [&](float from, float to) { return std::max(1, int((to - from) / cube_) + 1); };
    nx_ = cubes(low_.x, high.x), ny_ = cubes(low_.y, high.y), nz_ = cubes(low_.z, high.z);
    const auto each = [&](const auto& f) {
        for (uint32_t i = 0; i < samples_.size(); i++) {
            const Sample& s = samples_[i];
            if (isWide(s)) continue;
            const auto at = [&](float v, float low, int n) { return std::clamp(int((v - low) / cube_), 0, n - 1); };
            const int x1 = at(s.pos.x + s.radius, low_.x, nx_), y1 = at(s.pos.y + s.radius, low_.y, ny_), z1 = at(s.pos.z + s.radius, low_.z, nz_);
            for (int z = at(s.pos.z - s.radius, low_.z, nz_); z <= z1; z++)
                for (int y = at(s.pos.y - s.radius, low_.y, ny_); y <= y1; y++)
                    for (int x = at(s.pos.x - s.radius, low_.x, nx_); x <= x1; x++) f((size_t(z) * ny_ + y) * nx_ + x, i);
        }
    };
    for (uint32_t i = 0; i < samples_.size(); i++)
        if (isWide(samples_[i])) wide_.push_back(i);
    start_.assign(size_t(nx_) * ny_ * nz_ + 1, 0);
    each([&](size_t c, uint32_t) { start_[c + 1]++; });
    for (size_t i = 1; i < start_.size(); i++) start_[i] += start_[i - 1];
    inside_.resize(start_.back());
    auto pos = start_;
    each([&](size_t c, uint32_t i) { inside_[pos[c]++] = i; });
}

// Unreal's average: each point weighs by how close it is inside its own radius, and small radii weigh more.
Vec3 AirLight::at(const Vec3& p) const {
    if (samples_.empty()) return {kOpenAir, kOpenAir, kOpenAir};
    Vec3 sum;
    float total = 0;
    const auto add = [&](const Sample& s) {
        const Vec3 d = s.pos - p;
        const float inverse = 1 / (s.radius * s.radius);
        if (const float w = (1 - dot(d, d) * inverse) * inverse; w > 0) {
            sum = sum + s.color * w;
            total += w;
        }
    };
    for (const uint32_t i : wide_) add(samples_[i]);
    const auto cube = [&](float v, float low, int n) { return int(std::floor(std::clamp((v - low) / cube_, -1.f, float(n)))); };
    const int x = cube(p.x, low_.x, nx_), y = cube(p.y, low_.y, ny_), z = cube(p.z, low_.z, nz_);
    // the last ones also hold what is past them
    if (x >= 0 && y >= 0 && z >= 0) {
        const size_t c = (size_t(std::min(z, nz_ - 1)) * ny_ + std::min(y, ny_ - 1)) * nx_ + std::min(x, nx_ - 1);
        for (uint32_t i = start_[c]; i < start_[c + 1]; i++) add(samples_[inside_[i]]);
    }
    const Sample* closest = nullptr;
    if (total <= 0) {
        float nearest = std::numeric_limits<float>::max();
        for (const Sample& s : samples_) {
            const Vec3 d = s.pos - p;
            if (const float dd = dot(d, d); dd < nearest) nearest = dd, closest = &s;
        }
    }
    const Vec3 c = total > 0 ? sum * (1 / total) : closest->color;
    return {c.x * scale_.x, c.y * scale_.y, c.z * scale_.z};
}

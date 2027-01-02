// The light stored in the air of a map: it says how much light, and of which color, reaches a weapon or a person at each place.
#pragma once
#include "engine/physics/collision.h"
#include <cstdint>
#include <string>
#include <vector>

class AirLight {
public:
    struct Sample {
        Vec3 pos;
        float radius;
        Vec3 color;
    };

    // The built-in rooms have no stored light: they use what the game gives in the sun of Ascent.
    static constexpr float kOpenAir = 1.45f;
    // Where the light of a person and of what they hold is taken, above the feet and below the eyes. Measured on the same picture as
    // PaintFrame::air: the light at the height of the eyes is less blue than what the game shows.
    static constexpr float kAboveFeet = 40, kBelowEyes = 135;

    bool load(const std::wstring& file);
    void set(std::vector<Sample> samples, const Vec3& scale);  // scale: how much the map multiplies its indirect light
    void scale(const Vec3& s) { scale_ = s; }
    Vec3 at(const Vec3& p) const;
    bool empty() const { return samples_.empty(); }
private:
    void sort();
    std::vector<Sample> samples_;
    // The samples that reach each cube of the map, in their order. Those of the widest ones are in no cube, and always count.
    float cube_ = 400;  // cm
    Vec3 low_;
    int nx_ = 0, ny_ = 0, nz_ = 0;
    std::vector<uint32_t> start_, inside_, wide_;
    Vec3 scale_{1, 1, 1};
};

inline float brightness(const Vec3& c) { return c.x * .3f + c.y * .59f + c.z * .11f; }

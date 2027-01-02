// The HRTF of the game: every sound goes into one sphere around the head (third-order ambisonics), and the filters of Resonance Audio take what each
// ear hears out of it.
#pragma once
#include "engine/audio/direction.h"
#include <array>
#include <cstddef>

inline constexpr int kSphere = 16;  // channels, in the order and with the sizes of Wwise and Resonance Audio (ACN, SN3D)
std::array<float, kSphere> encode(const Direction& d);  // how much of a sound goes to each channel

// What AmbisonicBinauralDecoder of Resonance Audio does, without its blocks: nothing comes out late.
class HeadDecoder {
public:
    // in: kSphere channels, or null for silence; out: left and right. False when there is nothing left to hear, and out is silence.
    bool run(const float* in, float* out, size_t frames);
private:
    static constexpr size_t kBlock = 512, kTail = 255;
    // what is still to come out: of the channels both ears hear the same, and of those the right one hears upside down
    std::array<float, kBlock + kTail> same_{}, opposite_{};
    size_t left_ = 0;  // frames until all of it is out
};

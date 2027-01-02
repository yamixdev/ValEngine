#include "engine/audio/ambisonics.h"
#include "engine/audio/head_filters.h"

// made while compiling: the thread of the sound only reads them
static constexpr auto kFilters = [] {
    std::array<std::array<float, kHeadTaps>, kSphere> f{};
    for (size_t c = 0; c < f.size(); c++)
        for (size_t k = 0; k < f[c].size(); k++) f[c][k] = float(kHeadFilters[c][k]) / 32767;
    return f;
}();

std::array<float, kSphere> encode(const Direction& d) {
    const float n = std::sqrt(d.right * d.right + d.up * d.up + d.ahead * d.ahead);
    if (n < 1e-3f) return {1};  // inside the head: the same from everywhere
    const float x = d.ahead / n, y = -d.right / n, z = d.up / n;
    constexpr float k3 = 1.7320508f, k15 = 3.8729833f, k58 = .79056942f, k38 = .61237244f;
    return {1, y, z, x, k3 * x * y, k3 * y * z, (3 * z * z - 1) / 2, k3 * x * z, k3 / 2 * (x * x - y * y), k58 * y * (3 * x * x - y * y), k15 * x * y * z,
        k38 * y * (5 * z * z - 1), z * (5 * z * z - 3) / 2, k38 * x * (5 * z * z - 1), k15 / 2 * z * (x * x - y * y), k58 * x * (x * x - 3 * y * y)};
}

bool HeadDecoder::run(const float* in, float* out, size_t frames) {
    static_assert(kTail == kHeadTaps - 1);
    // the channels with a negative degree, which change sign from one side to the other
    static constexpr bool kOpposite[kSphere] = {false, true, false, false, true, true, false, false, false, true, true, true, false, false, false, false};
    bool heard = false;
    while (frames) {
        const size_t n = std::min(frames, kBlock);
        for (size_t i = 0; in && i < n; i++)
            for (size_t c = 0; c < kSphere; c++) {
                const float v = in[i * kSphere + c];
                if (v == 0) continue;
                float* to = (kOpposite[c] ? opposite_ : same_).data() + i;
                const float* f = kFilters[c].data();
                for (size_t k = 0; k < kHeadTaps; k++) to[k] += v * f[k];
                left_ = std::max(left_, i + kHeadTaps);
            }
        for (size_t i = 0; i < n; i++) {
            out[2 * i] = same_[i] + opposite_[i];
            out[2 * i + 1] = same_[i] - opposite_[i];
        }
        heard = heard || left_ > 0;
        if (left_)
            for (auto* a : {&same_, &opposite_}) {
                std::copy(a->begin() + ptrdiff_t(n), a->end(), a->begin());
                std::fill(a->end() - ptrdiff_t(n), a->end(), 0.f);
            }
        left_ -= std::min(left_, n);
        if (in) in += n * kSphere;
        out += n * 2;
        frames -= n;
    }
    return heard;
}

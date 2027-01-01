// How long the graphics card works on each frame. The answer comes a few frames later, so nothing waits for it.
#pragma once
#include "engine/core/frame_timing.h"
#include <array>
#include <d3d11.h>
#include <wrl/client.h>

class GpuTimer {
public:
    static constexpr size_t kSlots = 4;
    struct Results {
        std::array<GpuSample, kSlots> samples{};
        size_t count = 0;
        const GpuSample* begin() const { return samples.data(); }
        const GpuSample* end() const { return samples.data() + count; }
    };
    Results poll(ID3D11DeviceContext* c, uint64_t observedAt);
    // A nonempty return means this frame could not be measured. Otherwise end() queues its sample.
    std::optional<GpuSample> begin(ID3D11Device* d, ID3D11DeviceContext* c, uint64_t frameId, bool warmed);
    void end(ID3D11DeviceContext* c);
    Results pending(uint64_t observedAt) const;

private:
    struct Frame {
        Microsoft::WRL::ComPtr<ID3D11Query> clock, start, finish;
        GpuSample sample;
        bool asked = false;
    };
    std::array<Frame, kSlots> frames_;
    size_t current_ = 0;
    bool open_ = false;
};

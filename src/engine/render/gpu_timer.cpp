#include "engine/render/gpu_timer.h"

std::optional<GpuSample> GpuTimer::begin(ID3D11Device* d, ID3D11DeviceContext* c, uint64_t frameId, bool warmed) {
    GpuSample sample{frameId, frameId, warmed, GpuStatus::Pending, std::nullopt};
    // Use any free slot, even if an older query is delayed. Never wait for the GPU.
    size_t next = 0;
    while (next < frames_.size() && frames_[(current_ + next) % frames_.size()].asked) ++next;
    if (next == frames_.size() || !d || !c) {
        sample.status = GpuStatus::Unavailable;
        return sample;
    }
    current_ = (current_ + next) % frames_.size();
    Frame& f = frames_[current_];
    if (!f.finish) {
        const D3D11_QUERY_DESC clock{D3D11_QUERY_TIMESTAMP_DISJOINT, 0}, stamp{D3D11_QUERY_TIMESTAMP, 0};
        if (FAILED(d->CreateQuery(&clock, &f.clock)) || FAILED(d->CreateQuery(&stamp, &f.start)) || FAILED(d->CreateQuery(&stamp, &f.finish))) {
            f = {};  // discard partially created query sets
            sample.status = GpuStatus::Failed;
            return sample;
        }
    }
    f.sample = sample;
    c->Begin(f.clock.Get());
    c->End(f.start.Get());
    open_ = true;
    return std::nullopt;
}

void GpuTimer::end(ID3D11DeviceContext* c) {
    if (!open_) return;
    open_ = false;
    Frame& f = frames_[current_];
    c->End(f.finish.Get());
    c->End(f.clock.Get());
    f.asked = true;
    current_ = (current_ + 1) % frames_.size();
}

GpuTimer::Results GpuTimer::poll(ID3D11DeviceContext* c, uint64_t observedAt) {
    Results result;
    for (Frame& f : frames_) {
        if (!f.asked) continue;
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock{};
        UINT64 start = 0, finish = 0;
        const auto get = [&](ID3D11Query* q, void* to, UINT size) {
            return c->GetData(q, to, size, D3D11_ASYNC_GETDATA_DONOTFLUSH);
        };
        // The disjoint end follows both timestamp ends. It is the cheap readiness check;
        // do not make two extra API calls on every pending slot.
        const HRESULT a = get(f.clock.Get(), &clock, sizeof clock);
        if (a == S_FALSE) continue;
        const HRESULT b = a == S_OK ? get(f.start.Get(), &start, sizeof start) : S_FALSE,
            z = a == S_OK ? get(f.finish.Get(), &finish, sizeof finish) : S_FALSE;
        GpuSample sample = f.sample;
        sample.observedAt = observedAt;
        const auto status = [](HRESULT hr) {
            return hr == S_OK ? QueryRead::Ready : hr == S_FALSE ? QueryRead::Pending : QueryRead::Failed;
        };
        const auto ready = gpuReadResult(sample, status(a), status(b), status(z), clock.Disjoint != FALSE, clock.Frequency, start, finish);
        if (!ready) continue;
        if (ready->status == GpuStatus::Failed) f = {};  // release broken queries so this slot can be reused
        else f.asked = false;
        result.samples[result.count++] = *ready;
    }
    return result;
}

GpuTimer::Results GpuTimer::pending(uint64_t observedAt) const {
    Results result;
    for (const Frame& f : frames_) if (f.asked) {
        GpuSample sample = f.sample;
        sample.observedAt = observedAt;
        result.samples[result.count++] = sample;
    }
    return result;
}

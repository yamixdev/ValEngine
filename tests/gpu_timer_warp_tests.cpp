#include "engine/render/gpu_timer.h"
#include <chrono>
#include <cstdio>
#include <thread>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (false)

static int setupError(const char* operation, HRESULT hr) {
    // Skip only an explicit unsupported/not-implemented device or query. Other failures are regressions.
    const bool unsupported = hr == DXGI_ERROR_UNSUPPORTED || hr == E_NOTIMPL;
    std::fprintf(stderr, "%s: %s failed (HRESULT 0x%08lx)\n", unsupported ? "SKIP" : "FAIL",
        operation, static_cast<unsigned long>(hr));
    return unsupported ? 77 : 1;
}

int main() {
    using Microsoft::WRL::ComPtr;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
        &device, nullptr, &context);
    if (FAILED(hr)) return setupError("D3D11CreateDevice(WARP)", hr);
    for (D3D11_QUERY type : {D3D11_QUERY_TIMESTAMP_DISJOINT, D3D11_QUERY_TIMESTAMP}) {
        const D3D11_QUERY_DESC desc{type, 0};
        ComPtr<ID3D11Query> probe;
        hr = device->CreateQuery(&desc, &probe);
        if (FAILED(hr)) return setupError(type == D3D11_QUERY_TIMESTAMP ? "timestamp query" : "disjoint query", hr);
    }

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = desc.Height = 8;
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> target;
    CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)));
    CHECK(SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, &target)));
    GpuTimer timer;
    constexpr uint64_t first = 41;
    const auto warm = [](uint64_t id) { return id % 2 == 0; };
    const auto start = [&](uint64_t id) {
        if (timer.begin(device.Get(), context.Get(), id, warm(id))) return false;
        const float rgba[4]{float(id % 7) / 7, .25f, .5f, 1};
        context->ClearRenderTargetView(target.Get(), rgba);
        timer.end(context.Get());
        return true;
    };
    for (uint64_t id = first; id < first + GpuTimer::kSlots; ++id) CHECK(start(id));
    // Even if WARP has already completed commands, no slot gets reused until a poll emits its result.
    const uint64_t overflowId = first + GpuTimer::kSlots;
    const auto overflow = timer.begin(device.Get(), context.Get(), overflowId, warm(overflowId));
    CHECK(overflow && overflow->status == GpuStatus::Unavailable && overflow->frame == overflowId
        && overflow->observedAt == overflowId && overflow->warmed == warm(overflowId) && !overflow->ms);
    const auto queued = timer.pending(overflowId + 1);
    CHECK(queued.count == GpuTimer::kSlots);
    for (size_t i = 0; i < queued.count; ++i) {
        const auto& sample = queued.samples[i];
        CHECK(sample.frame == first + i && sample.warmed == warm(sample.frame)
            && sample.observedAt == overflowId + 1 && sample.status == GpuStatus::Pending && !sample.ms);
    }
    std::array<bool, GpuTimer::kSlots + 1> seen{};
    size_t valid = 0, disjoint = 0;
    uint64_t observation = overflowId + 2;
    const auto drain = [&](uint64_t low, uint64_t high, size_t offset) {
        // Explicit submission and bounded sleep are test-only. Production GpuTimer never flushes or waits.
        context->Flush();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        size_t remaining = size_t(high - low);
        while (remaining && std::chrono::steady_clock::now() < deadline) {
            const auto results = timer.poll(context.Get(), observation);
            CHECK(results.count <= remaining);
            for (const auto& sample : results) {
                CHECK(sample.frame >= low && sample.frame < high && sample.observedAt == observation
                    && sample.warmed == warm(sample.frame));
                const size_t index = size_t(sample.frame - low) + offset;
                CHECK(!seen[index]);
                seen[index] = true;
                if (sample.status == GpuStatus::Valid) {
                    CHECK(sample.ms && std::isfinite(*sample.ms) && *sample.ms >= 0);
                    ++valid;
                } else {
                    CHECK(sample.status == GpuStatus::Disjoint && !sample.ms);
                    ++disjoint;
                }
                std::printf("frame %llu: %s\n", static_cast<unsigned long long>(sample.frame), gpuStatusName(sample.status));
            }
            remaining -= results.count;
            ++observation;
            CHECK(timer.pending(observation).count == remaining);
            if (remaining) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        CHECK(remaining == 0);  // a stuck or lost query is a failure, not a skip
        CHECK(timer.poll(context.Get(), observation++).count == 0);
        CHECK(timer.pending(observation).count == 0);
        return 0;
    };
    CHECK(drain(first, overflowId, 0) == 0);
    const uint64_t reused = overflowId + 1;
    CHECK(start(reused));
    CHECK(timer.pending(observation).count == 1);
    CHECK(drain(reused, reused + 1, GpuTimer::kSlots) == 0);
    for (bool completed : seen) CHECK(completed);
    CHECK(valid + disjoint == GpuTimer::kSlots + 1);
    std::printf("WARP timer: %zu valid, %zu disjoint, no lost/duplicated samples; slot reused\n", valid, disjoint);
}

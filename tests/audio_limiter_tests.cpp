// Test the exact XAPO factory attached by the game to its XAudio2 mix. No
// endpoint, speakers, game assets or window are needed.
#include "engine/audio/peak_limiter.h"
#include "engine/audio/peak_limiter_xapo.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <windows.h>
#include <mmreg.h>
#include <wrl/client.h>
#include <xaudio2.h>
#include <xapo.h>

using Microsoft::WRL::ComPtr;

struct Reading { float settled = 0, highest = 0; bool available = false, valid = false; };

static Reading probe(float amplitude, bool useInPlace) {
    ComPtr<IUnknown> obj;
    obj.Attach(createPeakLimiterXapo());
    if (!obj) return {};
    HRESULT hr;
    Reading r;
    r.available = true;
    ComPtr<IXAPO> effect;
    if (FAILED(obj.As(&effect))) return r;
    constexpr UINT32 frames = 480;
    WAVEFORMATEXTENSIBLE format{};
    format.Format = {WAVE_FORMAT_EXTENSIBLE, 2, 48000, 48000 * 8, 8, 32,
        sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)};
    format.Samples.wValidBitsPerSample = 32;
    format.dwChannelMask = 3;  // front left | front right (WAVEFORMATEXTENSIBLE)
    // KSDATAFORMAT_SUBTYPE_IEEE_FLOAT, the WAVE_FORMAT_IEEE_FLOAT subtype GUID.
    // Avoid mixing kernel streaming and COM headers in the standalone client.
    format.SubFormat = {WAVE_FORMAT_IEEE_FLOAT, 0, 0x0010, {0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71}};
    if (FAILED(effect->IsInputFormatSupported(&format.Format, &format.Format, nullptr))
        || FAILED(effect->IsOutputFormatSupported(&format.Format, &format.Format, nullptr))) {
        std::puts("Mastering XAPO does not support stereo float32");
        return r;
    }
    const XAPO_LOCKFORPROCESS_PARAMETERS lock{&format.Format, frames};
    if (FAILED(hr = effect->LockForProcess(1, &lock, 1, &lock))) {
        std::printf("Mastering XAPO rejected stereo float format: %08lx\n", static_cast<unsigned long>(hr));
        return r;
    }
    struct Unlock { IXAPO* effect; ~Unlock() { effect->UnlockForProcess(); } } unlock{effect.Get()};
    alignas(16) std::array<float, frames * 2> data{}, output{};
    // Separate input and output buffers unless the effect requires in-place.
    XAPO_REGISTRATION_PROPERTIES* properties = nullptr;
    if (FAILED(effect->GetRegistrationProperties(&properties)) || !properties) return r;
    const bool supported = (properties->Flags & XAPO_FLAG_INPLACE_SUPPORTED) != 0;
    const bool required = (properties->Flags & XAPO_FLAG_INPLACE_REQUIRED) != 0;
    CoTaskMemFree(properties);
    if (!supported || required) return r;
    const bool inplace = useInPlace;
    for (int block = 0; block < 80; ++block) {
        for (size_t i = 0; i < frames; ++i) {
            // 1 kHz sine, a controlled non-musical test signal.
            const float s = amplitude * std::sin(float(i) * 6.283185307f / 48);
            data[i * 2] = s;
            data[i * 2 + 1] = -s * .5f;
        }
        XAPO_PROCESS_BUFFER_PARAMETERS in{data.data(), XAPO_BUFFER_VALID, frames};
        XAPO_PROCESS_BUFFER_PARAMETERS out{inplace ? data.data() : output.data(), XAPO_BUFFER_VALID, frames};
        effect->Process(1, &in, 1, &out, TRUE);
        if (out.BufferFlags != XAPO_BUFFER_VALID || out.ValidFrameCount != frames) return r;
        const auto& result = inplace ? data : output;
        for (size_t i = 0; i < size_t(out.ValidFrameCount) * 2; ++i) {
            if (!std::isfinite(result[i])) return r;
            r.highest = std::max(r.highest, std::abs(result[i]));
            if (block >= 60) r.settled = std::max(r.settled, std::abs(result[i]));
        }
        for (size_t i = 0; i < out.ValidFrameCount; ++i)
            if (std::abs(result[i * 2] * .5f + result[i * 2 + 1]) > .00001f) return r;
    }
    // Alternate overload between channels, then bypass and restore processing.
    // Shape changes must be linked, including across XAPO processing passes.
    XAPO_PROCESS_BUFFER_PARAMETERS in{data.data(), XAPO_BUFFER_VALID, 2};
    XAPO_PROCESS_BUFFER_PARAMETERS out{useInPlace ? data.data() : output.data(), XAPO_BUFFER_VALID, 0};
    const auto& actual = useInPlace ? data : output;
    data[0] = 4; data[1] = -1; data[2] = .5f; data[3] = -8;
    effect->Process(1, &in, 1, &out, TRUE);
    if (out.ValidFrameCount != 2 || std::abs(actual[0] - .98f) > .00001f || std::abs(actual[1] + .245f) > .00001f
        || std::abs(actual[2] - .06125f) > .00001f || std::abs(actual[3] + .98f) > .00001f) return r;
    in.BufferFlags = XAPO_BUFFER_SILENT;
    in.ValidFrameCount = frames;
    for (int k = 0; k < 60; ++k) {
        effect->Process(1, &in, 1, &out, TRUE);
        if (out.BufferFlags != XAPO_BUFFER_SILENT || out.ValidFrameCount != frames) return r;
    }
    in.BufferFlags = XAPO_BUFFER_VALID;
    in.ValidFrameCount = 1;
    data[0] = .01f; data[1] = -.02f;
    effect->Process(1, &in, 1, &out, TRUE);
    if (out.BufferFlags != XAPO_BUFFER_VALID || actual[0] != .01f || actual[1] != -.02f) return r;
    data[0] = 2; data[1] = -1;
    effect->Process(1, &in, 1, &out, FALSE);
    if (actual[0] != 2 || actual[1] != -1) return r;
    effect->Reset();
    // Reject a malformed buffer count without reading beyond either buffer.
    XAPO_PROCESS_BUFFER_PARAMETERS badIn{data.data(), XAPO_BUFFER_VALID, frames + 1};
    XAPO_PROCESS_BUFFER_PARAMETERS badOut{output.data(), XAPO_BUFFER_VALID, frames};
    effect->Process(1, &badIn, 1, &badOut, TRUE);
    r.valid = r.settled > 0 && badOut.ValidFrameCount == 0 && badOut.BufferFlags == XAPO_BUFFER_SILENT;
    return r;
}

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 77;
    struct Done { ~Done() { CoUninitialize(); } } done;
    // Match the native runtime's initialization order: the XAudio engine
    // owns the DSP runtime/heap. It does not need a mastering endpoint here.
    ComPtr<IXAudio2> engine;
    if (FAILED(XAudio2Create(&engine))) { std::puts("XAudio2 engine unavailable"); return 77; }
    bool ok = true;
    for (const bool inplace : {false, true}) {
        for (float amplitude : {.05f, .20f, .50f, 1.f, 2.f}) {
            const Reading r = probe(amplitude, inplace);
            if (!r.available) { std::puts("Peak limiter XAPO unavailable"); return 1; }
            if (!r.valid) { std::puts("Mastering XAPO returned invalid data"); return 1; }
            std::printf("%s input_peak=%.4f settled_peak=%.4f max_peak=%.4f\n", inplace ? "in-place" : "separate", amplitude, r.settled, r.highest);
            ok &= r.highest <= PeakLimiter::kCeiling + .00001f
                && std::abs(r.settled - std::min(amplitude, PeakLimiter::kCeiling)) < .0005f;
        }
    }
    return !ok;
}

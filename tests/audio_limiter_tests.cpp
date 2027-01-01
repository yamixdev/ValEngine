// Test the real Windows mastering XAPO on synthetic samples. No endpoint,
// speakers, game assets or window are needed.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <windows.h>
#include <mmreg.h>
#include <wrl/client.h>
#include <xaudio2.h>
#include <xapo.h>
#include <xapofx.h>

using Microsoft::WRL::ComPtr;

struct Reading { float settled = 0, highest = 0; bool available = false, valid = false; };

static Reading probe(UINT32 loudness, float amplitude) {
    ComPtr<IUnknown> obj;
    FXMASTERINGLIMITER_PARAMETERS parameters{FXMASTERINGLIMITER_DEFAULT_RELEASE, loudness};
    HRESULT hr = CreateFX(__uuidof(FXMasteringLimiter), &obj, &parameters, sizeof parameters);
    if (FAILED(hr)) return {};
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
    ComPtr<IXAPOParameters> control;
    if (FAILED(obj.As(&control))) return r;
    FXMASTERINGLIMITER_PARAMETERS initial{};
    control->GetParameters(&initial, sizeof initial);
    control->SetParameters(&parameters, sizeof parameters);
    std::printf("requested=%u initial=%u\n", loudness, initial.Loudness);
    alignas(16) std::array<float, frames * 2> data{}, output{};
    // Separate input and output buffers unless the effect requires in-place.
    XAPO_REGISTRATION_PROPERTIES* properties = nullptr;
    if (FAILED(effect->GetRegistrationProperties(&properties)) || !properties) return r;
    const bool inplace = (properties->Flags & XAPO_FLAG_INPLACE_REQUIRED) != 0;
    CoTaskMemFree(properties);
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
        if (out.BufferFlags == XAPO_BUFFER_SILENT) continue;
        if (out.ValidFrameCount > frames) return r;
        const auto& result = inplace ? data : output;
        for (size_t i = 0; i < size_t(out.ValidFrameCount) * 2; ++i) {
            if (!std::isfinite(result[i])) return r;
            r.highest = std::max(r.highest, std::abs(result[i]));
            if (block >= 60) r.settled = std::max(r.settled, std::abs(result[i]));
        }
    }
    r.valid = r.settled > 0;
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
    for (UINT32 loudness : {FXMASTERINGLIMITER_MIN_LOUDNESS, FXMASTERINGLIMITER_DEFAULT_LOUDNESS, FXMASTERINGLIMITER_MAX_LOUDNESS}) {
        for (float amplitude : {.05f, .20f, .50f, 1.f, 2.f}) {
            const Reading r = probe(loudness, amplitude);
            if (!r.available) { std::puts("Mastering XAPO unavailable"); return 77; }
            if (!r.valid) { std::puts("Mastering XAPO returned invalid data"); return 1; }
            std::printf("loudness=%u input_peak=%.4f settled_peak=%.4f max_peak=%.4f\n", loudness, amplitude, r.settled, r.highest);
            // Validate only the selected real limiter, not the comparison
            // setting. Documented Loudness values are not dBFS or LUFS.
            if (loudness == FXMASTERINGLIMITER_MIN_LOUDNESS)
                ok &= r.highest <= 1.02f && (amplitude > .2f || r.settled <= amplitude * 1.05f);
        }
    }
    return !ok;
}

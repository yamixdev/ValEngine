#include "engine/audio/peak_limiter_xapo.h"
#include "engine/audio/peak_limiter.h"
#include <cstring>
#include <new>
#include <windows.h>
#include <mmreg.h>
#include "engine/audio/effects.h"

namespace {
    // This local XAPO is constructed directly, not registered as a COM server.
    const XAPO_REGISTRATION_PROPERTIES kRegistration{
        {0x51e9fa8d, 0x7d55, 0x43ef, {0xaf, 0xc3, 0x99, 0x4d, 0x6a, 0x32, 0x4b, 0x17}},
        L"ValEngine sample peak guard", L"ValEngine", 1, 0, XAPO_FLAG_CHANNELS_MUST_MATCH | XAPO_FLAG_FRAMERATE_MUST_MATCH | XAPO_FLAG_BITSPERSAMPLE_MUST_MATCH | XAPO_FLAG_BUFFERCOUNT_MUST_MATCH | XAPO_FLAG_INPLACE_SUPPORTED, 1, 1, 1, 1};

    class PeakLimiterXapo final : public Effect {
    public:
        PeakLimiterXapo() : Effect(2, 2) {}
        STDMETHOD(GetRegistrationProperties)(XAPO_REGISTRATION_PROPERTIES** out) override {
            if (!out) return E_POINTER;
            *out = static_cast<XAPO_REGISTRATION_PROPERTIES*>(CoTaskMemAlloc(sizeof **out));
            if (!*out) return E_OUTOFMEMORY;
            **out = kRegistration;
            return S_OK;
        }
        STDMETHOD(IsInputFormatSupported)(const WAVEFORMATEX* out, const WAVEFORMATEX* in, WAVEFORMATEX** other) override {
            return checkFormats(in, out, other);
        }
        STDMETHOD(IsOutputFormatSupported)(const WAVEFORMATEX* in, const WAVEFORMATEX* out, WAVEFORMATEX** other) override {
            return checkFormats(in, out, other);
        }

        STDMETHOD(LockForProcess)(UINT32 inputs, const XAPO_LOCKFORPROCESS_PARAMETERS* in,
            UINT32 outputs, const XAPO_LOCKFORPROCESS_PARAMETERS* out) override {
            if (inputs != 1 || outputs != 1 || !in || !out || !in[0].pFormat || !out[0].pFormat)
                return E_INVALIDARG;
            const HRESULT result = checkFormats(in[0].pFormat, out[0].pFormat, nullptr);
            if (SUCCEEDED(result)) {
                channels_ = in[0].pFormat->nChannels;
                maxFrames_ = std::min(in[0].MaxFrameCount, out[0].MaxFrameCount);
                limiter_.prepare(in[0].pFormat->nSamplesPerSec);
            }
            return result;
        }

        STDMETHOD_(void, Reset)() override { limiter_.reset(); }
        STDMETHOD_(void, UnlockForProcess)() override {
            channels_ = maxFrames_ = 0;
            limiter_.reset();
        }

        STDMETHOD_(void, Process)(UINT32 inputs, const XAPO_PROCESS_BUFFER_PARAMETERS* in,
            UINT32 outputs, XAPO_PROCESS_BUFFER_PARAMETERS* out, BOOL enabled) override {
            if (inputs != 1 || outputs != 1 || !in || !out) return;
            const auto& source = in[0];
            auto& target = out[0];
            if (!channels_ || source.ValidFrameCount > maxFrames_) {
                target.ValidFrameCount = 0;
                target.BufferFlags = XAPO_BUFFER_SILENT;
                return;
            }
            target.ValidFrameCount = source.ValidFrameCount;
            target.BufferFlags = source.BufferFlags;
            if (source.BufferFlags == XAPO_BUFFER_SILENT) {
                if (enabled) limiter_.silence(source.ValidFrameCount);
                else limiter_.reset();
                return; // Windows permits a silent buffer to remain unwritten.
            }
            const auto* samples = static_cast<const float*>(source.pBuffer);
            auto* result = static_cast<float*>(target.pBuffer);
            if (!samples || !result) { target.BufferFlags = XAPO_BUFFER_SILENT; return; }
            if (enabled) limiter_.process(samples, result, source.ValidFrameCount, channels_);
            else {
                limiter_.reset();
                if (samples != result) std::memcpy(result, samples, size_t(source.ValidFrameCount) * channels_ * sizeof(float));
            }
        }
    private:
        static HRESULT checkFormats(const WAVEFORMATEX* in, const WAVEFORMATEX* out, WAVEFORMATEX** other) {
            if (other) *other = nullptr;
            const auto validFloat = [](const WAVEFORMATEX* f) {
                if (!f || f->nChannels != 2 || f->wBitsPerSample != 32 || f->nBlockAlign != 8
                    || !f->nSamplesPerSec || f->nAvgBytesPerSec != f->nSamplesPerSec * 8) return false;
                if (f->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
                if (f->wFormatTag != WAVE_FORMAT_EXTENSIBLE || f->cbSize < sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) return false;
                const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(f);
                const GUID ieee{WAVE_FORMAT_IEEE_FLOAT, 0, 0x0010, {0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71}};
                return ext->Samples.wValidBitsPerSample == 32 && IsEqualGUID(ext->SubFormat, ieee);
            };
            return validFloat(in) && validFloat(out) && in->nSamplesPerSec == out->nSamplesPerSec
                ? S_OK : XAPO_E_FORMAT_UNSUPPORTED;
        }
        PeakLimiter limiter_;
        UINT32 channels_ = 0, maxFrames_ = 0;
    };
}

IUnknown* createPeakLimiterXapo() { return new (std::nothrow) PeakLimiterXapo(); }

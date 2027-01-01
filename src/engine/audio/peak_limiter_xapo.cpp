#include "engine/audio/peak_limiter_xapo.h"
#include "engine/audio/peak_limiter.h"
#include <cstring>
#include <new>
#include <windows.h>
#include <mmreg.h>
#include <xapobase.h>

namespace {
    // This local XAPO is constructed directly, not registered as a COM server.
    const XAPO_REGISTRATION_PROPERTIES kRegistration{
        {0x51e9fa8d, 0x7d55, 0x43ef, {0xaf, 0xc3, 0x99, 0x4d, 0x6a, 0x32, 0x4b, 0x17}},
        L"ValEngine sample peak guard", L"ValEngine", 1, 0, XAPOBASE_DEFAULT_FLAG, 1, 1, 1, 1};

    class PeakLimiterXapo final : public CXAPOBase {
    public:
        PeakLimiterXapo() : CXAPOBase(&kRegistration) {}

        STDMETHOD(LockForProcess)(UINT32 inputs, const XAPO_LOCKFORPROCESS_PARAMETERS* in,
            UINT32 outputs, const XAPO_LOCKFORPROCESS_PARAMETERS* out) override {
            if (inputs != 1 || outputs != 1 || !in || !out || !in[0].pFormat || !out[0].pFormat)
                return E_INVALIDARG;
            const HRESULT result = CXAPOBase::LockForProcess(inputs, in, outputs, out);
            if (SUCCEEDED(result)) {
                channels_ = in[0].pFormat->nChannels;
                maxFrames_ = std::min(in[0].MaxFrameCount, out[0].MaxFrameCount);
                limiter_.prepare(in[0].pFormat->nSamplesPerSec);
            }
            return result;
        }

        STDMETHOD_(void, Reset)() override { limiter_.reset(); }
        STDMETHOD_(void, UnlockForProcess)() override {
            CXAPOBase::UnlockForProcess();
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
        PeakLimiter limiter_;
        UINT32 channels_ = 0, maxFrames_ = 0;
    };
}

IUnknown* createPeakLimiterXapo() { return new (std::nothrow) PeakLimiterXapo(); }

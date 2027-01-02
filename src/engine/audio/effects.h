// Effects of XAudio2 of our own: the HRTF, and the tape that keeps what is heard in a test.
#pragma once
#include "engine/audio/ambisonics.h"
#include <atomic>
#include <filesystem>
#include <vector>
#include <windows.h>
#include <xapo.h>

// What both have in common: float at 48 kHz, so many channels in and so many out.
class Effect : public IXAPO {
public:
    Effect(WORD ins, WORD outs) : ins_(ins), outs_(outs) {}
    virtual ~Effect() = default;
    STDMETHODIMP QueryInterface(REFIID id, void** out) override;
    STDMETHODIMP_(ULONG) AddRef() override { return ++uses_; }
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP GetRegistrationProperties(XAPO_REGISTRATION_PROPERTIES** out) override;
    STDMETHODIMP IsInputFormatSupported(const WAVEFORMATEX* out, const WAVEFORMATEX* in, WAVEFORMATEX** other) override { return fits(in, out, other); }
    STDMETHODIMP IsOutputFormatSupported(const WAVEFORMATEX* in, const WAVEFORMATEX* out, WAVEFORMATEX** other) override { return fits(in, out, other); }
    STDMETHODIMP Initialize(const void*, UINT32) override { return S_OK; }
    STDMETHODIMP_(void) Reset() override {}
    STDMETHODIMP LockForProcess(UINT32 ins, const XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS* in, UINT32 outs,
        const XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS* out) override {
        return ins == 1 && outs == 1 && in && out ? fits(in->pFormat, out->pFormat, nullptr) : E_INVALIDARG;
    }
    STDMETHODIMP_(void) UnlockForProcess() override {}
    STDMETHODIMP_(UINT32) CalcInputFrames(UINT32 n) override { return n; }
    STDMETHODIMP_(UINT32) CalcOutputFrames(UINT32 n) override { return n; }
private:
    HRESULT fits(const WAVEFORMATEX* in, const WAVEFORMATEX* out, WAVEFORMATEX** other) const;
    WORD ins_, outs_;
    std::atomic<ULONG> uses_ = 1;
};

class HeadEffect final : public Effect {
public:
    HeadEffect() : Effect(kSphere, 2) {}
    STDMETHODIMP_(void) Process(UINT32, const XAPO_PROCESS_BUFFER_PARAMETERS* in, UINT32, XAPO_PROCESS_BUFFER_PARAMETERS* out, BOOL) override;
private:
    HeadDecoder decoder_;
};

class Tape final : public Effect {
public:
    // aloud: false to keep the sound and let nothing out
    Tape(float seconds, bool aloud) : Effect(2, 2), kept_(size_t(std::max(0.f, seconds) * 48000) * 2), aloud_(aloud) {}
    STDMETHODIMP_(void) Process(UINT32, const XAPO_PROCESS_BUFFER_PARAMETERS* in, UINT32, XAPO_PROCESS_BUFFER_PARAMETERS* out, BOOL) override;
    float seconds() const { return float(used_) / (2 * 48000); }
    bool save(const std::filesystem::path& file) const;  // a WAV of two channels
private:
    std::vector<float> kept_;
    std::atomic<size_t> used_ = 0;
    bool aloud_;
};

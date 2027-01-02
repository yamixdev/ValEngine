#include "engine/audio/effects.h"
#include <cstdint>
#include <cstring>
#include <fstream>

STDMETHODIMP Effect::QueryInterface(REFIID id, void** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (!IsEqualGUID(id, __uuidof(IUnknown)) && !IsEqualGUID(id, __uuidof(IXAPO))) return E_NOINTERFACE;
    *out = static_cast<IXAPO*>(this);
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) Effect::Release() {
    const ULONG left = --uses_;
    if (!left) delete this;
    return left;
}

STDMETHODIMP Effect::GetRegistrationProperties(XAPO_REGISTRATION_PROPERTIES** out) {
    if (!out) return E_POINTER;
    *out = static_cast<XAPO_REGISTRATION_PROPERTIES*>(CoTaskMemAlloc(sizeof **out));  // whoever asks releases it
    if (!*out) return E_OUTOFMEMORY;
    **out = {};
    (*out)->clsid = {0x6b0f6a3e, 0x52d1, 0x4c7b, {0x9a, 0x41, 0x1d, 0x77, 0x2e, 0x90, 0xc3, 0x58}};
    wcscpy_s((*out)->FriendlyName, L"ValEngine");
    (*out)->MajorVersion = 1;
    (*out)->Flags = XAPO_FLAG_FRAMERATE_MUST_MATCH | XAPO_FLAG_BITSPERSAMPLE_MUST_MATCH | XAPO_FLAG_BUFFERCOUNT_MUST_MATCH
        | (ins_ == outs_ ? XAPO_FLAG_CHANNELS_MUST_MATCH | XAPO_FLAG_INPLACE_SUPPORTED : 0);
    (*out)->MinInputBufferCount = (*out)->MaxInputBufferCount = (*out)->MinOutputBufferCount = (*out)->MaxOutputBufferCount = 1;
    return S_OK;
}

HRESULT Effect::fits(const WAVEFORMATEX* in, const WAVEFORMATEX* out, WAVEFORMATEX** other) const {
    if (other) *other = nullptr;
    const auto is = [](const WAVEFORMATEX* f, WORD channels) { return f && f->nChannels == channels && f->nSamplesPerSec == 48000 && f->wBitsPerSample == 32; };
    return is(in, ins_) && is(out, outs_) ? S_OK : XAPO_E_FORMAT_UNSUPPORTED;
}

STDMETHODIMP_(void) HeadEffect::Process(UINT32, const XAPO_PROCESS_BUFFER_PARAMETERS* in, UINT32, XAPO_PROCESS_BUFFER_PARAMETERS* out, BOOL) {
    const bool heard = decoder_.run(in->BufferFlags == XAPO_BUFFER_VALID ? static_cast<const float*>(in->pBuffer) : nullptr,
        static_cast<float*>(out->pBuffer), in->ValidFrameCount);
    out->ValidFrameCount = in->ValidFrameCount;
    out->BufferFlags = heard ? XAPO_BUFFER_VALID : XAPO_BUFFER_SILENT;
}

STDMETHODIMP_(void) Tape::Process(UINT32, const XAPO_PROCESS_BUFFER_PARAMETERS* in, UINT32, XAPO_PROCESS_BUFFER_PARAMETERS* out, BOOL) {
    const size_t size = size_t(in->ValidFrameCount) * 2, at = used_, n = std::min(size, kept_.size() - at);
    const bool heard = in->BufferFlags == XAPO_BUFFER_VALID;
    if (heard) std::memcpy(kept_.data() + at, in->pBuffer, n * sizeof(float));
    used_ = at + n;
    if (!heard || !aloud_) std::memset(out->pBuffer, 0, size * sizeof(float));
    else if (out->pBuffer != in->pBuffer) std::memcpy(out->pBuffer, in->pBuffer, size * sizeof(float));
    out->ValidFrameCount = in->ValidFrameCount;
    out->BufferFlags = in->BufferFlags;
}

bool Tape::save(const std::filesystem::path& file) const {
    const size_t n = used_;
    std::vector<int16_t> pcm(n);
    std::transform(kept_.begin(), kept_.begin() + ptrdiff_t(n), pcm.begin(), [](float x) { return int16_t(std::clamp(x, -1.f, 1.f) * 32767); });
    std::ofstream f(file, std::ios::binary);
    const auto put = [&](const char* name, std::initializer_list<uint32_t> numbers) {
        f.write(name, 4);
        for (const uint32_t v : numbers) f.write(reinterpret_cast<const char*>(&v), 4);
    };
    const uint32_t size = uint32_t(n * 2);
    put("RIFF", {36 + size});
    put("WAVE", {});
    put("fmt ", {16, 1 | 2 << 16, 48000, 48000 * 4, 4 | 16 << 16});
    put("data", {size});
    f.write(reinterpret_cast<const char*>(pcm.data()), std::streamsize(size));
    return bool(f);
}

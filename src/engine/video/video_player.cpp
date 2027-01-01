#include "engine/video/video_player.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <d3d11_4.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfmediaengine.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <wrl/implements.h>

namespace {
    template <class T> using P = Microsoft::WRL::ComPtr<T>;

    // Called from Windows' own threads: only leaves notes.
    class Notify : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
        IMFMediaEngineNotify> {
    public:
        std::atomic<bool> failed = false;
        std::atomic<unsigned> reason = 0, code = 0;

        STDMETHODIMP EventNotify(DWORD event, DWORD_PTR p1, DWORD p2) override {
            if (event == MF_MEDIA_ENGINE_EVENT_ERROR) {
                reason = unsigned(p1);
                code = p2;
                failed = true;
            }
            return S_OK;
        }
    };
}

struct VideoPlayer::Data {
    P<ID3D11Device> device;
    P<IMFDXGIDeviceManager> manager;
    P<IMFMediaEngine> engine;
    P<Notify> notify;
    P<ID3D11Texture2D> texture;
    P<ID3D11ShaderResourceView> view;
    DWORD width = 0, height = 0;
    bool started = false, hasImage = false, onlySound = false, hasSound = false;
    std::filesystem::path file;
    double wanted = 0;  // last moment asked
    double volume = 0;  // retained across source changes; never briefly play at the engine default of full volume
    std::string error;

    bool createTexture() {
        if (FAILED(engine->GetNativeVideoSize(&width, &height)) || !width || !height) return false;
        const CD3D11_TEXTURE2D_DESC t(DXGI_FORMAT_B8G8R8A8_UNORM, width, height, 1, 1,
            D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
        return SUCCEEDED(device->CreateTexture2D(&t, nullptr, &texture))
            && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &view));
    }
};

VideoPlayer::VideoPlayer() : d_(std::make_unique<Data>()) {}

VideoPlayer::~VideoPlayer() {
    close();
    d_->manager.Reset();
    if (d_->started) MFShutdown();
}

bool VideoPlayer::init(ID3D11Device* device, std::string& error) {
    d_->device = device;
    d_->started = SUCCEEDED(MFStartup(MF_VERSION));
    // the decoder uses the device from its own threads
    P<ID3D11DeviceContext> context;
    P<ID3D11Multithread> threads;
    device->GetImmediateContext(&context);
    if (SUCCEEDED(context.As(&threads))) threads->SetMultithreadProtected(TRUE);
    UINT token = 0;
    if (d_->started && SUCCEEDED(MFCreateDXGIDeviceManager(&token, &d_->manager))
        && SUCCEEDED(d_->manager->ResetDevice(device, token)))
        return true;
    error = "Windows could not start the video player";
    return false;
}

void VideoPlayer::open(const std::filesystem::path& file, bool onlySound) {
    close();
    d_->file = file;
    d_->onlySound = onlySound;
    const auto fails = [&](const char* text) { d_->error = text; };
    if (!d_->manager) return fails("The video player did not start");
    P<IMFByteStream> bytes;
    if (FAILED(MFCreateFile(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE, file.c_str(), &bytes)))
        return fails("Video file not found");
    P<IMFAttributes> a;
    P<IMFMediaEngineClassFactory> factory;
    d_->notify = Microsoft::WRL::Make<Notify>();
    if (FAILED(MFCreateAttributes(&a, 3)) || FAILED(a->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, d_->notify.Get()))
        || (!onlySound && (FAILED(a->SetUnknown(MF_MEDIA_ENGINE_DXGI_MANAGER, d_->manager.Get()))
            || FAILED(a->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, DXGI_FORMAT_B8G8R8A8_UNORM))))
        || FAILED(CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))
        || FAILED(factory->CreateInstance(onlySound ? MF_MEDIA_ENGINE_AUDIOONLY : 0, a.Get(), &d_->engine)))
        return fails("Windows could not create the video player");
    d_->engine->SetVolume(d_->volume);
    P<IMFMediaEngineEx> ex;
    const BSTR name = SysAllocString(file.c_str());
    if (FAILED(d_->engine.As(&ex)) || FAILED(ex->SetSourceFromByteStream(bytes.Get(), name))) fails("Windows cannot play this video");
    SysFreeString(name);
    d_->engine->SetAutoPlay(FALSE);
    d_->engine->SetPreload(MF_MEDIA_ENGINE_PRELOAD_AUTOMATIC);
}

void VideoPlayer::close() {
    if (d_->engine) d_->engine->Shutdown();
    d_->engine.Reset();
    d_->notify.Reset();
    d_->view.Reset();
    d_->texture.Reset();
    d_->hasImage = d_->hasSound = d_->onlySound = false;
    d_->wanted = 0;
    d_->width = d_->height = 0;
    d_->error.clear();
}

void VideoPlayer::update(bool wantsImage) {
    if (!d_->engine) return;
    const bool failed = d_->notify->failed.exchange(false), loaded = d_->engine->GetReadyState() >= MF_MEDIA_ENGINE_READY_HAVE_CURRENT_DATA;
    if (d_->onlySound) {
        // a silent video still counts the time by its image
        if (failed || (loaded && !d_->engine->HasAudio())) {
            const double at = d_->wanted;
            open(std::filesystem::path(d_->file));
            seek(at);
        } else if (loaded) d_->hasSound = true;
        return;
    }
    if (failed) {
        char b[96];
        std::snprintf(b, sizeof b, "Windows cannot play this video (%u, 0x%08X)", d_->notify->reason.load(), d_->notify->code.load());
        d_->error = b;
    }
    if (!d_->error.empty() || !loaded) return;
    if (!d_->engine->HasVideo()) {
        d_->error = "This file has no image";
        return;
    }
    LONGLONG at = 0;
    // asked even when the image is not wanted: without it the player neither finishes a seek nor reaches the end
    if (d_->engine->OnVideoStreamTick(&at) != S_OK) return;
    if (d_->hasImage && !wantsImage) return;
    if (!d_->texture && !d_->createTexture()) {
        d_->error = "The video image could not be created";
        return;
    }
    const MFVideoNormalizedRect from{0, 0, 1, 1};
    const RECT to{0, 0, LONG(d_->width), LONG(d_->height)};
    const MFARGB border{0, 0, 0, 255};
    if (SUCCEEDED(d_->engine->TransferVideoFrame(d_->texture.Get(), &from, &to, &border))) d_->hasImage = true;
}

void VideoPlayer::play() { if (d_->engine) d_->engine->Play(); }
void VideoPlayer::pause() { if (d_->engine && !d_->engine->IsPaused()) d_->engine->Pause(); }
void VideoPlayer::seek(double seconds) {
    d_->wanted = std::max(0., seconds);
    if (d_->engine) d_->engine->SetCurrentTime(d_->wanted);
}

void VideoPlayer::setRate(double rate) {
    if (!d_->engine) return;
    d_->engine->SetDefaultPlaybackRate(rate);
    d_->engine->SetPlaybackRate(rate);
}

void VideoPlayer::setVolume(float volume) {
    d_->volume = std::isfinite(volume) ? std::clamp(double(volume), 0., 1.) : 0.;
    if (d_->engine) d_->engine->SetVolume(d_->volume);
}
bool VideoPlayer::isReady() const { return d_->hasImage || d_->hasSound; }
bool VideoPlayer::isOnlySound() const { return d_->onlySound; }
bool VideoPlayer::isPlaying() const { return d_->engine && !d_->engine->IsPaused() && !d_->engine->IsEnded(); }
bool VideoPlayer::isSeeking() const { return d_->engine && d_->engine->IsSeeking(); }
bool VideoPlayer::hasEnded() const { return d_->engine && d_->engine->IsEnded(); }
double VideoPlayer::time() const { return d_->engine ? d_->engine->GetCurrentTime() : 0; }

double VideoPlayer::duration() const {
    const double s = d_->engine ? d_->engine->GetDuration() : 0;
    return std::isfinite(s) ? s : 0;
}

float VideoPlayer::aspect() const { return d_->height ? float(d_->width) / float(d_->height) : 16.f / 9; }
ID3D11ShaderResourceView* VideoPlayer::image() const { return d_->hasImage ? d_->view.Get() : nullptr; }
const std::string& VideoPlayer::error() const { return d_->error; }

// Decodes the sound of a file. take: second where the piece starts, samples, how many of each channel, channels, rate.
template <class Take> static void readSound(const std::filesystem::path& file, Take take) {
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    if (SUCCEEDED(MFStartup(MF_VERSION))) {
        P<IMFSourceReader> reader;
        P<IMFMediaType> wanted, given;
        const DWORD audio = DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
        UINT32 rate = 0, channels = 0;
        if (SUCCEEDED(MFCreateSourceReaderFromURL(file.c_str(), nullptr, &reader)) && SUCCEEDED(MFCreateMediaType(&wanted))
            && SUCCEEDED(reader->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE))
            && SUCCEEDED(reader->SetStreamSelection(audio, TRUE)) && SUCCEEDED(wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio))
            && SUCCEEDED(wanted->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float))
            && SUCCEEDED(reader->SetCurrentMediaType(audio, nullptr, wanted.Get()))
            && SUCCEEDED(reader->GetCurrentMediaType(audio, &given)) && SUCCEEDED(given->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate))
            && SUCCEEDED(given->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels)) && rate && channels)
            for (;;) {
                P<IMFSample> sample;
                DWORD flags = 0;
                LONGLONG at = 0;
                if (FAILED(reader->ReadSample(audio, 0, nullptr, &flags, &at, &sample)) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) break;
                P<IMFMediaBuffer> buffer;
                BYTE* bytes = nullptr;
                DWORD size = 0;
                if (!sample || FAILED(sample->ConvertToContiguousBuffer(&buffer)) || FAILED(buffer->Lock(&bytes, nullptr, &size))) continue;
                take(std::max(0., double(at) * 1e-7), reinterpret_cast<const float*>(bytes), size / 4 / channels, channels, rate);
                buffer->Unlock();
            }
        given.Reset();
        wanted.Reset();
        reader.Reset();
        MFShutdown();
    }
    if (com) CoUninitialize();
}

std::vector<float> readAudioPeaks(const std::filesystem::path& file, int slicesPerSecond) {
    std::vector<float> peaks;
    readSound(file, [&](double start, const float* s, size_t count, size_t channels, unsigned rate) {
        for (size_t i = 0; i < count * channels; i++) {
            const size_t k = size_t((start + double(i / channels) / rate) * slicesPerSecond);
            if (k >= peaks.size()) peaks.resize(k + 1);
            peaks[k] = std::max(peaks[k], std::min(1.f, std::fabs(s[i])));
        }
    });
    return peaks;
}

SoundTrack readSoundTrack(const std::filesystem::path& file) {
    SoundTrack t;
    readSound(file, [&](double start, const float* s, size_t count, size_t channels, unsigned rate) {
        const size_t together = std::max(1u, (rate + 12000) / 24000);
        t.rate = int(rate / together);
        const size_t first = size_t(std::llround(start * rate));
        if (const size_t end = (first + count) / together + 1; end > t.middle.size()) {
            t.middle.resize(end);
            t.side.resize(end);
        }
        for (size_t i = 0; i < count; i++) {
            const float left = s[i * channels], right = channels > 1 ? s[i * channels + 1] : left;
            t.middle[(first + i) / together] += (left + right) / float(2 * together);
            t.side[(first + i) / together] += (left - right) / float(2 * together);
        }
    });
    return t;
}

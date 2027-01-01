#include "engine/audio/sound.h"
#include "engine/audio/peak_limiter_xapo.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <random>
#include <windows.h>
#include <wrl/client.h>
#include <xaudio2.h>
#include <xaudio2fx.h>

struct Sound::Data {
    struct Voice {
        IXAudio2SourceVoice* v;
        const SoundEvent* owner = nullptr;
        float vanishes = 1;
        double enters = 0, exits = 0;
        float crosses = 0, vol = 1;
        bool recovery = false, circles = false;
        int layer = -1;  // of a sound that is followed: which of the voices of its event
        int part = 0;    // the same, of any sound
        int which = 0;
        int channels = 1;
        AudioBus bus = AudioBus::Effects;
        float distance = 1, shaped = 1, ratio = 1;  // the volume by distance and by shape, and the pitch it began with
        double born = 0, left = 0;  // when it is first heard, and when it was told to stop
        float comes = 0, goes = 0;  // seconds of each
        bool stays() const { return vanishes == 1 && left == 0; }
        // The curves of Wwise for each one.
        float volume(double t) const {
            const float in = comes > 0 ? float(std::clamp((t - born) / comes, 0., 1.)) : 1, out = left > 0 ? float(std::clamp((t - left) / goes, 0., 1.)) : 0;
            return vol * distance * shaped * in * (3 - in) / 2 * (1 - out * (1 + out) / 2);
        }
        void end(double t, float quickly) {
            if (!stays()) return;
            if (goes > 0) left = t;
            else vanishes = quickly;
        }
        std::vector<float> own;  // filtered PCM, kept alive until DestroyVoice
    };

    // missing: -1 endless
    struct Recovery {
        SoundVoice* v;
        const SoundEvent* owner;
        float gain;
        double when;
        int missing;
        AudioBus bus;
    };

    std::vector<Recovery> laps;
    Microsoft::WRL::ComPtr<IXAudio2> x;
    IXAudio2MasteringVoice* output = nullptr;
    std::array<IXAudio2SubmixVoice*, static_cast<size_t>(AudioBus::Count)> buses{};
    IXAudio2SubmixVoice* bus(AudioBus b) const { return buses[static_cast<size_t>(b)]; }
    float appliedMaster = -1;
    std::array<float, static_cast<size_t>(AudioBus::Count)> appliedBuses{};
    AudioOutput kind = AudioOutput::Game;
    IXAudio2SubmixVoice* blend = nullptr;
    IXAudio2SubmixVoice* level = nullptr;  // the volume, between the limiter and the output
    std::vector<Voice> voices;
    std::mt19937 rnd{std::random_device{}()};
    bool with = false, hasMeter = false;

    void resetMix() { appliedMaster = -1; appliedBuses.fill(-1); }
    static void setGain(IXAudio2Voice* voice, float gain, float& applied) {
        if (gain != applied && SUCCEEDED(voice->SetVolume(gain))) applied = gain;
    }

    void shutdown() {
        resetMix();
        for (auto& v : voices) v.v->DestroyVoice();
        voices.clear();
        laps.clear();
        for (auto*& b : buses) { if (b) b->DestroyVoice(); b = nullptr; }
        if (blend) blend->DestroyVoice();
        if (level) level->DestroyVoice();
        if (output) output->DestroyVoice();
        blend = level = nullptr;
        output = nullptr;
        x.Reset();
        if (with) CoUninitialize();
        with = hasMeter = false;
    }
};

Sound::Sound() : d_(std::make_unique<Data>()) {}

Sound::~Sound() { d_->shutdown(); }

bool Sound::init(std::string& error, AudioOutput output) {
    if (d_->output) return true;
    d_->resetMix();
    d_->voices.reserve(160);
    d_->kind = output;
    const auto fail = [&]() { error = "no sound output available"; d_->shutdown(); return false; };
    d_->with = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    if (FAILED(XAudio2Create(&d_->x)) || FAILED(d_->x->CreateMasteringVoice(&d_->output, 2, 48000))
        || FAILED(d_->x->CreateSubmixVoice(&d_->level, 2, 48000, 0, 2))) return fail();
    if (FAILED(d_->level->SetVolume(0))) return fail();
    d_->appliedMaster = 0;
    XAUDIO2_SEND_DESCRIPTOR toLevel{0, d_->level};
    const XAUDIO2_VOICE_SENDS sends{1, &toLevel};
    if (FAILED(d_->x->CreateSubmixVoice(&d_->blend, 2, 48000, 0, 1, &sends))) return fail();
    XAUDIO2_SEND_DESCRIPTOR toBlend{0, d_->blend};
    const XAUDIO2_VOICE_SENDS blendSends{1, &toBlend};
    for (auto*& bus : d_->buses) {
        if (FAILED(d_->x->CreateSubmixVoice(&bus, 2, 48000, 0, 0, &blendSends))) return fail();
        if (FAILED(bus->SetVolume(0))) return fail();
    }
    d_->appliedBuses.fill(0);
    // XAPOFX's mastering effect can increase quiet cues and compress the whole
    // mix. Use a linked-channel downward-only guard instead: only excursions
    // above the safe peak ceiling require gain reduction. Master follows it.
    Microsoft::WRL::ComPtr<IUnknown> lim, med;
    lim.Attach(createPeakLimiterXapo());
    if (!lim) return fail();
    XAUDIO2_EFFECT_DESCRIPTOR e[2] = {{lim.Get(), TRUE, 2}, {nullptr, TRUE, 2}};
    if (SUCCEEDED(XAudio2CreateVolumeMeter(&med))) {
        e[1].pEffect = med.Get();
        const XAUDIO2_EFFECT_CHAIN c{2, e};
        d_->hasMeter = SUCCEEDED(d_->blend->SetEffectChain(&c));
    }
    if (!d_->hasMeter) {
        const XAUDIO2_EFFECT_CHAIN c{1, e};
        if (FAILED(d_->blend->SetEffectChain(&c))) return fail();
    }
    return true;
}

static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

static float trimOf(SoundEvent& e, AudioBus bus, AudioProfile profile, bool repeats, bool followed = false, float lag = 0) {
    if (profile == AudioProfile::Preserve || bus == AudioBus::Voice) return 1;
    return eventTrim(e.levels(repeats, followed, lag), bus, profile);
}

void Sound::play(SoundEvent& e, float lag, bool repeats, float gain, AudioBus bus, AudioProfile profile) {
    if (repeats && (std::any_of(d_->laps.begin(), d_->laps.end(), [&](const auto& r) { return r.owner == &e; })
        || std::any_of(d_->voices.begin(), d_->voices.end(), [&](const auto& v) { return v.owner == &e && v.circles && v.stays(); })))
        return;  // already looping
    gain *= trimOf(e, bus, profile, repeats, false, lag);  // same gain for every layer and every recovery lap
    for (SoundVoice& v : e.voices) {
        const bool r = repeats && v.recovery > 0;
        if (voice(v, gain, 0, &e, lag, r, bus)) d_->voices.back().part = int(&v - e.voices.data());
        if (r && v.times != 1 && !v.seamlessLoop())
            d_->laps.push_back({&v, &e, gain, now() + v.lag + lag + v.recovery, v.times > 0 ? v.times - 1 : -1, bus});
    }
}

void Sound::playApart(SoundEvent& e, float volume) {
    // Rhythm's Perfect/OK feedback intentionally uses a separate authored
    // volume relation. Its UI bus and master already provide the headroom.
    for (SoundVoice& v : e.voices) voice(v, volume, 0, &e, 0, false, AudioBus::Ui);
}

void Sound::stopLoops(const SoundEvent& e) {
    std::erase_if(d_->laps, [&](const auto& r) { return r.owner == &e; });
    for (auto& v : d_->voices)
        if (v.owner == &e && v.recovery && v.vanishes == 1) v.vanishes = .97f;
}

void Sound::stop(const SoundEvent& e) {
    std::erase_if(d_->laps, [&](const auto& r) { return r.owner == &e; });
    for (auto& v : d_->voices)
        if (v.owner == &e) v.end(now(), .8f);
}

void Sound::stop(const SoundEvent& e, int which) {
    for (auto& v : d_->voices)
        if (v.owner == &e && v.which == which) v.end(now(), .8f);
}

void Sound::shape(const SoundEvent& e, const std::vector<float>& gains, const std::vector<float>& cents, int which) {
    for (auto& v : d_->voices) {
        if (v.owner != &e || v.which != which || !v.stays()) continue;
        if (size_t(v.part) < gains.size()) {
            v.shaped = gains[size_t(v.part)];
            v.v->SetVolume(v.volume(now()));
        }
        if (size_t(v.part) < cents.size()) v.v->SetFrequencyRatio(std::clamp(v.ratio * std::pow(2.f, cents[size_t(v.part)] / 1200), .5f, 2.f));
    }
}

namespace {
    // Second order filters, in the usual forms (Audio EQ Cookbook).
    struct Filter {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        static Filter lowPass(float hz, float rate) {
            const float w = 6.2831853f * std::min(hz, rate * .49f) / rate, c = std::cos(w), alpha = std::sin(w) * .70710678f, n = 1 / (1 + alpha);
            return {(1 - c) / 2 * n, (1 - c) * n, (1 - c) / 2 * n, -2 * c * n, (1 - alpha) * n};
        }
        static Filter highShelf(float hz, float db, float rate) {
            const float w = 6.2831853f * std::min(hz, rate * .49f) / rate, c = std::cos(w), a = std::pow(10.f, db / 40),
                k = 2 * std::sqrt(a) * std::sin(w) * .70710678f, n = 1 / ((a + 1) - (a - 1) * c + k);
            return {a * ((a + 1) + (a - 1) * c + k) * n, -2 * a * ((a - 1) + (a + 1) * c) * n, a * ((a + 1) + (a - 1) * c - k) * n,
                2 * ((a - 1) - (a + 1) * c) * n, ((a + 1) - (a - 1) * c - k) * n};
        }
        void run(std::vector<float>& v, size_t channels) const {
            for (size_t ch = 0; ch < channels; ch++) {
                float z1 = 0, z2 = 0;
                for (size_t i = ch; i < v.size(); i += channels) {
                    const float x = v[i], y = b0 * x + z1;
                    z1 = b1 * x - a1 * y + z2;
                    z2 = b2 * x - a2 * y;
                    v[i] = y;
                }
            }
        }
    };
}

std::vector<float> muffled(const Variation& s, const Muffle& m) {
    std::vector<float> v(s.pcm.begin(), s.pcm.end());
    // Keep filter overshoot in float through distance attenuation and mixing.
    // Converting back to int16 here clips even very quiet distant sounds.
    for (float& x : v) x *= 1.f / 32768;
    const float rate = float(s.rate);
    const size_t channels = size_t(std::max(1, s.channels));
    for (const float hz : {m.dull, m.low})
        if (hz < Muffle::kClear) Filter::lowPass(hz, rate).run(v, channels);
    if (m.high < Muffle::kClear && m.gain < 0) Filter::highShelf(m.high, m.gain, rate).run(v, channels);
    return v;
}

static float volumeAt(const std::vector<float>& c, float dist) {
    const float x = std::clamp(dist / 250, 0.f, float(c.size() - 1));
    const size_t k = size_t(x), n = std::min(k + 1, c.size() - 1);
    return c[k] + (c[n] - c[k]) * (x - float(k));
}

static void place(IXAudio2SourceVoice* v, IXAudio2Voice* to, int channels, float side) {
    const float a = (std::clamp(side * .8f, -1.f, 1.f) + 1) * .78539816f, e = std::cos(a) * 1.41421356f, r = std::sin(a) * 1.41421356f;
    const float one[2] = {e, r}, two[4] = {e, 0, 0, r};
    v->SetOutputMatrix(to, UINT32(channels), 2, channels == 1 ? one : two);
}

void Sound::playFollowed(SoundEvent& e, const std::vector<std::vector<float>>& cs, float dist, float side, float from,
    int which) {
    // Seeking into an existing event must not change its mix. Re-basing all
    // earlier layers at zero would count even the ones that already ended.
    const float trim = trimOf(e, AudioBus::Effects, AudioProfile::Standard, false, true);
    for (size_t i = 0; i < e.voices.size() && i < cs.size(); i++) {
        // Set the attenuation before Start(), not in the next processing pass.
        if (!voice(e.voices[i], trim, side, &e, -from, e.voices[i].seamlessLoop(), AudioBus::Effects, {}, volumeAt(cs[i], dist))) continue;
        d_->voices.back().layer = d_->voices.back().part = int(i);
        d_->voices.back().which = which;
    }
    follow(e, cs, dist, side, which);
}

void Sound::follow(const SoundEvent& e, const std::vector<std::vector<float>>& cs, float dist, float side, int which) {
    for (auto& v : d_->voices)
        if (v.owner == &e && v.which == which && v.layer >= 0 && size_t(v.layer) < cs.size() && v.vanishes == 1) {
            v.distance = volumeAt(cs[size_t(v.layer)], dist);
            v.v->SetVolume(v.volume(now()));
            place(v.v, d_->bus(v.bus), v.channels, side);
        }
}

void Sound::playDistant(SoundEvent& e, const std::vector<std::vector<float>>& cs, float dist, float side,
    const Muffle& muffle, AudioBus bus, AudioProfile profile) {
    const float trim = trimOf(e, bus, profile, false);
    for (size_t i = 0; i < e.voices.size() && i < cs.size(); i++) {
        const float g = volumeAt(cs[i], dist);
        if (g * e.voices[i].gain > .02f) voice(e.voices[i], g * trim, side, &e, 0, false, bus, muffle);
    }
}

bool Sound::voice(SoundVoice& v, float gain, float side, const SoundEvent* owner, float lag, bool repeats, AudioBus bus,
    const Muffle& muffle, float initialDistance, bool crossFadeIn) {
    if (!d_->output) return false;
    XAUDIO2_SEND_DESCRIPTOR sd{0, d_->bus(bus)};
    const XAUDIO2_VOICE_SENDS destination{1, &sd};
    if (v.variations.empty()) return false;
    const int n = int(v.variations.size());
    int i = int(d_->rnd() % unsigned(n));
    if (n > 1 && i == v.last) i = (i + 1) % n;
    if (v.quieter < v.louder) gain *= std::pow(10.f, std::uniform_real_distribution<float>(v.quieter, v.louder)(d_->rnd) / 20);
    v.last = i;
    const Variation& s = v.variations[size_t(i)];
    const bool around = repeats && v.seamlessLoop();
    const auto region = playbackRegion(s, v.lag + lag, around);
    if (!region.length) return false;
    const bool filtered = !muffle.clear();
    const UINT32 bytes = filtered ? 4 : 2;
    const UINT32 block = UINT32(s.channels) * bytes;
    if (s.pcm.size() > XAUDIO2_MAX_BUFFER_BYTES / bytes) return false;
    WAVEFORMATEX f{WORD(filtered ? WAVE_FORMAT_IEEE_FLOAT : WAVE_FORMAT_PCM), WORD(s.channels),
        DWORD(s.rate), DWORD(s.rate) * block, WORD(block), WORD(bytes * 8), 0};
    std::vector<float> own;
    if (filtered) own = muffled(s, muffle);
    IXAudio2SourceVoice* o = nullptr;
    if (FAILED(d_->x->CreateSourceVoice(&o, &f, 0, 2, nullptr, &destination))) return false;
    // The game's delay enters as silence before the sound, exact to the sample.
    alignas(16) static constexpr BYTE silence[4096 * 2 * sizeof(float)]{};
    UINT32 lacking = UINT32(std::clamp(v.lag + lag, 0.f, 60.f) * float(s.rate)) * block;
    constexpr UINT32 fits = sizeof silence;
    while (lacking) {
        XAUDIO2_BUFFER z{};
        z.AudioBytes = std::min(lacking, fits);
        z.LoopCount = std::min<UINT32>(lacking / z.AudioBytes - 1, XAUDIO2_MAX_LOOP_COUNT);
        z.pAudioData = silence;
        if (FAILED(o->SubmitSourceBuffer(&z))) { o->DestroyVoice(); return false; }
        lacking -= z.AudioBytes * (z.LoopCount + 1);
    }
    XAUDIO2_BUFFER b{};
    b.Flags = XAUDIO2_END_OF_STREAM;
    b.AudioBytes = UINT32(s.pcm.size() * bytes);
    b.pAudioData = filtered ? reinterpret_cast<const BYTE*>(own.data()) : reinterpret_cast<const BYTE*>(s.pcm.data());
    b.PlayBegin = region.first;
    b.PlayLength = region.length;
    if (around) b.LoopCount = XAUDIO2_LOOP_INFINITE;
    if (FAILED(o->SubmitSourceBuffer(&b))) { o->DestroyVoice(); return false; }
    o->SetVolume(v.enters > 0 || crossFadeIn ? 0 : v.gain * gain * initialDistance);
    if (side != 0) place(o, d_->bus(bus), s.channels, side);
    float ratio = 1;
    if (v.centMax != v.centMin || v.centMin != 0) {
        ratio = std::pow(2.f, std::uniform_real_distribution<float>(std::min(v.centMin, v.centMax),
            std::max(v.centMin, v.centMax) + 1e-3f)(d_->rnd) / 1200);
        o->SetFrequencyRatio(ratio);
    }
    if (FAILED(o->Start())) { o->DestroyVoice(); return false; }
    if (d_->voices.size() >= 160) {
        // Evict only after preparing a new source. Return explicit success
        // because the list size stays the same when replacing one.
        d_->voices.front().v->DestroyVoice();
        d_->voices.erase(d_->voices.begin());
    }
    Data::Voice fresh{o, owner};
    fresh.ratio = ratio;
    fresh.born = now() + std::max(0.f, v.lag + lag);
    fresh.comes = v.enters;
    fresh.goes = owner ? owner->goes : 0;
    fresh.recovery = repeats;
    fresh.circles = around;
    fresh.channels = s.channels;
    fresh.bus = bus;
    fresh.vol = v.gain * gain;
    fresh.distance = initialDistance;
    if (repeats && v.crosses > 0) {
        fresh.crosses = v.crosses;
        fresh.exits = now() + v.lag + lag + v.recovery;
    }
    fresh.own = std::move(own);
    d_->voices.push_back(std::move(fresh));
    return true;
}

void Sound::setMix(const AudioMix& mix) {
    if (!d_->output) return;
    Data::setGain(d_->level, outputGain(mix.master, d_->kind), d_->appliedMaster);
    for (size_t i = 0; i < d_->buses.size(); ++i)
        Data::setGain(d_->buses[i], categoryGain(mix, static_cast<AudioBus>(i)), d_->appliedBuses[i]);
}

void Sound::update(const AudioMix& mix) {
    if (!d_->output) return;
    setMix(mix);
    const double t = now();
    for (size_t i = 0; i < d_->laps.size();) {
        // the next lap: another roll, without the initial delay
        auto& r = d_->laps[i];
        if (t < r.when) {
            i++;
            continue;
        }
        if (voice(*r.v, r.gain, 0, r.owner, -r.v->lag, true, r.bus, {}, 1, r.v->crosses > 0)) {
            d_->voices.back().part = int(r.v - r.owner->voices.data());
            if (r.v->crosses > 0) {
                d_->voices.back().enters = t;
            }
        }
        r.when = std::max(r.when + r.v->recovery, t);
        if (r.missing > 0 && --r.missing == 0) d_->laps.erase(d_->laps.begin() + ptrdiff_t(i));
        else i++;
    }
    for (auto& v : d_->voices)
        if (v.crosses > 0 && v.vanishes == 1)
            v.v->SetVolume(v.vol * float(std::clamp(v.enters > 0 ? (t - v.enters) / v.crosses : 1., 0., 1.)
                * std::clamp(1 - (t - v.exits) / v.crosses, 0., 1.)));
    for (auto& v : d_->voices)
        if (v.vanishes == 1 && v.crosses <= 0 && (v.comes > 0 || v.left > 0)) v.v->SetVolume(v.volume(t));
    std::erase_if(d_->voices, [t](Data::Voice& v) {
        if (v.left > 0 && t - v.left >= v.goes) {
            v.v->DestroyVoice();
            return true;
        }
        if (v.vanishes < 1) {
            v.vanishes *= .8f;
            float g = 0;
            v.v->GetVolume(&g);
            v.v->SetVolume(g * .8f);
            if (v.vanishes < .01f) {
                v.v->DestroyVoice();
                return true;
            }
        }
        XAUDIO2_VOICE_STATE s;
        v.v->GetState(&s, XAUDIO2_VOICE_NOSAMPLESPLAYED);
        if (s.BuffersQueued) return false;
        v.v->DestroyVoice();
        return true;
    });
}

void Sound::muteAll() {
    for (auto& v : d_->voices) v.v->DestroyVoice();
    d_->voices.clear();
    d_->laps.clear();
}

int Sound::sounding() const { return int(d_->voices.size()); }

float Sound::peak() const {
    if (!d_->output || !d_->hasMeter) return 0;
    float p[2]{}, r[2]{};
    XAUDIO2FX_VOLUMEMETER_LEVELS l{p, r, 2};
    return SUCCEEDED(d_->blend->GetEffectParameters(1, &l, sizeof l)) ? std::max(p[0], p[1]) : 0;
}

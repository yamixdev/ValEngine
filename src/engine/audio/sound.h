// Plays sounds with XAudio2: each event adds several voices, and each voice rolls a variation without repeating the last.
#pragma once
#include "engine/audio/audio_mix.h"
#include <array>
#include <limits>
#include "engine/audio/direction.h"
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct Variation {
    int channels = 1, rate = 48000;
    std::vector<short> pcm;
};

namespace audio_detail {
inline constexpr size_t kMaxVoices = 160;

// Playback can finish between game frames. At capacity reclaim those slots
// before cutting an audible source. Preserve FIFO order for live voices.
template<class Voices, class Finished, class Destroy>
void makeRoom(Voices& voices, Finished finished, Destroy destroy) {
    if (voices.size() < kMaxVoices) return;
    std::erase_if(voices, [&](auto& voice) {
        if (!finished(voice)) return false;
        destroy(voice);
        return true;
    });
    if (voices.size() >= kMaxVoices) {
        destroy(voices.front());
        voices.erase(voices.begin());
    }
}
}

// XAudio2 counts frames, not interleaved samples. A nonzero PlayBegin
// requires an explicit PlayLength. Seamless loops resume in the current lap.
struct PlaybackRegion { uint32_t first = 0, length = 0; };
inline PlaybackRegion playbackRegion(const Variation& s, float delay, bool loop) {
    if (s.channels < 1 || s.channels > 2 || s.rate <= 0 || !std::isfinite(delay)) return {};
    const size_t count = s.pcm.size() / size_t(s.channels);
    if (!count || count > UINT32_MAX || s.pcm.size() % size_t(s.channels)) return {};
    const double skip = std::floor(std::max(0., -double(delay)) * s.rate);
    if (!loop && skip >= count) return {};
    const auto first = uint32_t(loop ? std::fmod(skip, double(count)) : skip);
    return {first, uint32_t(count) - first};
}
// A long sound, at a quarter of its size (MS ADPCM, Adpcm.cs).
struct PackedWave {
    static constexpr int kSamples = 128, kBytes = 70;  // of each block, and of each channel of it
    int channels = 1, rate = 32000;
    std::vector<unsigned char> data;
};

struct SoundVoice {
    float gain = 1, lag = 0, centMin = 0, centMax = 0;
    float quieter = 0, louder = 0;  // dB: how much the volume of each play varies
    float recovery = 0, crosses = 0;
    int times = 1;  /* the sound restarts by itself: how often, how much one lap crosses with the next and how many times (0: endless) */
    std::vector<Variation> variations;
    float enters = 0;  // seconds it takes to come in
    bool hrtf = false;  // the game sends it through its HRTF when it is on
    int last = -1;
    PcmLevels measured;
    bool seamlessLoop() const {
        if (recovery <= 0 || times != 0 || crosses > 0 || variations.size() != 1) return false;
        const Variation& s = variations[0];
        return std::fabs(float(s.pcm.size()) / float(std::max(1, s.channels * s.rate)) - recovery) < .002f;
    }
};

struct SoundEvent {
    std::string name;
    std::vector<SoundVoice> voices;
    bool speech = false;  // somebody speaks: it has a volume of its own
    float goes = 0;  // seconds it takes to go when it is stopped; 0: an instant
    // The sample scan is done when assets are read (or synthetic cues made),
    // rather than when a shot fires. Additional Wwise gain ranges are read
    // after PCM, so cache the small event envelope only on its first use.
    bool measured = false;
    std::array<std::optional<AudioLevels>, 3> envelopes{};
    void measureLevels() {
        for (SoundVoice& v : voices) {
            v.measured = {};
            for (const Variation& variant : v.variations) {
                const auto l = measurePcm(variant.pcm, variant.channels, variant.rate);
                v.measured.peak = std::max(v.measured.peak, l.peak);
                v.measured.rms = std::max(v.measured.rms, l.rms);
                v.measured.seconds = std::max(v.measured.seconds, l.seconds);
            }
        }
        measured = true;
        envelopes = {};
    }
    AudioLevels levels(bool repeats, bool followed = false, float extraLag = 0) {
        if (!measured) measureLevels();
        auto& cached = envelopes[followed ? 2 : repeats ? 1 : 0];
        if (extraLag == 0 && cached) return *cached;
        AudioLevelSweep sweep(voices.size());
        for (const SoundVoice& v : voices) {
            if (v.measured.seconds <= 0 || !std::isfinite(v.gain) || !std::isfinite(v.lag)) continue;
            const float randomDb = v.quieter < v.louder && std::isfinite(v.louder) ? v.louder : 0.f;
            const double gain = std::abs(double(v.gain)) * std::pow(10., std::clamp(double(randomDb), -96., 48.) / 20);
            const double loCents = std::isfinite(v.centMin) && std::isfinite(v.centMax) ? std::min(v.centMin, v.centMax) : 0;
            const double hiCents = std::isfinite(v.centMin) && std::isfinite(v.centMax) ? std::max(v.centMin, v.centMax) : 0;
            // Pitch changes the duration of both the sample and any preceding
            // silence queued on the source voice. Include unity for a rejected
            // XAudio2 frequency change and estimate earliest/latest overlap.
            const double slow = std::clamp(std::pow(2., loCents / 1200), 1. / 1024, 1.);
            const double fast = std::clamp(std::pow(2., (hiCents + .001) / 1200), 1., 2.);
            const double duration = v.measured.seconds / slow;
            const double delay = std::clamp(double(v.lag) + (std::isfinite(extraLag) ? extraLag : 0), 0., 60.);
            double begin = delay / fast, end = delay / slow + duration, copies = 1;
            if ((repeats || followed) && v.seamlessLoop()) {
                // A seamless loop is a single persistent source, regardless of pitch.
                end = std::numeric_limits<double>::infinity();
            } else if (repeats && !followed && v.recovery > 0 && std::isfinite(v.recovery) && v.times != 1) {
                // Conservative estimate for the overlapping tails of laps.
                // The runtime has a global cap of 160 live source voices.
                const double next = delay + v.recovery;
                begin = std::min(begin, next);
                copies = std::min(double(audio_detail::kMaxVoices), std::ceil(duration / v.recovery) + (delay > 0 && slow < 1 ? 1 : 0));
                if (v.times > 0) {
                    copies = std::min(copies, double(v.times));
                    end = std::max(end, delay + double(v.recovery) * (v.times - 1) + duration);
                }
                else end = std::numeric_limits<double>::infinity();
            }
            const double rms = v.measured.rms * gain;
            sweep.add(begin, end, v.measured.peak * gain * copies, rms * rms * copies);
        }
        const AudioLevels result = sweep.levels();
        if (extraLag == 0) cached = result;
        return result;
    }
    int most = 0;  // how many voices at once, and the oldest leaves; 0: any
};

// What the air and the walls take from a sound: two low passes and a high shelf. Hz and dB; from kClear up nothing is taken.
struct Muffle {
    static constexpr float kClear = 18000;
    float dull = kClear, low = kClear, high = kClear, gain = 0;
    bool clear() const { return dull >= kClear && low >= kClear && (high >= kClear || gain > -.1f); }
};
std::vector<float> muffled(const Variation& s, const Muffle& m);

class Sound {
public:
    Sound();
    ~Sound();
    bool init(std::string& error, AudioOutput output = AudioOutput::Game);
    // repeats: the sound's own repetition applies; the caller must stop it later
    void play(SoundEvent& e, float lag = 0, bool repeats = false, float gain = 1, AudioBus bus = AudioBus::Effects,
        AudioProfile profile = AudioProfile::Standard);
    // Changes what is already playing: how much of each voice of the event is heard, and its pitch.
    void shape(const SoundEvent& e, const std::vector<float>& gains, const std::vector<float>& cents, int which = 0);
    void playApart(SoundEvent& e, float volume);  // extra UI gain; still subject to the master, UI bus and limiter
    void stopLoops(const SoundEvent& e);  // only stops what loops; a sound that plays once finishes by itself
    // Sound at a point of the map: gain per voice by distance and direction.
    void playDistant(SoundEvent& e, const std::vector<std::vector<float>>& curves, float dist, const Direction& toward, const Muffle& muffle = {},
        AudioBus bus = AudioBus::Effects, AudioProfile profile = AudioProfile::Standard);
    // One long enough for who hears it to walk meanwhile: call follow on every frame. from: seconds of it that are already gone.
    // which: of several of the same sound, each one in its place.
    void playFollowed(SoundEvent& e, const std::vector<std::vector<float>>& curves, float dist, const Direction& toward, float from = 0, int which = 0);
    void follow(const SoundEvent& e, const std::vector<std::vector<float>>& curves, float dist, const Direction& toward, int which = 0);
    void stop(const SoundEvent& e);  // the sound tied to an action that ended
    void stop(const SoundEvent& e, int which);
    void setMix(const AudioMix& mix);  // set gains without advancing playback
    void update(const AudioMix& mix);  // call once per frame
    // What sounds in a place, held by who started it: 0 when it could not start. from: 0 to 1, where in it. The wave must outlive it.
    int startWave(const PackedWave& w, bool around, float from, float ratio, float gain, float side);
    void placeWave(int id, float gain, float side);
    bool isWaveOver(int id) const;
    void endWave(int id);
    // The HRTF, for the voices of a sound with a place that have it in the game. If it cannot be made, they keep the normal panning.
    bool canHrtf() const;
    void hrtf(bool on);  // as often as one likes, as mono
    bool hasHrtf() const;  // it is on and working
    void listen(const Vec3& ear, float yaw, float pitch);  // once per frame: the head turns while they sound
    void mono(bool on);  // half of each channel in both
    // Only for the tests: keeps what comes out, at full volume, and every play rolls the same. aloud: false, and nothing is heard.
    void record(float seconds, bool aloud);
    float recorded() const;  // seconds
    bool saveRecording(const std::filesystem::path& file);
    void muteAll();  // stops everything; call before releasing the sounds of a weapon or bot
    int sounding() const;
    float peak() const;  // highest level of the last mixed block, after the limiter
private:
    bool voice(SoundVoice& v, float gain, const Direction& toward, const SoundEvent* owner = nullptr, float lag = 0, bool repeats = false,
        AudioBus bus = AudioBus::Effects, const Muffle& muffle = {}, float initialDistance = 1, bool crossFadeIn = false);
    struct Data;
    std::unique_ptr<Data> d_;
};

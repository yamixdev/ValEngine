#include "engine/audio/audio_mix.h"
#include "engine/audio/sound.h"
#include "engine/audio/peak_limiter.h"
#include "game/settings/settings.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>

#define CHECK(x) do { if (!(x)) { std::cerr << "line " << __LINE__ << ": " << #x << '\n'; return 1; } } while (false)

int main() {
    {
        std::vector<int> active, removed;
        const auto destroy = [&](int id) { removed.push_back(id); };
        for (int id = 0; id < 160; ++id) active.push_back(id);
        audio_detail::makeRoom(active, [](int id) { return id == 72 || id == 159; }, destroy);
        CHECK(active.size() == 158 && active.front() == 0 && active.back() == 158);
        CHECK(removed.size() == 2 && removed[0] == 72 && removed[1] == 159);
        active.push_back(160);
        audio_detail::makeRoom(active, [](int) { return true; }, destroy);
        CHECK(active.size() == 159 && removed.size() == 2);
        active.push_back(161);
        audio_detail::makeRoom(active, [](int) { return false; }, destroy);
        active.push_back(162);
        CHECK(removed.size() == 3 && removed.back() == 0);
        CHECK(active.size() == 160 && active.front() == 1 && active.back() == 162);
    }
    for (int i = 0; i <= 100; ++i) {
        const float v = float(i) / 100;
        CHECK(sliderGain(v) <= v);
        if (i) CHECK(sliderGain(v) > sliderGain(float(i - 1) / 100));
    }
    CHECK(sliderGain(-1) == 0 && sliderGain(2) == 1);
    CHECK(sliderGain(std::numeric_limits<float>::quiet_NaN()) == 0);
    CHECK(sliderGain(.01f) < .000101f);
    AudioMix mix;
    CHECK(categoryGain(mix, AudioBus::Weapon) < categoryGain(mix, AudioBus::Effects));
    CHECK(categoryGain(mix, AudioBus::Ui) < categoryGain(mix, AudioBus::Effects));
    mix.effects = 0;
    CHECK(categoryGain(mix, AudioBus::Effects) == 0 && categoryGain(mix, AudioBus::Weapon) == 0);
    CHECK(categoryGain(mix, AudioBus::Voice) > 0);
    mix.ui = 0;
    CHECK(categoryGain(mix, AudioBus::Ui) == 0 && categoryGain(mix, AudioBus::Voice) > 0);
    mix.voice = 0;
    CHECK(categoryGain(mix, AudioBus::Voice) == 0);
    // Master applies to every independent output, including rhythm/editor media. Budget for simultaneous peaks.
    mix.master = 0;
    CHECK(outputGain(mix.master, AudioOutput::Game) == 0 && outputGain(mix.master, AudioOutput::Menu) == 0 && musicGain(mix.master, 1) == 0);
    CHECK(musicGain(1, 0) == 0);
    CHECK(outputGain(1, AudioOutput::Game) + outputGain(1, AudioOutput::Menu) + musicGain(1, 1) < 1);
    CHECK(std::abs(musicGain(.5f, .5f) * 16 - musicGain(1, 1)) < .00001f);
    // Persist the new sliders and keep the old volume value/default categories for legacy files.
    const std::string file = "audio_mix_test_settings.ini";
    struct Cleanup { const std::string& path; ~Cleanup() { std::error_code ec; std::filesystem::remove(path, ec); } } cleanup{file};
    { std::ofstream out(file); out << "volume=0.01\nmusic_volume=0.4\n"; CHECK(out.good()); }
    Settings old;
    CHECK(loadSettings(old, file));
    CHECK(std::abs(old.volume - .01f) < .00001f && std::abs(old.musicVolume - .4f) < .00001f);
    CHECK(old.effectsVolume == 1 && old.uiVolume == 1 && old.voiceVolume == 1);
    old.effectsVolume = .2f; old.uiVolume = .3f; old.voiceVolume = .4f;
    CHECK(saveSettings(old, file));
    Settings fresh;
    CHECK(loadSettings(fresh, file));
    CHECK(std::abs(fresh.effectsVolume - .2f) < .00001f && std::abs(fresh.uiVolume - .3f) < .00001f && std::abs(fresh.voiceVolume - .4f) < .00001f);
    CHECK(std::abs(fresh.volume - .01f) < .00001f && std::abs(fresh.musicVolume - .4f) < .00001f);
    // Uniform category gain preserves spatial attenuation and the left/right ratio for synthetic samples.
    const float g = categoryGain(AudioMix{}, AudioBus::Effects) * outputGain(.5f, AudioOutput::Game);
    const float left = .2f * g, right = .1f * g, distantLeft = .05f * g;
    CHECK(std::abs(left / right - 2) < .00001f && std::abs(distantLeft / left - .25f) < .00001f);

    // Measure loud impulses and sustained tones differently, without ever
    // increasing a quiet asset or rebalancing the layers of an event.
    Variation pulse;
    pulse.rate = 48000;
    pulse.pcm.resize(4800);
    pulse.pcm[111] = -32768;
    Variation steady = pulse;
    std::fill(steady.pcm.begin(), steady.pcm.end(), short(32767));
    const auto impulse = measurePcm(pulse.pcm, pulse.channels, pulse.rate);
    const auto dense = measurePcm(steady.pcm, steady.channels, steady.rate);
    CHECK(impulse.peak == 1 && dense.peak > .999f && impulse.rms < .04f && dense.rms > .999f);
    std::vector<short> stereo(4800 * 2);
    for (size_t i = 1; i < stereo.size(); i += 2) stereo[i] = -32768;
    CHECK(measurePcm(stereo, 2, 48000).peak == 1 && measurePcm(stereo, 2, 48000).rms == 1);
    CHECK(measurePcm({}, 1, 48000).rms == 0);
    Variation resumed{2, 48000, std::vector<short>(96000)};
    const auto tail = playbackRegion(resumed, -.25f, false);
    CHECK(tail.first == 12000 && tail.length == 36000);
    CHECK(playbackRegion(resumed, -1, false).length == 0);
    const auto loop = playbackRegion(resumed, -3.25f, true);
    CHECK(loop.first == tail.first && loop.length == tail.length);
    CHECK(playbackRegion(resumed, 1, false).length == 48000);
    resumed.pcm.pop_back();
    CHECK(playbackRegion(resumed, 0, true).length == 0);

    // A two-pole filter overshoots a full-scale step. No clipping or channel
    // bleed may occur before the spatial gain and the linked guard.
    const auto low = muffled({2, 48000, stereo}, Muffle{2000});
    CHECK(low.size() == stereo.size());
    CHECK(low[33] < -1.04f && low[33] > -1.05f);
    for (size_t i = 0; i < low.size(); i += 2) CHECK(low[i] == 0);
    CHECK(eventTrim({impulse.peak, impulse.rms}, AudioBus::Weapon) > eventTrim({dense.peak, dense.rms}, AudioBus::Weapon));
    CHECK(eventTrim({.01f, .002f}, AudioBus::Weapon) == 1);
    CHECK(eventTrim({0, 0}, AudioBus::Effects) == 1);
    CHECK(eventTrim({.7f, .25f}, AudioBus::Weapon, AudioProfile::Handling) < eventTrim({.7f, .25f}, AudioBus::Weapon));
    CHECK(eventTrim({.7f, .25f}, AudioBus::Effects, AudioProfile::Impact) < eventTrim({.7f, .25f}, AudioBus::Effects));
    CHECK(eventTrim({2, 1}, AudioBus::Voice) == 1);
    CHECK(eventTrim({2, 1}, AudioBus::Weapon, AudioProfile::Preserve) == 1);
    for (size_t layers : {1u, 16u, 17u, 160u}) {
        AudioLevelSweep sweep(layers);
        for (size_t i = 0; i < layers; ++i) sweep.add(0, .1, .125, .0625);
        sweep.add(.1, .2, .125, .0625);
        const auto bound = sweep.levels();
        CHECK(bound.peak == float(layers) * .125f);
        CHECK(std::abs(bound.rms - .25f * std::sqrt(float(layers))) < .00001f);
    }

    SoundEvent event;
    SoundVoice v;
    v.gain = 1.5f;
    // An unusually strong variant must be accounted for even if it is not first.
    v.variations = {pulse, steady};
    event.voices = {v, v, v};
    event.measureLevels();
    const auto together = event.levels(false);
    CHECK(together.peak > 4.49f && together.rms > 2.59f);
    const float trim = eventTrim(together, AudioBus::Weapon);
    CHECK(0 < trim && trim < .2f);
    CHECK(together.peak * trim * categoryGain(AudioMix{}, AudioBus::Weapon) < .3f);
    // The single event coefficient preserves relative layers and spatial ratios.
    CHECK(std::abs((.25f * trim) / (.5f * trim) - .5f) < .00001f);
    CHECK(std::abs((.2f * trim * .1f) / (.2f * trim) - .1f) < .00001f);
    event.voices[1].lag = .2f;
    event.voices[2].lag = .4f;
    event.measureLevels();
    const auto apart = event.levels(false);
    CHECK(apart.peak < 1.51f && apart.rms < 1.51f);
    CHECK(eventTrim(apart, AudioBus::Weapon) > trim);
    // Imported gain variation metadata may arrive after PCM was read.
    event.voices[1].quieter = -2;
    event.voices[1].louder = 6;
    event.measureLevels();
    CHECK(event.levels(false).peak > 2.9f);
    // A repeating layer can overlap its own tail. Normal single-play estimates
    // stay distinct, and cache invalidation works after a sample is sliced.
    SoundEvent repeating;
    v.variations[1].pcm.resize(9600, short(32767));
    v.recovery = .06f;
    v.times = 4;
    repeating.voices = {v};
    repeating.measureLevels();
    CHECK(repeating.levels(true).peak > repeating.levels(false).peak * 2.5f);
    CHECK(std::abs(repeating.levels(false, true).peak - repeating.levels(false).peak) < .001f);
    repeating.voices[0].variations = {pulse};
    repeating.measureLevels();
    CHECK(repeating.levels(false).rms < .06f);
    repeating.voices[0].times = 0;
    repeating.voices[0].recovery = .1f;
    repeating.voices[0].centMin = repeating.voices[0].centMax = -1200;
    repeating.measureLevels();
    CHECK(repeating.voices[0].seamlessLoop());
    CHECK(std::abs(repeating.levels(true).peak - repeating.levels(false).peak) < .001f);

    SoundEvent pitched;
    v.variations = {steady};
    v.recovery = 0;
    v.times = 1;
    pitched.voices = {v, v};
    pitched.voices[1].lag = .18f;
    pitched.voices[1].centMin = pitched.voices[1].centMax = 1200;
    pitched.measureLevels();
    // The queued silence is pitched too: the second layer can begin at .09s.
    CHECK(pitched.levels(false).peak > 2.99f);
    CHECK(pitched.levels(false, false, .2f).peak > 2.99f);

    // Sample-domain guard: quiet sounds must remain identical, not receive
    // mastering makeup gain, and stereo balance cannot rotate on overload.
    PeakLimiter limiter;
    limiter.prepare(48000);
    const float quiet[]{.05f, -.025f, .20f, -.10f, -.5f, .25f};
    float clean[6]{};
    limiter.process(quiet, clean, 3, 2);
    for (size_t i = 0; i < 6; ++i) CHECK(clean[i] == quiet[i]);
    float transient[]{2.f, -1.f};
    limiter.process(transient, transient, 1, 2);
    CHECK(std::abs(transient[0] - PeakLimiter::kCeiling) < .00001f);
    CHECK(std::abs(transient[1] + PeakLimiter::kCeiling * .5f) < .00001f);
    const float afterPeak = limiter.gain();
    limiter.silence(2400);
    CHECK(limiter.gain() > afterPeak && limiter.gain() < 1.f);
    limiter.silence(48000);
    CHECK(limiter.gain() == 1.f);
    const float invalid[]{std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::denorm_min(),
        std::numeric_limits<float>::infinity(), -.25f};
    float sanitized[4]{};
    limiter.process(invalid, sanitized, 2, 2);
    CHECK(sanitized[0] == 0 && sanitized[1] == 0 && sanitized[2] == 0 && sanitized[3] == -.25f);
    // Processing the same signal as one or several buffers is equivalent.
    float signal[]{2, 1, .2f, -.1f, 4.f, -2.f, .3f, .15f};
    float one[8]{}, split[8]{};
    limiter.reset(); limiter.process(signal, one, 4, 2);
    limiter.reset(); limiter.process(signal, split, 1, 2); limiter.process(signal + 2, split + 2, 3, 2);
    for (size_t i = 0; i < 8; ++i) CHECK(one[i] == split[i] && std::abs(one[i]) <= PeakLimiter::kCeiling);
    for (const unsigned rate : {48000u, 96000u, 192000u}) {
        limiter.prepare(rate);
        std::vector<float> sustained(rate, .125f);
        sustained[0] = 2;
        limiter.process(sustained.data(), sustained.data(), sustained.size(), 1);
        CHECK(limiter.gain() == 1 && sustained.back() == .125f);
    }
}

#include "engine/audio/audio_mix.h"
#include "game/settings/settings.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>

#define CHECK(x) do { if (!(x)) { std::cerr << "line " << __LINE__ << ": " << #x << '\n'; return 1; } } while (false)

int main() {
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
}

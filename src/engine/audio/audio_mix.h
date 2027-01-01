#pragma once
#include "engine/audio/audio_levels.h"
#include <cmath>
#include <cstddef>
#include <algorithm>

// A perceptual slider taper, with an actual mute and usable resolution at the low end.
inline float sliderGain(float value) {
    if (!std::isfinite(value)) return 0;
    value = std::clamp(value, 0.f, 1.f);
    return value * value;
}

enum class AudioBus { Effects, Weapon, Ui, Voice, Count };
enum class AudioProfile { Standard, Handling, Impact, Preserve };
enum class AudioOutput { Game, Menu };
struct AudioMix {
    float master = .5f, effects = 1, ui = 1, voice = 1;
};

inline float categoryGain(const AudioMix& m, AudioBus bus) {
    switch (bus) {
    case AudioBus::Effects: return .8f * sliderGain(m.effects);
    case AudioBus::Weapon: return .4f * sliderGain(m.effects); // close, loud player weapons; leave distant cues intact
    case AudioBus::Ui: return .4f * sliderGain(m.ui);
    case AudioBus::Voice: return .7f * sliderGain(m.voice);
    default: return 0;
    }
}

// Calibrated source-event ceilings, before user/category volume and spatial
// attenuation. These are engineering starting points for this game's mix,
// not universal loudness standards. Lower handling/impact ceilings prevent
// these close cues competing with shots, while the broader effects profile
// retains the range of positional cues. No quiet sound is ever boosted.
inline AudioLevels eventCeiling(AudioBus bus, AudioProfile profile) {
    if (profile == AudioProfile::Preserve || bus == AudioBus::Voice) return {0, 0};
    switch (bus) {
    case AudioBus::Weapon: return profile == AudioProfile::Handling ? AudioLevels{.32f, .079f} : AudioLevels{.63f, .178f};
    case AudioBus::Effects: return profile == AudioProfile::Impact ? AudioLevels{.28f, .10f} : AudioLevels{.55f, .20f};
    case AudioBus::Ui: return {.35f, .10f};
    default: return {0, 0};
    }
}

inline float eventTrim(AudioLevels levels, AudioBus bus, AudioProfile profile = AudioProfile::Standard) {
    const AudioLevels cap = eventCeiling(bus, profile);
    if (cap.peak <= 0 || cap.rms <= 0) return 1;
    if (!std::isfinite(levels.peak) || !std::isfinite(levels.rms)) return 0;
    return std::min({1.f, levels.peak > cap.peak ? cap.peak / levels.peak : 1.f,
        levels.rms > cap.rms ? cap.rms / levels.rms : 1.f});
}

// A conservative budget after the XAudio limiter, to leave room for the independent
// menu engine and Media Foundation music output. All outputs share the same master taper.
inline float outputGain(float master, AudioOutput output) {
    return sliderGain(master) * (output == AudioOutput::Menu ? .18f : .55f);
}
inline float musicGain(float master, float music) {
    return sliderGain(master) * sliderGain(music) * .22f;
}

#pragma once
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

// A conservative budget after the XAudio limiter, to leave room for the independent
// menu engine and Media Foundation music output. All outputs share the same master taper.
inline float outputGain(float master, AudioOutput output) {
    return sliderGain(master) * (output == AudioOutput::Menu ? .18f : .55f);
}
inline float musicGain(float master, float music) {
    return sliderGain(master) * sliderGain(music) * .22f;
}

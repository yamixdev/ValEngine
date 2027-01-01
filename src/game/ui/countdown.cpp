#include "game/ui/countdown.h"
#include <algorithm>
#include <cmath>
#include <utility>

void Countdown::load(const SoundEvent& whole) {
    for (size_t k = 0; k < beeps_.size(); k++) {
        beeps_[k] = whole;
        for (SoundVoice& voice : beeps_[k].voices)
            for (Variation& v : voice.variations) {
                const size_t second = size_t(v.rate) * size_t(v.channels), from = std::min(k * second, v.pcm.size());
                v.pcm = {v.pcm.begin() + std::ptrdiff_t(from), v.pcm.begin() + std::ptrdiff_t(std::min(from + second, v.pcm.size()))};
            }
        beeps_[k].measureLevels();
    }
}

void Countdown::update(Sound& sound, double left) {
    const int second = std::max(int(std::ceil(left)), 0);
    if (second > kSeconds || second == std::exchange(last_, second)) return;
    sound.play(beeps_[size_t(kSeconds) - size_t(second)], 0, false, 1, AudioBus::Ui);
}

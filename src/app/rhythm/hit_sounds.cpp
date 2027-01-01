#include "app/rhythm/hit_sounds.h"
#include <algorithm>
#include <cmath>

namespace {
    constexpr double kTurn = 6.283185307179586;

    // A tone whose pitch slides from `from` to `to` (Hz) in about `slide` seconds and fades in about `fade` seconds.
    double tone(double t, double from, double to, double slide, double fade) {
        const double turns = to * t + (from - to) * slide * (1 - std::exp(-t / slide));
        return std::sin(kTurn * turns) * std::exp(-t / fade);
    }

    double pop(double t) { return tone(t, 1100, 380, .012, .028); }
    double tick(double t) { return tone(t, 2400, 2000, .004, .009); }
    double drum(double t) { return tone(t, 260, 70, .025, .09); }

    struct Kind {
        const char* name;
        double (*wave)(double t);  // -1 to 1, t in seconds; null: the hit sounds of the bots
    };
    // New ones go at the end: the settings store the position.
    constexpr Kind kKinds[] = {{"Pop", pop}, {"Tick", tick}, {"Drum", drum}, {"Headshot", nullptr}};

    constexpr int kRate = 48000;
    constexpr double kLasts = .4, kAttack = .001;  // s; the attack avoids a click at the start
    constexpr float kOkCents = -500, kOkGain = .6f;  // an ok is the same sound, lower and softer

    SoundEvent make(const Kind& kind, float cents, float gain) {
        Variation v;
        v.rate = kRate;
        v.pcm.resize(size_t(kRate * kLasts));
        for (size_t i = 0; i < v.pcm.size(); i++) {
            const double t = double(i) / kRate, edges = std::min({1., t / kAttack, (kLasts - t) / .02});
            v.pcm[i] = short(std::clamp(kind.wave(t) * edges, -1., 1.) * 32000);
        }
        SoundVoice voice;
        voice.gain = gain;
        voice.centMin = voice.centMax = cents;
        voice.variations.push_back(std::move(v));
        SoundEvent e;
        e.name = kind.name;
        e.voices.push_back(std::move(voice));
        return e;
    }
}

HitSounds::HitSounds() {
    for (const Kind& k : kKinds) made_.push_back(k.wave ? Pair{make(k, 0, 1), make(k, kOkCents, kOkGain)} : Pair{});
}

int HitSounds::count() { return int(std::size(kKinds)); }

const char* HitSounds::name(int which) { return kKinds[size_t(std::clamp(which, 0, count() - 1))].name; }

void HitSounds::play(Sound& sound, int which, Judgement judgement, float volume, std::vector<SoundEvent>& game) {
    if (judgement == Judgement::None || judgement == Judgement::Miss || volume <= 0) return;
    const size_t k = size_t(std::clamp(which, 0, count() - 1));
    const bool perfect = judgement == Judgement::Perfect;
    if (kKinds[k].wave) sound.playApart(perfect ? made_[k].perfect : made_[k].ok, sliderGain(volume));
    else if (game.size() > 1) sound.playApart(game[perfect ? 1 : 0], sliderGain(volume));
}

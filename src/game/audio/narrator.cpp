#include "game/audio/narrator.h"
#include "engine/core/file_reader.h"
#include "engine/render/model.h"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <utility>

void Narrator::use(const std::string& agent) {
    agent_ = agent;
    load(kAnnouncer);
    load(agent);
}

void Narrator::load(const std::string& who) {
    if (who.empty() || voices_.contains(who) || loading_.contains(who)) return;
    if (const auto m = missing_.find(who); m != missing_.end() && time_ < m->second) return;
    missing_[who] = time_ + 1;
    std::error_code e;
    if (const auto file = fileOf(folder_, who); std::filesystem::exists(file, e)) loading_[who] = std::async(std::launch::async, read, file);
}

Narrator::Voice* Narrator::find(const std::string& who) const {
    const auto v = voices_.find(who);
    return v == voices_.end() ? nullptr : v->second.get();
}

void Narrator::update(double time) {
    time_ = time;
    std::erase_if(loading_, [&](auto& l) {
        if (l.second.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
        if (auto v = l.second.get()) voices_[l.first] = std::move(v);
        return true;
    });
}

// A broken file, or one of another version, is the same as none.
std::unique_ptr<Narrator::Voice> Narrator::read(const std::filesystem::path& file) try {
    FileReader l;
    if (!readWhole(file, l.b)) return nullptr;
    char mark[4];
    l.copy(mark, 4);
    if (std::memcmp(mark, kVersion, 4)) return nullptr;
    auto r = std::make_unique<Voice>();
    r->lines = readEvents(l);
    for (SoundEvent& s : r->lines) {
        s.speech = true;
        auto& curves = r->curves.emplace_back();
        for (SoundVoice& v : s.voices) {
            v.quieter = l.one<float>();
            v.louder = l.one<float>();
            l.copy(curves.emplace_back(41).data(), 41 * sizeof(float));
        }
    }
    return r;
} catch (const std::exception&) {
    return nullptr;
}

// How long the variation that was just drawn lasts, with the delay the game puts before it.
static float lasted(const SoundEvent& e) {
    float r = 0;
    for (const SoundVoice& v : e.voices)
        if (v.last >= 0 && size_t(v.last) < v.variations.size()) {
            const Variation& x = v.variations[size_t(v.last)];
            r = std::max(r, v.lag + float(x.pcm.size()) / float(x.channels * x.rate));
        }
    return r;
}

void Narrator::play(Sound& sound, Mouth& mouth, std::shared_ptr<SoundEvent> line, int priority, double lag) {
    if (time_ < mouth.until && &mouth != &announcer_) sound.stop(*mouth.line);
    line->speech = true;
    sound.play(*line, float(lag), false, 1, AudioBus::Voice);
    if (keepsList) played += std::to_string(time_ + lag) + (&mouth == &announcer_ ? " announcer " : " " + agent_ + ' ') + line->name + '\n';
    const double until = time_ + lag + lasted(*line);
    mouth = {std::move(line), until, priority};
}

void Narrator::speak(Sound& sound, std::shared_ptr<SoundEvent> line, int priority, bool waits, float delay, float patience) {
    if (time_ < player_.until && !interrupts(priority, player_.priority)) {
        if (patience > 0) waiting_ = {std::move(line), priority, waits, delay, time_ + patience};
        return;
    }
    play(sound, player_, std::move(line), priority, delay + (waits ? std::max(0., announcer_.until - time_) : 0));
}

void Narrator::say(Sound& sound, const Narration::Lines& lines) {
    if (waiting_ && time_ >= player_.until) {
        Waiting w = *std::exchange(waiting_, std::nullopt);
        speak(sound, std::move(w.line), w.priority, w.waits, w.delay);
    } else if (waiting_ && time_ > waiting_->until) waiting_.reset();
    for (const VoiceLine& l : lines) {
        Voice* v = find(l.announcer ? kAnnouncer : agent_);
        if (!v) continue;
        SoundEvent* line = nullptr;
        for (const std::string& m : l.moments) {
            const auto e = std::find_if(v->lines.begin(), v->lines.end(), [&](const SoundEvent& s) { return s.name == m; });
            if (e != v->lines.end()) {
                line = &*e;
                break;
            }
        }
        if (!line) continue;
        // a voice is never released: nothing to keep
        std::shared_ptr<SoundEvent> kept{std::shared_ptr<void>(), line};
        if (l.announcer || l.cuts) {
            // the announcer finishes what it is saying
            const double rest = l.announcer || l.waits ? std::max(0., announcer_.until - time_) : 0;
            play(sound, l.announcer ? announcer_ : player_, std::move(kept), l.priority, l.delay + rest);
        } else speak(sound, std::move(kept), l.priority, l.waits, l.delay, l.patience);
    }
}

void Narrator::deathOf(Sound& sound, const std::string& agent, float dist, const Direction& toward) {
    Voice* v = find(agent + kEnemy);
    if (!v) return;
    for (size_t i = 0; i < v->lines.size(); i++)
        if (v->lines[i].name == "death") {
            sound.playDistant(v->lines[i], v->curves[i], dist, toward, {}, AudioBus::Voice);
            if (keepsList) played += std::to_string(time_) + " enemy " + agent + " death\n";
        }
}

void Narrator::silence(Sound& sound) {
    waiting_.reset();
    for (Mouth* m : {&announcer_, &player_}) {
        if (m->line) sound.stop(*m->line);
        *m = {};
    }
}

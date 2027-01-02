// Where sounds come from, the HRTF and the settings of the output.
#include "engine/audio/ambisonics.h"
#include "game/settings/settings.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) failures++;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

static bool is(const Direction& d, float right, float up, float ahead) {
    return std::fabs(d.right - right) < 1e-4f && std::fabs(d.up - up) < 1e-4f && std::fabs(d.ahead - ahead) < 1e-4f;
}

static Settings read(const char* text) {
    const auto file = std::filesystem::temp_directory_path() / L"val_sound_tests.ini";
    std::ofstream(file) << text;
    Settings s;
    loadSettings(s, file.string());
    std::error_code e;
    std::filesystem::remove(file, e);
    return s;
}

// What the library of Resonance Audio itself gives for a click from each side, left and right, at these samples of it.
constexpr size_t kAt[6] = {12, 20, 32, 48, 90, 240};
const struct { const char* name; Direction from; float left[6], right[6]; } kClicks[] = {
    {"ahead", {0, 0, 1}, {-0.002974f, -0.046563f, 0.147920f, 0.023331f, -0.010209f, -0.000622f}, {-0.002974f, -0.046563f, 0.147920f, 0.023331f, -0.010209f, -0.000622f}},
    {"behind", {0, 0, -1}, {-0.002642f, -0.095283f, 0.108421f, -0.000654f, -0.006756f, -0.000707f}, {-0.002642f, -0.095283f, 0.108421f, -0.000654f, -0.006756f, -0.000707f}},
    {"right", {1, 0, 0}, {0.002628f, -0.046132f, -0.019171f, 0.001866f, -0.014753f, -0.001039f}, {-0.065861f, 0.251151f, -0.065961f, -0.028876f, -0.008872f, -0.000501f}},
    {"left", {-1, 0, 0}, {-0.065861f, 0.251151f, -0.065961f, -0.028876f, -0.008872f, -0.000501f}, {0.002628f, -0.046132f, -0.019171f, 0.001866f, -0.014753f, -0.001039f}},
    {"above", {0, 1, 0}, {-0.000275f, -0.044374f, 0.078158f, 0.053926f, -0.009735f, -0.000855f}, {-0.000275f, -0.044374f, 0.078158f, 0.053926f, -0.009735f, -0.000855f}},
    {"below", {0, -1, 0}, {-0.002106f, -0.044435f, -0.037507f, 0.006623f, -0.008271f, -0.000855f}, {-0.002106f, -0.044435f, -0.037507f, 0.006623f, -0.008271f, -0.000855f}},
    {"skew", {-0.5f, 0.3f, 0.7f}, {-0.022484f, -0.005791f, 0.067436f, 0.012336f, -0.009789f, -0.000754f}, {0.000334f, -0.000376f, 0.086830f, 0.038121f, -0.014027f, -0.000818f}},
};

// The 256 samples after a click, asked for in blocks of this size.
static std::vector<float> click(const Direction& from, size_t block) {
    const auto sphere = encode(from);
    HeadDecoder head;
    std::vector<float> in(block * kSphere), out(block * 2), all;
    std::copy(sphere.begin(), sphere.end(), in.begin());
    while (all.size() < 2 * 256) {
        head.run(all.empty() ? in.data() : nullptr, out.data(), block);
        all.insert(all.end(), out.begin(), out.end());
    }
    return all;
}

static void testHead() {
    for (const auto& c : kClicks) {
        bool ok = true;
        for (const size_t block : {size_t(1), size_t(441), size_t(480), size_t(1500)}) {
            const auto v = click(c.from, block);
            for (size_t i = 0; i < 6; i++) ok = ok && std::fabs(v[2 * kAt[i]] - c.left[i]) < 2e-6f && std::fabs(v[2 * kAt[i] + 1] - c.right[i]) < 2e-6f;
        }
        check(ok, (std::string("as Resonance Audio: ") + c.name).c_str());
    }
    bool mirror = true;
    for (float a = -3; a < 3; a += .37f) {
        const auto one = click({std::sin(a), .4f, std::cos(a)}, 480), two = click({-std::sin(a), .4f, std::cos(a)}, 480);
        for (size_t i = 0; i < 256; i++) mirror = mirror && std::fabs(one[2 * i] - two[2 * i + 1]) < 1e-6f;
    }
    check(mirror, "what one ear hears from a side, the other one hears from the other");
    const auto inside = encode({});
    check(inside[0] == 1 && std::all_of(inside.begin() + 1, inside.end(), [](float v) { return v == 0; }), "inside the head, from everywhere");
    HeadDecoder head;
    std::vector<float> in(480 * kSphere), out(480 * 2);
    check(!head.run(nullptr, out.data(), 480), "without sound it rests");
    in[479 * kSphere] = 1;
    check(head.run(in.data(), out.data(), 480) && head.run(nullptr, out.data(), 480) && !head.run(nullptr, out.data(), 480)
        && std::all_of(out.begin(), out.end(), [](float v) { return v == 0; }), "what is left comes out after the end, and then it rests");
}

int main() {
    constexpr float kQuarter = 1.57079633f;
    const Vec3 ear{100, 200, 300};
    const auto from = [&](const Vec3& d, float yaw = 0, float pitch = 0) { return directionTo(ear + d, ear, yaw, pitch); };
    check(is(from({500, 0, 0}), 0, 0, 1) && is(from({-500, 0, 0}), 0, 0, -1), "ahead and behind");
    check(is(from({0, 500, 0}), 1, 0, 0) && is(from({0, -500, 0}), -1, 0, 0), "right and left");
    check(is(from({0, 0, 500}), 0, 1, 0) && is(from({0, 0, -500}), 0, -1, 0), "above and below");
    check(is(from({500, 0, 0}, kQuarter), -1, 0, 0), "turning right leaves it at the left");
    check(is(from({0, 0, 500}, .7f, kQuarter), 0, 0, 1) && is(from({500, 0, 0}, 0, kQuarter), 0, -1, 0), "looking up, what is above is ahead");
    check(is(from({0, 0, 0}), 0, 0, 0), "at the ear, nowhere");
    bool same = true, whole = true;
    for (float yaw = -3; yaw < 3; yaw += .37f)
        for (float pitch = -1.5f; pitch < 1.5f; pitch += .41f) {
            const Vec3 d{321, -123, 77};
            const Direction t = from(d, yaw, pitch);
            const float n = std::sqrt(dot(d, d));
            same = same && std::fabs(t.right - (-d.x * std::sin(yaw) + d.y * std::cos(yaw)) / n) < 1e-4f;
            whole = whole && std::fabs(t.right * t.right + t.up * t.up + t.ahead * t.ahead - 1) < 1e-4f;
        }
    check(same, "the side is the one of the panning, wherever the head is tilted");
    check(whole, "its length is 1");

    testHead();

    const Settings old = read("volume=0.3\n");
    check(old.effectsVolume == 1 && old.voiceVolume == 1, "an old file: as loud as before");
    check(old.volume == .3f && !old.usesHrtf() && !old.mono(), "an old file: HRTF off, stereo");
    check(read("hrtf=1\n").usesHrtf(), "HRTF on");
    check(read("hrtf=7\n").hrtf == 1 && read("hrtf=-3\n").hrtf == 0 && read("speaker_configuration=6\n").speakers == 1
        && read("speaker_configuration=-1\n").speakers == 0, "out of range, the nearest");
    check(!read("hrtf=oops\n").usesHrtf() && !read("speaker_configuration=nan\n").mono(), "what is not a number is left alone");
    const Settings loud = read("volume=0.3\nsound_effects_volume=0.4\nvoice_over_volume=7\n");
    check(loud.volume == .3f && loud.effectsVolume == .4f && loud.voiceVolume == 1, "each volume apart, and no more than 1");
    const Settings both = read("hrtf=1\nspeaker_configuration=1\n");
    check(both.mono() && both.hrtf == 1 && !both.usesHrtf(), "in mono the HRTF waits");
    const auto file = (std::filesystem::temp_directory_path() / L"val_sound_tests2.ini").string();
    Settings again;
    check(saveSettings(both, file) && loadSettings(again, file) && again.hrtf == 1 && again.speakers == 1, "saves and loads both");
    std::error_code e;
    std::filesystem::remove(file, e);
    std::printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}

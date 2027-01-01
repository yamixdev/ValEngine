#include "app/key_poll.h"
#include <algorithm>
#include <array>
#include <iostream>

int main() {
    int failures = 0;
    const auto check = [&](bool ok, const char* message) {
        if (!ok) { std::cerr << message << '\n'; ++failures; }
    };
    using Snapshot = std::array<bool, kKeyCount>;
    Snapshot physical{}, pressed{};
    std::array<int, kKeyCount> polls{};
    // Duplicate between two actions and a shortcut, two simultaneous modifiers, a mouse button and wheel/unused slots.
    std::array<std::array<int, 2>, 5> bindings{{{'W', 0}, {0xA0, 0xA3}, {1, 'W'}, {kWheelUp, kWheelDown}, {255, 0}}};
    const int shortcuts[] = {0x75, 'Z', 1, kWheelDown};
    auto frame = [&](bool active, bool all) {
        polls.fill(0);
        pollPhysicalKeys(pressed, bindings, shortcuts, active, all, [&](int k) {
            ++polls[static_cast<std::size_t>(k)];
            return physical[static_cast<std::size_t>(k)];
        });
        return std::count(polls.begin(), polls.end(), 1);
    };
    physical['W'] = physical[0xA0] = physical[0xA3] = physical[1] = physical['Z'] = physical[0x75] = physical['J'] = true;
    pressed[kWheelDown] = true; // accumulated WM_MOUSEWHEEL is not a physical key
    check(frame(true, false) == 6, "gameplay must poll each distinct physical binding/shortcut once");
    check(pressed['W'] && pressed[0xA0] && pressed[0xA3] && pressed[1], "held keyboard/mouse chord lost");
    check(pressed['Z'] && pressed[0x75], "editor shortcut on the frame that toggles the editor lost");
    check(!pressed['J'] && !polls['J'] && !polls[0] && !polls[255] && !polls[kWheelDown] && pressed[kWheelDown], "polled unconsumed key or modified wheel state");
    check(std::all_of(polls.begin(), polls.end(), [](int n) { return n <= 1; }), "duplicate OS query");
    check(frame(true, true) == 254 && pressed['J'], "rebind/UI must see every physical key, even unbound");
    check(frame(false, true) == 0 && !pressed['W'] && !pressed['J'] && !pressed[1], "focus loss/test mode must release physical state without OS calls");
    physical[0xA0] = false;
    check(frame(true, false) == 6 && pressed['W'] && !pressed[0xA0] && pressed[0xA3], "held keys on focus regain or modifier release lost");
    bindings[0] = {'J', 0};
    bindings[2][1] = 0;
    frame(true, false);
    check(pressed['J'] && !pressed['W'] && !polls['W'], "rebinding kept the old key or missed currently held new key");
    physical['J'] = false;
    frame(true, false);
    check(!pressed['J'], "release lost");
    if (!failures) std::cout << "Key polling: gameplay, shortcuts, duplicates, capture, focus, rebinding, release and wheel passed\n";
    return failures != 0;
}

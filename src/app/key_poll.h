// One physical snapshot for bindings and fixed shortcuts. Wheel and scripted input have their own sources.
#pragma once
#include "game/settings/keys.h"
#include <bitset>
#include <span>

template <class Read>
void pollPhysicalKeys(std::array<bool, kKeyCount>& down, std::span<const std::array<int, 2>> bindings,
                      std::span<const int> shortcuts, bool active, bool all, Read&& read) {
    constexpr int limit = 255;  // physical virtual-key codes are 1..254
    std::bitset<limit> wanted;
    if (active && !all) {
        const auto mark = [&](int k) { if (k > 0 && k < limit) wanted.set(static_cast<std::size_t>(k)); };
        for (const auto& slots : bindings)
            for (int k : slots) mark(k);
        for (int k : shortcuts) mark(k);
    }
    for (int k = 1; k < limit; ++k)
        down[static_cast<std::size_t>(k)] = active && (all || wanted[static_cast<std::size_t>(k)]) && read(k);
}

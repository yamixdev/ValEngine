#pragma once
#include <string_view>

namespace loc {
enum class Preference { System, English, Russian };
constexpr Preference parse(std::string_view value) {
    return value == "ru" ? Preference::Russian : value == "en" ? Preference::English : Preference::System;
}
constexpr const char* code(Preference value) {
    return value == Preference::Russian ? "ru" : value == Preference::English ? "en" : "system";
}
constexpr bool useRussian(Preference value, bool systemRussian) {
    return value == Preference::Russian || (value == Preference::System && systemRussian);
}
} // namespace loc

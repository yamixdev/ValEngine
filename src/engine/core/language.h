#pragma once
#include <string_view>

// Keep concrete languages in menu order. System is a saved preference, never an active catalog.
enum class Language { English, Chinese, Portuguese, Spanish, French, Russian, System, Count };

namespace loc {
using Preference = Language;
Preference parse(std::string_view value);   // unsupported settings return to the system preference
constexpr bool useRussian(Preference value, bool systemRussian) {
    return value == Preference::Russian || (value == Preference::System && systemRussian);
}
} // namespace loc

#include "app/locale.h"
#include "engine/core/utf8.h"
#include <windows.h>
#include "game/ui/language.h"
#include <fstream>
#include <limits>

namespace loc {
void apply(Preference preference) {
    apply(preference, PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_RUSSIAN);
}
void apply(Preference preference, bool systemRussian) {
    setLanguage(preference == Preference::System ? (systemRussian ? Preference::Russian : Preference::English) : preference);
}
Preference readPreference(const std::filesystem::path& settingsPath) {
    // The thin launcher can show an error before the game loads its full settings.
    std::ifstream in(settingsPath);
    Preference result = Preference::System;
    std::string line;
    for (bool first = true; std::getline(in, line); first = false) {
        if (first) utf8::stripBom(line);
        if (line.starts_with("language=")) result = parse(std::string_view(line).substr(9));
    }
    return result;
}
bool russian() { return inRussian(); }
const char* tr(const char* english) { return ::tr(english); }
std::string tr(std::string_view english) {
    if (const char* value = translationFor(english)) return value;
    return std::string(english);
}
std::string keyLabel(std::string_view name) {
    if (russian()) {
        if (name == "Left") return "Стрелка влево";
        if (name == "Right") return "Стрелка вправо";
        if (name == "Down") return "Стрелка вниз";
    }
    return tr(name);
}
std::string count(int n, const char* singular, const char* plural,
                  const char* oneRu, const char* fewRu, const char* manyRu) {
    // Only the last two digits matter; take abs(remainder) rather than abs(INT_MIN).
    const int tail = n % 100 < 0 ? -(n % 100) : n % 100;
    const int last = tail % 10;
    const char* unit = n == 1 || n == -1 ? singular : plural;
    if (russian()) unit = tail >= 11 && tail <= 14 ? manyRu : last == 1 ? oneRu
                          : last >= 2 && last <= 4 ? fewRu : manyRu;
    if (!russian() && !inEnglish()) {
        // Upstream tables often include the space with a counting suffix.
        const char* preferred = inChinese() ? singular : unit;
        for (const char* key : {preferred, singular}) {
            if (const char* suffix = translationFor(std::string(" ") + key)) return std::to_string(n) + suffix;
            if (const char* translated = translationFor(key)) return std::to_string(n) + " " + translated;
            if (key == singular) break;
        }
    }
    return std::to_string(n) + " " + unit;
}
std::string crosshairLine(const char* side, const char* property) {
    if (const char* full = translationFor(std::string(side) + property)) return full;
    return std::string(::tr(side)) + ::tr(property);
}
std::string goalText(int kills) {
    if (russian()) return count(kills, "kill", "kills", "убийство", "убийства", "убийств") + " до победы";
    return std::to_string(kills) + ::tr(" kills to win");
}
std::string botDifficulty(const char* rank) {
    if (russian()) return std::string("сложность ботов: ") + ::tr(rank) + ", ";
    return std::string(::tr(rank)) + ::tr(" bots, ");
}
std::wstring wide(std::string_view utf8) {
    if (utf8.empty() || utf8.size() > size_t((std::numeric_limits<int>::max)())) return {};
    const int bytes = static_cast<int>(utf8.size());
    const int length = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), bytes, nullptr, 0);
    if (length <= 0) return {};
    std::wstring out(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), bytes, out.data(), length);
    return out;
}
}

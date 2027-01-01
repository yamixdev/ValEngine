#include "app/locale.h"
#include "engine/core/utf8.h"
#include <windows.h>
#include <atomic>
#include <fstream>
#include <limits>
#include <unordered_map>

namespace loc {
namespace {
std::atomic<bool> inRussian{false};
const char* find(std::string_view key) {
    static const std::unordered_map<std::string_view, const char*> catalog{
#define VE_TEXT(en, ru) {en, ru},
#include "app/locale_core.inc"
#include "app/locale_errors.inc"
#include "app/locale_setup.inc"
#include "app/locale_menu.inc"
#include "app/locale_play.inc"
#include "app/locale_audio.inc"
#include "app/locale_game.inc"
#undef VE_TEXT
    };
    const auto it = catalog.find(key);
    return it != catalog.end() ? it->second : nullptr;
}
}
void apply(Preference preference) {
    apply(preference, PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_RUSSIAN);
}
void apply(Preference preference, bool systemRussian) {
    inRussian.store(useRussian(preference, systemRussian), std::memory_order_relaxed);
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
bool russian() { return inRussian.load(std::memory_order_relaxed); }
const char* tr(const char* english) {
    if (english && russian())
        if (const char* value = find(english)) return value;
    return english;
}
std::string tr(std::string_view english) {
    if (russian())
        if (const char* value = find(english)) return value;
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
    return std::to_string(n) + " " + unit;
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

#pragma once
#include "engine/core/language.h"
#include <filesystem>
#include <string>
#include <string_view>

namespace loc {
// Apply before creating any UI, and on changes. System follows the Windows display language, not its region or keyboard.
void apply(Preference preference);
void apply(Preference preference, bool systemRussian);
Preference readPreference(const std::filesystem::path& settingsPath);
bool russian();
// Translate application-owned display text only. Paths, names, protocol values and user content do not pass through here.
const char* tr(const char* english);
std::string tr(std::string_view english);
std::string keyLabel(std::string_view name);
std::string crosshairLine(const char* side, const char* property);
std::string goalText(int kills);
std::string botDifficulty(const char* rank);
std::string count(int n, const char* singular, const char* plural,
                  const char* oneRu, const char* fewRu, const char* manyRu);
std::wstring wide(std::string_view utf8);
}

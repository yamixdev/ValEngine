#include "game/ui/language.h"
#include <unordered_map>

namespace {
    constexpr Translation kChinese[]{
#include "game/ui/locales/zh-CN.inc"
    };

    constexpr Translation kPortuguese[]{
#include "game/ui/locales/pt-BR.inc"
    };
    constexpr Translation kSpanish[]{
#include "game/ui/locales/es.inc"
    };
    constexpr Translation kFrench[]{
#include "game/ui/locales/fr.inc"
    };

    constexpr Translation kRussian[]{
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
    constexpr Locale locales[]{
        {"en-US", "English", {}},
        {"zh-CN", "简体中文", kChinese},
        {"pt-BR", "Português (Brasil)", kPortuguese},
        {"es", "Español", kSpanish},
        {"fr", "Français", kFrench},
        {"ru", "Русский", kRussian},
        {"system", "System", {}},
    };
    static_assert(std::size(locales) == size_t(Language::Count));

    // Background readers keep their original messages.
    thread_local Language active = Language::English;
    thread_local std::unordered_map<std::string_view, const char*> labels;
}

const Locale& localeInfo(Language choice) {
    if (choice < Language::English || choice >= Language::Count) choice = Language::English;
    return locales[int(choice)];
}

loc::Preference loc::parse(std::string_view tag) {
    std::string code(tag);
    for (char& c : code) {
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (c == '_') c = '-';
    }
    if (code == "2" || code == "zh-cn" || code == "zh-hans" || code == "zh-sg") return Language::Chinese;
    const std::string language = code.substr(0, code.find('-'));  // of any country
    if (language == "ru") return Language::Russian;
    if (language == "en") return Language::English;
    if (language == "pt") return Language::Portuguese;
    if (language == "es") return Language::Spanish;
    if (language == "fr") return Language::French;
    return Language::System;
}

Language languageFor(std::string_view tag) {
    const auto parsed = loc::parse(tag);
    return parsed == Language::System && tag != "system" ? Language::English : parsed;
}

void setLanguage(Language choice) {
    if (choice < Language::English || choice >= Language::System) choice = Language::English;
    if (choice == active) return;
    active = choice;
    labels.clear();
    const auto entries = localeInfo(choice).labels;
    labels.reserve(entries.size());
    for (const auto& [key, text] : entries) labels.emplace(key, text);
}

bool inRussian() { return active == Language::Russian; }
bool inEnglish() { return active == Language::English; }
bool inChinese() { return active == Language::Chinese; }

std::string trPlural(const char* singular, size_t n) {
    if (n == 1 || inChinese()) return tr(singular);
    std::string many = singular;
    if (many.empty()) return many;
    many += many.back() >= 'A' && many.back() <= 'Z' ? 'S' : 's';
    if (inEnglish()) return many;
    const auto found = labels.find(many);
    return found == labels.end() ? tr(singular) : found->second;
}

std::string upperCase(std::string text) {
    for (size_t i = 0; i < text.size(); i++) {
        const auto c = static_cast<unsigned char>(text[i]), before = static_cast<unsigned char>(i ? text[i - 1] : 0);
        if (c >= 'a' && c <= 'z') text[i] = char(c - 32);
        else if (before == 0xC3 && c >= 0xA0 && c <= 0xBE && c != 0xB7) text[i] = char(c - 32);  // from à to þ, without the division sign
        else if (before == 0xC5 && c == 0x93) text[i] = '\x92';  // œ
        else if (before == 0xD0 && c >= 0xB0 && c <= 0xBF) text[i] = char(c - 32); // а-п
        else if (before == 0xD1 && c >= 0x80 && c <= 0x8F) { text[i-1] = '\xD0'; text[i] = char(c + 32); } // р-я
        else if (before == 0xD1 && c == 0x91) { text[i-1] = '\xD0'; text[i] = '\x81'; } // ё
    }
    return text;
}

std::string trCount(const char* english, int count) {
    std::string text = tr(english);
    const auto pos = text.find("%d");
    if (pos != text.npos) text.replace(pos, 2, std::to_string(count));
    return text;
}

std::string doorPrompt(int seconds) {
    if (!seconds) return tr("TOGGLE DOOR");
    if (inRussian()) {
        const int tail = seconds % 100, last = seconds % 10;
        return "Доступно через " + std::to_string(seconds) +
            (tail >= 11 && tail <= 14 ? " секунд" : last == 1 ? " секунду" : last >= 2 && last <= 4 ? " секунды" : " секунд");
    }
    return trCount(seconds == 1 ? "Available in %d Second" : "Available in %d Seconds", seconds);
}

const char* translationFor(std::string_view english) {
    if (inEnglish()) return nullptr;
    const auto found = labels.find(english);
    return found == labels.end() ? nullptr : found->second;
}

const char* tr(const char* english) {
    if (english) if (const char* text = translationFor(english)) return text;
    return english;
}

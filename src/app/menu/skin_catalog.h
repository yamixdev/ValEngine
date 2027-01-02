#pragma once
#include "game/weapons/skins.h"
#include "game/ui/language.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

// Owns the catalog and its derived views together. Erasing/reloading the catalog also
// invalidates all derived pointers and filter results, even if the new list is the same size.
class SkinCatalog {
public:
    struct Family {
        std::string name;
        std::vector<const Skin*> looks; // null is the standard look
    };
    explicit SkinCatalog(std::vector<Skin> skins) : skins_(std::move(skins)) {}
    SkinCatalog(const SkinCatalog&) = delete;
    SkinCatalog& operator=(const SkinCatalog&) = delete;
    const std::vector<Skin>& skins() const { return skins_; }
    const std::vector<Family>& families() {
        if (!families_.empty()) return families_;
        std::unordered_map<std::string, size_t> groups;
        families_.push_back({"Standard", {nullptr}});
        byColor_[""] = 0;
        for (const Skin& s : skins_) {
            // Same stable original-label family key as Skin::family(), independent of translation.
            const std::string base = s.name.substr(0, s.name.find(" (Variant"));
            const auto [i, added] = groups.try_emplace(base, families_.size());
            if (added) families_.push_back({base, {}});
            families_[i->second].looks.push_back(&s);
            auto [at, fresh] = byColor_.try_emplace(s.color, i->second);
            if (!fresh) at->second = std::max(at->second, i->second); // last family, as before
        }
        return families_;
    }
    const Family& selected(std::string_view color) {
        const auto& all = families();
        const auto i = byColor_.find(color);
        return all[i == byColor_.end() ? 0 : i->second];
    }
    template<class Predicate>
    const std::vector<size_t>& filtered(std::string_view query, Predicate passes) {
        const auto& all = families();
        if (!filteredOnce_ || query != query_) {
            query_ = query;
            filteredOnce_ = true;
            filtered_.clear();
            for (size_t i = 0; i < all.size(); ++i)
                if (std::any_of(all[i].looks.begin(), all[i].looks.end(), [&](const Skin* s) { return passes(s ? s->name.c_str() : "Standard"); }))
                    filtered_.push_back(i);
        }
        return filtered_;
    }
    struct Match { size_t family; const Skin* skin; };
    bool queryChanged(std::string_view input) const { return !matchedOnce_ || input != matchQuery_; }
    template<class Predicate>
    const std::vector<Match>& matching(std::string_view input, std::string_view equipped, Language language, Predicate passes,
                                       std::string* selection = nullptr) {
        const auto& all = families();
        const bool changed = queryChanged(input) || language != matchLanguage_;
        if (changed || equipped != matchEquipped_) {
            matchedOnce_ = true;
            matchQuery_ = input;
            matchEquipped_ = equipped;
            matchLanguage_ = language;
            matches_.clear();
            bool selectedMatches = false;
            for (size_t i = 0; i < all.size(); ++i) {
                bool found = false;
                const Skin* preview = nullptr;
                for (const Skin* s : all[i].looks) {
                    if (!passes(s)) continue;
                    if (selection && (s ? s->color == *selection : selection->empty())) selectedMatches = true;
                    if (!found || (s && s->color == equipped)) preview = s;
                    found = true;
                }
                if (found) matches_.push_back({i, preview});
            }
            // A reloaded catalog has no previous query, even when the input widget
            // still contains the same text. Keep a matching variant chosen by hand.
            if (changed && selection && !selectedMatches && !matches_.empty()) {
                const Family& current = selected(*selection);
                const auto it = std::find_if(matches_.begin(), matches_.end(), [&](const Match& m) { return &all[m.family] == &current; });
                const Skin* look = (it == matches_.end() ? matches_.front() : *it).skin;
                *selection = look ? look->color : "";
            }
        }
        return matches_;
    }
private:
    std::vector<Skin> skins_;
    std::vector<Family> families_;
    std::map<std::string, size_t, std::less<>> byColor_;
    std::string query_;
    std::vector<size_t> filtered_;
    bool filteredOnce_ = false;
    std::vector<Match> matches_;
    std::string matchQuery_, matchEquipped_;
    Language matchLanguage_ = Language::Count;
    bool matchedOnce_ = false;
};

// Half-open range of tiles whose rows may intersect the viewport (row-major).
inline std::pair<size_t, size_t> skinVisibleRange(size_t total, float top, float first, float last, float side, float pitch) {
    const size_t begin = std::min(total, size_t(std::max(0.f, std::floor((first - top - side) / pitch) + 1)) * 3);
    const size_t end = std::min(total, size_t(std::max(0.f, std::ceil((last - top) / pitch))) * 3);
    return {begin, end};
}

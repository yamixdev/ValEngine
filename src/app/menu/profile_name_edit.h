#pragma once
#include <array>
#include <cstring>
#include <string_view>
#include <vector>

// The name is UTF-8 and imported names can be longer than the ordinary input
// limit. Never truncate a name to fit the input widget (or split a code point).
class ProfileNameEdit {
public:
    explicit ProfileNameEdit(std::string_view name) {
        if (name.size() >= small_.size()) long_.resize(name.size() + 1);
        if (!name.empty()) std::memcpy(data(), name.data(), name.size());
        data()[name.size()] = 0;
    }
    char* data() { return long_.empty() ? small_.data() : long_.data(); }
    size_t size() const { return long_.empty() ? small_.size() : long_.size(); }
private:
    std::array<char, 48> small_{};
    std::vector<char> long_;
};

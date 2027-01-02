// UTF-8 code points, not bytes or locale-dependent narrow characters.
#pragma once
#include <cstddef>
#include <cstring>
#include <string>
#include <string_view>

namespace utf8 {
    inline void stripBom(std::string& firstLine) {
        if (firstLine.starts_with("\xef\xbb\xbf")) firstLine.erase(0, 3);
    }

    inline constexpr char32_t replacement = 0xfffd;
    inline bool scalar(char32_t c) { return c <= 0x10ffff && !(c >= 0xd800 && c <= 0xdfff); }

    // Decode the next complete scalar, always advancing on malformed input.
    inline char32_t next(std::string_view& text) {
        if (text.empty()) return 0;
        const unsigned char lead = static_cast<unsigned char>(text.front());
        if (lead < 0x80) {
            text.remove_prefix(1);
            return lead;
        }
        const unsigned n = lead >= 0xc2 && lead <= 0xdf ? 2 : lead >= 0xe0 && lead <= 0xef ? 3
            : lead >= 0xf0 && lead <= 0xf4 ? 4 : 0;
        if (n && text.size() >= n) {
            char32_t c = lead & (0x7f >> n);
            unsigned k = 1;
            for (; k < n; ++k) {
                const unsigned char b = static_cast<unsigned char>(text[k]);
                if ((b & 0xc0) != 0x80) break;
                c = (c << 6) | (b & 63);
            }
            const char32_t minimum = n == 2 ? 0x80u : n == 3 ? 0x800u : 0x10000u;
            if (k == n && c >= minimum && scalar(c)) {
                text.remove_prefix(n);
                return c;
            }
        }
        text.remove_prefix(1);
        return replacement;
    }

    inline size_t count(std::string_view text) {
        size_t n = 0;
        while (!text.empty()) { next(text); ++n; }
        return n;
    }

    // Encode input as a whole code point or leave the C string untouched.
    inline bool append(char* text, size_t capacity, char32_t c) {
        if (!text || !capacity || c < 32 || (c >= 127 && c <= 159) || !scalar(c)) return false;
        size_t used = 0;
        while (used < capacity && text[used]) ++used;
        const unsigned n = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
        if (used == capacity || capacity - used <= n) return false;
        char bytes[4]{};
        if (n == 1) bytes[0] = static_cast<char>(c);
        else {
            for (unsigned i = n - 1; i > 0; --i) {
                bytes[i] = static_cast<char>(0x80 | (c & 63));
                c >>= 6;
            }
            bytes[0] = static_cast<char>((0xff << (8 - n)) | c);
        }
        std::memcpy(text + used, bytes, n);
        text[used + n] = 0;
        return true;
    }
}

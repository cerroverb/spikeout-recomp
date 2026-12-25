#pragma once

// Players' names, one rule for all of them (the account's, the Player name of a game without one, nicknames for friends): the
// lobby's (lobby/src/names.js, keep the two in step): capitals, numbers, space, - _ . and Japanese and Chinese letters, 12
// places at most, a Japanese or Chinese letter taking two. UTF-8.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace net::names {

constexpr std::size_t kWidth = 12;

// The letter at `at`, which moves past it (a byte that isn't UTF-8: 0, one byte on).
inline char32_t next(std::string_view s, std::size_t& at) {
    const auto b = static_cast<unsigned char>(s[at]);
    const std::size_t n = b < 0x80 ? 1 : b >> 5 == 6 ? 2 : b >> 4 == 14 ? 3 : b >> 3 == 30 ? 4 : 0;
    if (n == 1) return ++at, b;
    if (n == 0 || at + n > s.size()) return ++at, U'\0';
    char32_t c = b & (0xffu >> (n + 1));
    for (std::size_t i = 1; i < n; ++i) {
        const auto more = static_cast<unsigned char>(s[at + i]);
        if (more >> 6 != 2) return ++at, U'\0';
        c = c << 6 | (more & 0x3fu);
    }
    at += n;
    return c;
}

inline void put(std::string& s, char32_t c) {
    if (c < 0x80) s += static_cast<char>(c);
    else if (c < 0x800) s += static_cast<char>(0xc0 | c >> 6), s += static_cast<char>(0x80 | (c & 0x3f));
    else if (c < 0x10000) s += static_cast<char>(0xe0 | c >> 12), s += static_cast<char>(0x80 | (c >> 6 & 0x3f)), s += static_cast<char>(0x80 | (c & 0x3f));
    else
        s += static_cast<char>(0xf0 | c >> 18), s += static_cast<char>(0x80 | (c >> 12 & 0x3f)), s += static_cast<char>(0x80 | (c >> 6 & 0x3f)),
            s += static_cast<char>(0x80 | (c & 0x3f));
}

inline bool wide(char32_t c) { return c > 0x2e7f; }

// A letter a name may have, as it is kept (a small one its capital, a wide Latin one plain, a narrow katakana whole); 0: none.
inline char32_t kept(char32_t c) {
    if (c == 0x3000) c = ' ';                        // (the wide space)
    else if (c >= 0xff01 && c <= 0xff5e) c -= 0xfee0; // (the wide Latin letters an input method may give)
    else if (c >= 0xff66 && c <= 0xff9d)              // (the narrow katakana)
        c = U"ヲァィゥェォャュョッーアイウエオカキクケコサシスセソタチツテトナニヌネノハヒフヘホマミムメモヤユヨラリルレロワン"[c - 0xff66];
    if (c >= 'a' && c <= 'z') c -= 32;
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_' || c == '.') return c;
    // (々 〇, hiragana, katakana, the characters: those the menu's font has)
    const bool ours = c == 0x3005 || c == 0x3007 || (c >= 0x3041 && c <= 0x3096) || (c >= 0x30a1 && c <= 0x30fa) || c == 0x30fc ||
                      (c >= 0x3400 && c <= 0x4db5) || (c >= 0x4e00 && c <= 0x9fef);
    return ours ? c : 0;
}

// How many of the 12 places it takes.
inline std::size_t width(std::string_view s) {
    std::size_t n = 0;
    for (std::size_t at = 0; at < s.size();) n += wide(next(s, at)) ? 2 : 1;
    return n;
}

// Only what a name may have, one space at most between words, cut where it is full. `end`: the space at its end off too.
inline std::string clean(std::string_view s, bool end = true) {
    std::string out;
    std::size_t used = 0;
    char32_t last = ' ';
    for (std::size_t at = 0; at < s.size();) {
        char32_t raw = next(s, at);
        // (a voice mark on its own, after a narrow katakana, or a decomposed one: with the letter before)
        const bool ten = raw == 0xff9e || raw == 0x3099 || raw == 0x309b, maru = raw == 0xff9f || raw == 0x309a || raw == 0x309c;
        if (ten || maru) {
            const char32_t flat = last >= 0x30a1 ? last - 0x60 : last;
            const bool ha = flat >= 0x306f && flat <= 0x307b && (flat - 0x306f) % 3 == 0;
            const bool ka = (flat >= 0x304b && flat <= 0x3061 && flat % 2 == 1) || flat == 0x3064 || flat == 0x3066 || flat == 0x3068;
            const char32_t with = ha ? last + (ten ? 1 : 2) : ten && ka ? last + 1 : ten && flat == 0x3046 ? last + 0x4e : 0;
            if (with) out.resize(out.size() - 3), put(out, with), last = with;
            continue;
        }
        const char32_t c = kept(raw);
        if (!c || (c == ' ' && last == ' ')) continue;
        if (used + (wide(c) ? 2 : 1) > kWidth) break;
        put(out, c), used += wide(c) ? 2 : 1, last = c;
    }
    if (end && !out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

// Without its last letter.
inline void rub_out(std::string& s) {
    while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xc0) == 0x80) s.pop_back();
    if (!s.empty()) s.pop_back();
}

// How much is used, for the player: of 12 letters, or of 6 with a Japanese or Chinese one among them (`wide_page`: about to be).
inline std::string used_text(std::string_view s, bool wide_page = false) {
    const std::size_t n = width(s);
    for (std::size_t at = 0; at < s.size();) wide_page = wide(next(s, at)) || wide_page;
    return wide_page ? std::to_string((n + 1) / 2) + "/6" : std::to_string(n) + "/12";
}

} // namespace net::names

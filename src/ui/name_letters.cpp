#include "ui/name_letters.hpp"

#include "net/names.hpp"
#include "ui/assets.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>

namespace ui {

namespace {

// A character's ways, parts of the table's own bytes.
struct Han {
    std::string_view letter, pinyin, cangjie, kana;
    uint32_t rank; // (the same for a character's simplified and traditional forms)
    bool regular;  // (in Japan's own lists of letters)
    char kind;     // ('t', 's': in traditional or in simplified Chinese only; 'j': Japan's own form; 0: any)
};

const std::vector<Han>& table() {
    static const std::vector<Han> all = [] {
        std::vector<Han> v;
        const std::string_view s(reinterpret_cast<const char*>(assets::han_txt.data), assets::han_txt.size);
        uint32_t rank = 0;
        for (std::size_t at = 0; at < s.size();) {
            const std::size_t end = std::min(s.find('\n', at), s.size());
            std::string_view line = s.substr(at, end - at);
            at = end + 1;
            const bool again = !line.empty() && line[0] == '=';
            if (again) line.remove_prefix(1);
            else ++rank;
            char kind = 0;
            if (!line.empty() && static_cast<unsigned char>(line[0]) < 0x80) kind = line[0], line.remove_prefix(1); // (a char has no sign on ARM Linux)
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            std::array<std::string_view, 4> part;
            for (auto& p : part) {
                const std::size_t space = std::min(line.find(' '), line.size());
                p = line.substr(0, space);
                line.remove_prefix(std::min(space + 1, line.size()));
                if (p == "-") p = {};
            }
            const bool regular = part[3].starts_with('*');
            if (regular) part[3].remove_prefix(1);
            if (!part[0].empty()) v.push_back({part[0], part[1], part[2], part[3], rank, regular, kind});
        }
        return v;
    }();
    return all;
}

template <class F> void each(std::string_view list, F&& f) {
    while (!list.empty()) {
        const std::size_t comma = std::min(list.find(','), list.size());
        f(list.substr(0, comma));
        list.remove_prefix(std::min(comma + 1, list.size()));
    }
}

constexpr std::pair<std::string_view, std::string_view> kStarts[] = {
    {"zh", "ㄓ"}, {"ch", "ㄔ"}, {"sh", "ㄕ"}, {"b", "ㄅ"}, {"p", "ㄆ"}, {"m", "ㄇ"}, {"f", "ㄈ"}, {"d", "ㄉ"}, {"t", "ㄊ"}, {"n", "ㄋ"}, {"l", "ㄌ"},
    {"g", "ㄍ"}, {"k", "ㄎ"}, {"h", "ㄏ"}, {"j", "ㄐ"}, {"q", "ㄑ"}, {"x", "ㄒ"}, {"r", "ㄖ"}, {"z", "ㄗ"}, {"c", "ㄘ"}, {"s", "ㄙ"}};
constexpr std::pair<std::string_view, std::string_view> kEnds[] = {
    {"a", "ㄚ"}, {"o", "ㄛ"}, {"e", "ㄜ"}, {"ai", "ㄞ"}, {"ei", "ㄟ"}, {"ao", "ㄠ"}, {"ou", "ㄡ"}, {"an", "ㄢ"}, {"en", "ㄣ"}, {"ang", "ㄤ"}, {"eng", "ㄥ"},
    {"er", "ㄦ"}, {"ong", "ㄨㄥ"}, {"i", "ㄧ"}, {"ia", "ㄧㄚ"}, {"io", "ㄧㄛ"}, {"ie", "ㄧㄝ"}, {"iao", "ㄧㄠ"}, {"iu", "ㄧㄡ"}, {"ian", "ㄧㄢ"}, {"in", "ㄧㄣ"},
    {"iang", "ㄧㄤ"}, {"ing", "ㄧㄥ"}, {"iong", "ㄩㄥ"}, {"u", "ㄨ"}, {"ua", "ㄨㄚ"}, {"uo", "ㄨㄛ"}, {"uai", "ㄨㄞ"}, {"ui", "ㄨㄟ"}, {"uan", "ㄨㄢ"},
    {"un", "ㄨㄣ"}, {"uang", "ㄨㄤ"}, {"ueng", "ㄨㄥ"}, {"v", "ㄩ"}, {"ve", "ㄩㄝ"}, {"van", "ㄩㄢ"}, {"vn", "ㄩㄣ"}};

constexpr std::string_view kParts = "日月金木水火土竹戈十大中一弓人心手口尸廿山女田難卜"; // (three bytes each)

} // namespace

Region region() {
    static const Region here = [] {
        int count = 0;
        Region r = Region::japan;
        if (SDL_Locale** all = SDL_GetPreferredLocales(&count)) {
            for (int i = 0; i < count; ++i) {
                const std::string_view language = all[i]->language ? all[i]->language : "", country = all[i]->country ? all[i]->country : "";
                if (language == "ja") break;
                if (language == "ko") {
                    r = Region::korea;
                    break;
                }
                if (language == "zh" || language == "yue") {
                    r = country == "TW" ? Region::taiwan : country == "HK" || country == "MO" ? Region::hong_kong : Region::china;
                    break;
                }
            }
            SDL_free(all);
        }
        return r;
    }();
    return here;
}

std::string cangjie_part(char key) {
    if (key < 'A' || key > 'Y') return "";
    return std::string(kParts.substr(static_cast<std::size_t>(key - 'A') * 3, 3));
}

std::string bopomofo(const std::string& pinyin) {
    std::string s = pinyin, out;
    auto starts = [&](std::string_view with) { return s.compare(0, with.size(), with) == 0; };
    // (y and w stand for the i, u and ü that begin a syllable)
    if (starts("yu")) s = "v" + s.substr(2);
    else if (starts("yong")) s = "iong";
    else if (starts("yi")) s = s.substr(1);
    else if (s == "you") s = "iu";
    else if (starts("y")) s = "i" + s.substr(1);
    else if (starts("wu")) s = "u";
    else if (s == "wei") s = "ui";
    else if (s == "wen") s = "un";
    else if (starts("w")) s = "u" + s.substr(1);
    else
        for (const auto& [latin, sign] : kStarts)
            if (starts(latin)) {
                out = sign, s = s.substr(latin.size());
                if (latin == "j" || latin == "q" || latin == "x") {
                    if (s[0] == 'u') s[0] = 'v';
                } else if (s == "i" && (latin == "zh" || latin == "ch" || latin == "sh" || latin == "r" || latin == "z" || latin == "c" || latin == "s")) return out;
                break;
            }
    for (const auto& [latin, sign] : kEnds)
        if (s == latin) return out + std::string(sign);
    return "";
}

std::vector<Pick> chinese_picks(ChineseWay way, std::string_view keys, bool simplified) {
    if (keys.empty()) return {};
    struct Found {
        uint32_t order;
        const Han* han;
    };
    std::vector<Found> found;
    // (bopomofo: the pinyin syllables it can be, once for every character)
    std::vector<std::pair<std::string_view, bool>> sounds; // (and whole)
    if (way == ChineseWay::bopomofo) {
        static const std::vector<std::pair<std::string_view, std::string>> all = [] {
            std::vector<std::string_view> latin;
            for (const Han& h : table()) each(h.pinyin, [&](std::string_view p) { latin.push_back(p); });
            std::sort(latin.begin(), latin.end());
            latin.erase(std::unique(latin.begin(), latin.end()), latin.end());
            std::vector<std::pair<std::string_view, std::string>> v;
            for (const auto p : latin)
                if (std::string z = bopomofo(std::string(p)); !z.empty()) v.emplace_back(p, std::move(z));
            return v;
        }();
        for (const auto& [latin, sign] : all)
            if (sign.starts_with(keys)) sounds.emplace_back(latin, sign == keys);
    }
    for (const Han& h : table()) {
        if (h.kind == 'j' || h.kind == (simplified ? 't' : 's')) continue;
        int fit = 0; // (1: its beginning, 2: whole)
        if (way == ChineseWay::pinyin) {
            each(h.pinyin, [&](std::string_view p) { fit = std::max(fit, p == keys ? 2 : p.starts_with(keys) ? 1 : 0); });
        } else if (way == ChineseWay::bopomofo) {
            each(h.pinyin, [&](std::string_view p) {
                const auto at = std::lower_bound(sounds.begin(), sounds.end(), p, [](const auto& a, std::string_view b) { return a.first < b; });
                if (at != sounds.end() && at->first == p) fit = std::max(fit, at->second ? 2 : 1);
            });
        } else if (h.cangjie.empty()) {
            continue;
        } else if (way == ChineseWay::cangjie) {
            fit = h.cangjie == keys ? 2 : h.cangjie.starts_with(keys) ? 1 : 0;
        } else {
            const bool one = h.cangjie.size() == 1;
            if (h.cangjie.front() == keys.front()) fit = keys.size() == 1 ? (one ? 2 : 1) : !one && h.cangjie.back() == keys[1] ? 2 : 0;
        }
        if (fit) found.push_back({(fit == 2 ? 0 : 1u << 24) + h.rank, &h});
    }
    std::stable_sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.order < b.order; });
    std::vector<Pick> out;
    for (const Found& f : found) out.push_back({std::string(f.han->letter), 0});
    return out;
}

std::vector<Pick> kanji_picks(std::string_view name) {
    std::vector<std::size_t> from; // (where each letter of the kana at the end begins)
    for (std::size_t at = 0; at < name.size();) {
        const std::size_t here = at;
        const char32_t c = net::names::next(name, at);
        if ((c >= 0x3041 && c <= 0x3096) || (c == 0x30fc && !from.empty())) from.push_back(here);
        else from.clear();
    }
    std::vector<Pick> out;
    for (std::size_t i = 0; i < from.size(); ++i) {
        const std::string_view kana = name.substr(from[i]);
        std::vector<std::pair<uint32_t, const Han*>> found;
        for (const Han& h : table()) {
            uint32_t place = 0, order = 0;
            each(h.kana, [&](std::string_view k) {
                ++place;
                // (whole readings first, then those it begins, as names use them (ひろ: 広, read ひろい); Japan's own letters
                // before others; the most used first; one read so only now and then, far down its list, later)
                const bool whole = k == kana, begins = kana.size() >= 6 && k.starts_with(kana);
                if (!whole && !begins) return;
                const uint32_t o = 1 + h.rank + (place > 6 ? 3000 : 0) + (h.regular ? 0 : 1u << 16) + (whole ? 0 : 1u << 17);
                order = order ? std::min(order, o) : o;
            });
            if (order) found.emplace_back(order, &h);
        }
        std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& [order, h] : found)
            if (std::none_of(out.begin(), out.end(), [&, letter = h->letter](const Pick& p) { return p.letter == letter; })) out.push_back({std::string(h->letter), from.size() - i});
    }
    return out;
}

std::string next_kana(const std::string& name) {
    static constexpr std::u32string_view kKinds[] = {U"かが", U"きぎ", U"くぐ", U"けげ", U"こご", U"さざ", U"しじ", U"すず", U"せぜ", U"そぞ", U"ただ", U"ちぢ", U"つっづ", U"てで",
                                                     U"とど", U"はばぱ", U"ひびぴ", U"ふぶぷ", U"へべぺ", U"ほぼぽ", U"やゃ", U"ゆゅ", U"よょ", U"あぁ", U"いぃ", U"うぅゔ", U"えぇ", U"おぉ", U"わゎ"};
    std::string out = name;
    net::names::rub_out(out);
    std::size_t at = out.size();
    if (at == name.size()) return name;
    const char32_t c = net::names::next(name, at);
    const bool katakana = c >= 0x30a1 && c <= 0x30f6;
    const char32_t flat = katakana ? c - 0x60 : c;
    for (const auto kinds : kKinds)
        if (const std::size_t i = kinds.find(flat); i != std::u32string_view::npos) {
            net::names::put(out, kinds[(i + 1) % kinds.size()] + (katakana ? 0x60 : 0));
            return out;
        }
    return name;
}

} // namespace ui

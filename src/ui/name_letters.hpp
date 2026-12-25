#pragma once

// Japanese and Chinese letters for a controller's letter pages (friends_panel.cpp, Page::letters): what can be picked for
// what is typed. The characters and how each is typed: assets/names/han.txt (Unicode's Unihan; tools/han-table.mjs).

#include <string>
#include <string_view>
#include <vector>

namespace ui {

// The region this computer is set to, for how letters are drawn and which way to type Chinese comes first (another: Japan,
// or China if its languages have Chinese).
enum class Region { japan, korea, china, taiwan, hong_kong };
Region region();

// The ways to type Chinese: by the sound (pinyin; bopomofo, Taiwan's), by the parts (Cangjie; Quick, its first and last
// part only: Hong Kong's).
enum class ChineseWay { pinyin, bopomofo, cangjie, quick };
constexpr int kChineseWays = 4;

struct Pick {
    std::string letter;
    std::size_t takes = 0; // (how many letters at the name's end it takes the place of: kana)
};

// The characters `keys` can be: those it is whole for first, then those it begins, the most used first. The keys: small
// Latin letters (pinyin, ü a v), bopomofo, or capitals (Cangjie and Quick, a key each: cangjie_part shows them).
// `simplified`: without the letters only traditional Chinese has; else without those only simplified has (and never Japan's own).
std::vector<Pick> chinese_picks(ChineseWay way, std::string_view keys, bool simplified);
// Kanji for the hiragana at the end of a name: for the most of it first.
std::vector<Pick> kanji_picks(std::string_view name);
// A Cangjie key's part of a character: A 日 ... Y 卜 ("" for another key).
std::string cangjie_part(char key);
// A pinyin syllable in bopomofo ("" if it isn't one).
std::string bopomofo(const std::string& pinyin);
// The last kana made its next kind: か が, は ば ぱ, つ っ づ, や ゃ (the name unchanged if it has only one).
std::string next_kana(const std::string& name);

} // namespace ui

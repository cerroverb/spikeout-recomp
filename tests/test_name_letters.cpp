// The controller's Japanese and Chinese letters (ui/name_letters.hpp).
#include "test.hpp"
#include "ui/name_letters.hpp"

#include <algorithm>

using namespace ui;

static std::string first(const std::vector<Pick>& p, std::size_t n) {
    std::string s;
    for (std::size_t i = 0; i < std::min(n, p.size()); ++i) s += p[i].letter;
    return s;
}
static bool among(const std::vector<Pick>& p, const std::string& letter, std::size_t n) {
    return std::any_of(p.begin(), p.begin() + static_cast<std::ptrdiff_t>(std::min(n, p.size())), [&](const Pick& x) { return x.letter == letter; });
}

TEST_CASE("name letters: Chinese, four ways") {
    CHECK(among(chinese_picks(ChineseWay::pinyin, "chen", true), "陈", 9));
    CHECK(among(chinese_picks(ChineseWay::pinyin, "chen", false), "陳", 9));
    CHECK(among(chinese_picks(ChineseWay::pinyin, "zeng", false), "曾", 9));
    CHECK(among(chinese_picks(ChineseWay::pinyin, "nv", false), "女", 3));
    CHECK(among(chinese_picks(ChineseWay::bopomofo, "ㄔㄣ", false), "陳", 9));
    CHECK(among(chinese_picks(ChineseWay::bopomofo, "ㄏㄨㄤ", false), "黃", 9));
    CHECK_EQ(first(chinese_picks(ChineseWay::cangjie, "NLDW", false), 1), std::string("陳"));
    CHECK_EQ(first(chinese_picks(ChineseWay::cangjie, "O", false), 1), std::string("人"));
    CHECK(among(chinese_picks(ChineseWay::quick, "NW", false), "陳", 40));
    // (one kind of letters at a time; those both have always)
    CHECK(!among(chinese_picks(ChineseWay::pinyin, "chen", true), "陳", 999));
    CHECK(!among(chinese_picks(ChineseWay::pinyin, "chen", false), "陈", 999));
    CHECK(among(chinese_picks(ChineseWay::pinyin, "hou", false), "后", 9));
    CHECK(among(chinese_picks(ChineseWay::pinyin, "hou", false), "後", 9));
    CHECK(among(chinese_picks(ChineseWay::pinyin, "hou", true), "后", 9));
    CHECK(!among(chinese_picks(ChineseWay::pinyin, "hou", true), "後", 999));
    CHECK(among(chinese_picks(ChineseWay::pinyin, "ming", true), "明", 3));
    CHECK(among(chinese_picks(ChineseWay::pinyin, "ming", false), "明", 3));
    CHECK(!among(chinese_picks(ChineseWay::pinyin, "guang", false), "広", 999));
    CHECK(!among(chinese_picks(ChineseWay::pinyin, "chan", false), "産", 999));
    CHECK(chinese_picks(ChineseWay::pinyin, "xq", false).empty());
}

TEST_CASE("name letters: bopomofo from pinyin") {
    for (const auto& [latin, sign] : {std::pair{"zhi", "ㄓ"}, std::pair{"si", "ㄙ"}, std::pair{"xue", "ㄒㄩㄝ"}, std::pair{"ju", "ㄐㄩ"}, std::pair{"qiong", "ㄑㄩㄥ"},
                                      std::pair{"yi", "ㄧ"}, std::pair{"ying", "ㄧㄥ"}, std::pair{"you", "ㄧㄡ"}, std::pair{"yong", "ㄩㄥ"}, std::pair{"yuan", "ㄩㄢ"},
                                      std::pair{"wu", "ㄨ"}, std::pair{"wei", "ㄨㄟ"}, std::pair{"weng", "ㄨㄥ"}, std::pair{"lv", "ㄌㄩ"}, std::pair{"lin", "ㄌㄧㄣ"},
                                      std::pair{"dong", "ㄉㄨㄥ"}, std::pair{"er", "ㄦ"}, std::pair{"ya", "ㄧㄚ"}, std::pair{"wo", "ㄨㄛ"}})
        CHECK_EQ(bopomofo(latin), std::string(sign));
}

TEST_CASE("name letters: kanji and kana") {
    const auto sakura = kanji_picks("Aさくら");
    CHECK(among(sakura, "桜", 3));
    CHECK_EQ(sakura.empty() ? std::size_t{0} : sakura[0].takes, std::size_t{3});
    CHECK(among(kanji_picks("はる"), "春", 9));
    CHECK(among(kanji_picks("ゆき"), "雪", 9));
    CHECK(among(kanji_picks("ひろ"), "広", 9));
    CHECK(kanji_picks("カ").empty());
    CHECK_EQ(next_kana("Aか"), std::string("Aが"));
    CHECK_EQ(next_kana("パ"), std::string("ハ"));
    CHECK_EQ(next_kana("ウ"), std::string("ゥ"));
    CHECK_EQ(next_kana("ん"), std::string("ん"));
    CHECK_EQ(next_kana("A"), std::string("A"));
}

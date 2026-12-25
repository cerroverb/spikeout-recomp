// Players' names (net/names.hpp): the lobby's rule, the same results as lobby/test/names.test.js's.
#include "net/names.hpp"
#include "test.hpp"

using namespace net::names;

TEST_CASE("names: cleaned as the lobby does") {
    CHECK_EQ(clean("don fy"), std::string("DON FY"));
    CHECK_EQ(clean("  A   B  "), std::string("A B"));
    CHECK_EQ(clean("ABCDEFGHIJKLMNOP"), std::string("ABCDEFGHIJKL"));
    CHECK_EQ(clean("陳大文"), std::string("陳大文"));
    CHECK_EQ(clean("一二三四五六七"), std::string("一二三四五六"));
    CHECK_EQ(clean("ABCDEFGHIJK陳"), std::string("ABCDEFGHIJK"));
    CHECK_EQ(clean("Ｄｏｎ　１２"), std::string("DON 12"));
    CHECK_EQ(clean("ｶﾞﾝﾀﾞﾑ"), std::string("ガンダム"));
    CHECK_EQ(clean("ﾊﾟﾋﾟｳﾞ"), std::string("パピヴ"));
    CHECK_EQ(clean("さくら♥<b>"), std::string("さくらB"));
    CHECK_EQ(clean("한글"), std::string());
    CHECK_EQ(clean("A \xff\xe5\x90"), std::string("A"));
    CHECK_EQ(clean("A ", false), std::string("A "));
}

TEST_CASE("names: how much is used, a letter off") {
    CHECK_EQ(width("DON陳"), std::size_t{5});
    CHECK_EQ(used_text("DON"), std::string("3/12"));
    CHECK_EQ(used_text("陳大"), std::string("2/6"));
    CHECK_EQ(used_text("", true), std::string("0/6"));
    std::string s = "A陳";
    rub_out(s);
    CHECK_EQ(s, std::string("A"));
    rub_out(s), rub_out(s);
    CHECK_EQ(s, std::string());
}

#include "kestrel/tokenizer.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

TEST(TokenizerTest, EmptyAndWhitespaceReturnEmpty) {
    EXPECT_TRUE(kestrel::tokenize_utf8_bigrams("").empty());
    EXPECT_TRUE(kestrel::tokenize_utf8_bigrams("   \t\r\n  ").empty());
    EXPECT_EQ(kestrel::join_utf8_bigrams(""), "");
}

TEST(TokenizerTest, SingleCodePointRunsEmitUnigram) {
    EXPECT_EQ(kestrel::tokenize_utf8_bigrams("A"), (std::vector<std::string>{"a"}));
    EXPECT_EQ(kestrel::tokenize_utf8_bigrams("中"), (std::vector<std::string>{"中"}));
    EXPECT_EQ(kestrel::tokenize_utf8_bigrams("a 中 b"), (std::vector<std::string>{"a", "中", "b"}));
}

TEST(TokenizerTest, LatinCaseInsensitiveBigrams) {
    EXPECT_EQ(
        kestrel::tokenize_utf8_bigrams("Hello"),
        (std::vector<std::string>{"he", "el", "ll", "lo"}));
    EXPECT_EQ(
        kestrel::join_utf8_bigrams("Hello World"),
        "he el ll lo wo or rl ld");
}

TEST(TokenizerTest, CjkAndMixedSubstrings) {
    EXPECT_EQ(
        kestrel::tokenize_utf8_bigrams("中文测试"),
        (std::vector<std::string>{"中文", "文测", "测试"}));
    EXPECT_EQ(
        kestrel::tokenize_utf8_bigrams("截图2026报告"),
        (std::vector<std::string>{"截图", "图2", "20", "02", "26", "6报", "报告"}));
}

TEST(TokenizerTest, PreservesCodeSymbols) {
    EXPECT_EQ(
        kestrel::tokenize_utf8_bigrams("foo::bar"),
        (std::vector<std::string>{"fo", "oo", "o:", "::", ":b", "ba", "ar"}));
    EXPECT_EQ(
        kestrel::tokenize_utf8_bigrams("a_b/c"),
        (std::vector<std::string>{"a_", "_b", "b/", "/c"}));
}

TEST(TokenizerTest, SkipsInvalidUtf8Safely) {
    const std::string input = "a\xFF\xFE" "b";
    EXPECT_EQ(
        kestrel::tokenize_utf8_bigrams(input),
        (std::vector<std::string>{"ab"}));
    EXPECT_TRUE(kestrel::tokenize_utf8_bigrams("\x80\xC0\xFF").empty());
}

TEST(TokenizerTest, FourByteEmojiCodePoints) {
    EXPECT_EQ(
        kestrel::tokenize_utf8_bigrams("🚀ok"),
        (std::vector<std::string>{"🚀o", "ok"}));
}

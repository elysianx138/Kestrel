#include "kestrel/index_store.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <string>
#include <vector>

TEST(IndexStoreTest, EmptyQueryReturnsEmpty) {
    kestrel::IndexStore store;
    std::string err;
    ASSERT_TRUE(store.open(":memory:", &err)) << err;
    ASSERT_TRUE(store.upsert_file({R"(D:\Docs\report.pdf)", "report.pdf", ".pdf", 1024, 100, "doc"}, &err)) << err;

    EXPECT_TRUE(store.search("").empty());
    EXPECT_TRUE(store.search("   \t\n  ").empty());
    EXPECT_EQ(store.file_count(), 1);
}

TEST(IndexStoreTest, MatchesEnglishCjkAndCodeSymbols) {
    kestrel::IndexStore store;
    std::string err;
    ASSERT_TRUE(store.open(":memory:", &err)) << err;

    const std::vector<kestrel::FileRecord> files = {
        {R"(D:\Docs\2026年度报告.pdf)", "2026年度报告.pdf", ".pdf", 2048, 200, "doc"},
        {R"(D:\Notes\报告摘要.md)", "报告摘要.md", ".md", 512, 300, "doc"},
        {R"(D:\Code\foo::bar.hpp)", "foo::bar.hpp", ".hpp", 128, 150, "code"},
        {R"(D:\Projects\Kestrel\README.md)", "README.md", ".md", 4096, 250, "doc"},
        {R"(D:\Projects\readme_notes.txt)", "readme_notes.txt", ".txt", 100, 100, "doc"},
        {R"(D:\Shots\readme_backup\other.png)", "other.png", ".png", 999, 400, "image"},
    };
    ASSERT_TRUE(store.upsert_files(files, &err)) << err;
    EXPECT_EQ(store.file_count(), 6);

    // CJK substring match.
    const auto cjk_hits = store.search("报告", 10, &err);
    ASSERT_EQ(cjk_hits.size(), 2u) << err;
    // "报告摘要.md" is a prefix match (rank 1); "2026年度报告.pdf" is a substring match (rank 2).
    EXPECT_EQ(cjk_hits[0].file.filename, "报告摘要.md");
    EXPECT_EQ(cjk_hits[1].file.filename, "2026年度报告.pdf");

    // Code symbol preservation ("::").
    const auto sym_hits = store.search("foo::bar", 10, &err);
    ASSERT_EQ(sym_hits.size(), 1u) << err;
    EXPECT_EQ(sym_hits[0].file.filename, "foo::bar.hpp");

    // Lexical ranking: exact > prefix > path.
    const auto en_hits = store.search("readme", 10, &err);
    ASSERT_GE(en_hits.size(), 3u) << err;
    EXPECT_EQ(en_hits[0].file.filename, "README.md");
    EXPECT_EQ(en_hits[1].file.filename, "readme_notes.txt");
    EXPECT_EQ(en_hits[2].file.filename, "other.png");
}

TEST(IndexStoreTest, UpsertIsIdempotentAndRemoveDeletesFromFts) {
    kestrel::IndexStore store;
    std::string err;
    ASSERT_TRUE(store.open(":memory:", &err)) << err;

    ASSERT_TRUE(store.upsert_file({R"(D:\Temp\alpha.txt)", "alpha.txt", ".txt", 10, 1, "doc"}, &err)) << err;
    ASSERT_TRUE(store.upsert_file({R"(D:\Temp\alpha.txt)", "alpha_renamed.txt", ".txt", 20, 2, "doc"}, &err)) << err;

    EXPECT_EQ(store.file_count(), 1);
    const auto hits = store.search("renamed", 10, &err);
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits[0].file.size, 20);

    ASSERT_TRUE(store.remove_file(R"(D:\Temp\alpha.txt)", &err)) << err;
    EXPECT_EQ(store.file_count(), 0);
    EXPECT_TRUE(store.search("renamed").empty());
}

TEST(IndexStoreTest, SpecialFtsSyntaxCharactersDoNotCrashOrError) {
    kestrel::IndexStore store;
    std::string err;
    ASSERT_TRUE(store.open(":memory:", &err)) << err;
    ASSERT_TRUE(store.upsert_file({R"(D:\Code\test.cpp)", "test.cpp", ".cpp", 10, 1, "code"}, &err)) << err;

    EXPECT_TRUE(store.search("\"unclosed", 10, &err).empty());
    EXPECT_TRUE(err.empty());
    EXPECT_TRUE(store.search("foo AND OR NOT *", 10, &err).empty());
    EXPECT_TRUE(err.empty());
}

TEST(IndexStoreTest, QueryLatencyUnderFiveMillisecondsOnTenThousandFiles) {
    kestrel::IndexStore store;
    std::string err;
    ASSERT_TRUE(store.open(":memory:", &err)) << err;

    std::vector<kestrel::FileRecord> batch;
    batch.reserve(10000);
    for (int i = 0; i < 10000; ++i) {
        const std::string name = "project_file_" + std::to_string(i) + ".cpp";
        batch.push_back({R"(D:\Repo\)" + name, name, ".cpp", i * 10, i, "code"});
    }
    batch.push_back({R"(D:\Docs\Kestrel架构设计文档.md)", "Kestrel架构设计文档.md", ".md", 8192, 99999, "doc"});
    ASSERT_TRUE(store.upsert_files(batch, &err)) << err;

    const auto start = std::chrono::steady_clock::now();
    const auto hits = store.search("架构设计", 20, &err);
    const auto elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - start).count();

    ASSERT_EQ(hits.size(), 1u) << err;
    EXPECT_LT(elapsed_us, 5000) << "Query took " << elapsed_us << " us (budget: < 5000 us)";
}

TEST(IndexStoreTest, ExactFilenameMatchRanksFirstEvenAfterManyPathMatches) {
    kestrel::IndexStore store;
    std::string err;
    ASSERT_TRUE(store.open(":memory:", &err)) << err;

    std::vector<kestrel::FileRecord> batch;
    batch.reserve(251);
    for (int i = 0; i < 250; ++i) {
        const std::string name = "other_" + std::to_string(i) + ".txt";
        batch.push_back({R"(D:\needle_dir\)" + name, name, ".txt", 10, i, "doc"});
    }
    batch.push_back({R"(D:\Docs\needle)", "needle", "", 42, 1, "file"});
    ASSERT_TRUE(store.upsert_files(batch, &err)) << err;

    const auto hits = store.search("needle", 10, &err);
    ASSERT_FALSE(hits.empty()) << err;
    EXPECT_EQ(hits[0].file.filename, "needle");
    EXPECT_EQ(hits[0].match_rank, 0);
}

TEST(IndexStoreTest, RepeatedBigramsMatchDeterministically) {
    kestrel::IndexStore store;
    std::string err;
    ASSERT_TRUE(store.open(":memory:", &err)) << err;
    ASSERT_TRUE(store.upsert_file({R"(D:\Docs\aaaa_note.txt)", "aaaa_note.txt", ".txt", 5, 1, "doc"}, &err)) << err;

    const auto hits = store.search("aaaa", 10, &err);
    ASSERT_EQ(hits.size(), 1u) << err;
    EXPECT_EQ(hits[0].file.filename, "aaaa_note.txt");
}

#include "kestrel/indexer.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

namespace {

std::string path_to_utf8(const std::filesystem::path& p) {
    const std::u8string u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

void write_file(const std::filesystem::path& p, const std::string& content) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary);
    out << content;
}

}  // namespace

TEST(IndexerTest, DefaultDbPathEndsWithIndexDb) {
    const std::string db = kestrel::default_db_path();
    ASSERT_FALSE(db.empty());
    EXPECT_NE(db.find("index.db"), std::string::npos);
}

TEST(IndexerTest, IndexesRealDirectoryRespectsIgnoreAndSupportsCjkSearch) {
    const auto temp_root = std::filesystem::temp_directory_path() /
                           std::filesystem::path(u8"kestrel_indexer_测试目录");
    std::filesystem::remove_all(temp_root);

    write_file(temp_root / std::filesystem::path(u8"2026年度报告.md"), "hello");
    write_file(temp_root / "src" / "main.cpp", "int main() {}");
    write_file(temp_root / "src" / "build", "extensionless file named build");
    write_file(temp_root / ".git" / "config", "ignored");
    write_file(temp_root / "build" / "artifact.obj", "ignored");

    kestrel::IndexStore store;
    std::string err;
    ASSERT_TRUE(store.open(":memory:", &err)) << err;

    // Use default noise dirs without excluding %LOCALAPPDATA% because temp_directory_path() lives under it on Windows.
    kestrel::PathFilterConfig cfg;
    cfg.ignored_dir_names = {".git", "node_modules", "build", "out", "dist"};
    kestrel::PathFilter filter(std::move(cfg));
    const auto stats = kestrel::index_directory(path_to_utf8(temp_root), store, filter, &err);
    EXPECT_TRUE(err.empty()) << err;
    EXPECT_EQ(stats.errors, 0u);
    EXPECT_EQ(stats.indexed, 3u);
    EXPECT_EQ(store.file_count(), 3);

    const auto cjk_hits = store.search("报告", 10, &err);
    ASSERT_EQ(cjk_hits.size(), 1u) << err;
    EXPECT_EQ(cjk_hits[0].file.filename, "2026年度报告.md");
    EXPECT_EQ(cjk_hits[0].file.kind, "doc");

    const auto file_hits = store.search("build", 10, &err);
    ASSERT_EQ(file_hits.size(), 1u) << err;
    EXPECT_EQ(file_hits[0].file.filename, "build");

    EXPECT_TRUE(store.search("artifact").empty());
    EXPECT_TRUE(store.search("config").empty());

    // Directly indexing an excluded root directory must skip immediately without indexing children.
    kestrel::IndexStore excluded_store;
    ASSERT_TRUE(excluded_store.open(":memory:", &err)) << err;
    const auto excluded_stats =
        kestrel::index_directory(path_to_utf8(temp_root / "build"), excluded_store, filter, &err);
    EXPECT_TRUE(err.empty()) << err;
    EXPECT_EQ(excluded_stats.indexed, 0u);
    EXPECT_EQ(excluded_stats.skipped, 1u);
    EXPECT_EQ(excluded_store.file_count(), 0);

    std::filesystem::remove_all(temp_root);
}

TEST(IndexerTest, RelativeRootStoresAbsolutePathAndDeduplicatesWithAbsolute) {
    kestrel::IndexStore store;
    std::string err;
    ASSERT_TRUE(store.open(":memory:", &err)) << err;

    kestrel::PathFilterConfig cfg;
    cfg.ignored_dir_names = {".git", "node_modules", "build", "out", "dist"};
    kestrel::PathFilter filter(std::move(cfg));

    const auto temp_root = std::filesystem::temp_directory_path() /
                           std::filesystem::path(u8"kestrel_rel_test");
    std::filesystem::remove_all(temp_root);
    write_file(temp_root / "unique_rel_probe.txt", "data");

    const auto old_cwd = std::filesystem::current_path();
    std::filesystem::current_path(temp_root);
    const auto stats1 = kestrel::index_directory(".", store, filter, &err);
    std::filesystem::current_path(old_cwd);

    ASSERT_TRUE(err.empty()) << err;
    ASSERT_EQ(stats1.indexed, 1u);
    const auto hits = store.search("unique_rel_probe", 5, &err);
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_TRUE(std::filesystem::path(hits[0].file.path).is_absolute());

    // Re-indexing via the absolute path must upsert idempotently instead of duplicating.
    const auto stats2 = kestrel::index_directory(path_to_utf8(temp_root), store, filter, &err);
    ASSERT_TRUE(err.empty()) << err;
    EXPECT_EQ(stats2.indexed, 1u);
    EXPECT_EQ(store.file_count(), 1);

    std::filesystem::remove_all(temp_root);
}

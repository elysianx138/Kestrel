#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

struct sqlite3;

namespace kestrel {

struct FileRecord {
    std::string path;      // UTF-8 absolute path
    std::string filename;  // UTF-8 basename
    std::string ext;       // UTF-8 lowercase extension (e.g. ".cpp"), may be empty
    std::int64_t size = 0;
    std::int64_t mtime = 0;  // Unix epoch seconds
    std::string kind;        // e.g. "file", "image", "doc", "code"
};

struct SearchHit {
    FileRecord file;
    int match_rank = 0;  // 0=exact filename, 1=prefix, 2=substring, 3=path match
};

class IndexStore {
public:
    IndexStore() = default;
    ~IndexStore();

    IndexStore(const IndexStore&) = delete;
    IndexStore& operator=(const IndexStore&) = delete;
    IndexStore(IndexStore&& other) noexcept;
    IndexStore& operator=(IndexStore&& other) noexcept;

    // Opens (or creates) a SQLite FTS5 index database in WAL mode.
    // Pass ":memory:" for an in-memory database (useful for tests).
    // `db_path` must be UTF-8 encoded.
    [[nodiscard]] bool open(std::string_view db_path, std::string* error_out = nullptr);

    void close() noexcept;

    [[nodiscard]] bool is_open() const noexcept { return db_ != nullptr; }

    // Inserts or updates a single file record and its FTS5 token index.
    [[nodiscard]] bool upsert_file(const FileRecord& record, std::string* error_out = nullptr);

    // Inserts or updates a batch of file records inside a single transaction.
    [[nodiscard]] bool upsert_files(const std::vector<FileRecord>& records,
                                    std::string* error_out = nullptr);

    // Removes a file record by path if present.
    [[nodiscard]] bool remove_file(std::string_view path, std::string* error_out = nullptr);

    // Returns total indexed file count.
    [[nodiscard]] std::int64_t file_count() const;

    // Searches indexed filenames and paths using UTF-8 bigrams + FTS5.
    // Empty or whitespace-only queries return an empty vector.
    [[nodiscard]] std::vector<SearchHit> search(std::string_view query,
                                                std::size_t limit = 50,
                                                std::string* error_out = nullptr) const;

private:
    sqlite3* db_ = nullptr;

    [[nodiscard]] bool init_schema(std::string* error_out);
    [[nodiscard]] bool exec_sql(const char* sql, std::string* error_out) const;
    [[nodiscard]] bool upsert_file_no_tx(const FileRecord& record, std::string* error_out);
};

}  // namespace kestrel

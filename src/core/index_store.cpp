#include "kestrel/index_store.hpp"
#include "kestrel/tokenizer.hpp"

#include <sqlite3.h>

#include <algorithm>
#include <filesystem>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace kestrel {
namespace {

std::string to_ascii_lower(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (char ch : input) {
        if (ch >= 'A' && ch <= 'Z') {
            out.push_back(static_cast<char>(ch + ('a' - 'A')));
        } else {
            out.push_back(ch);
        }
    }
    return out;
}

bool is_ascii_ws(char ch) noexcept {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' ||
           ch == '\v' || ch == '\f';
}

std::string trim_whitespace(std::string_view s) {
    while (!s.empty() && is_ascii_ws(s.front())) {
        s.remove_prefix(1);
    }
    while (!s.empty() && is_ascii_ws(s.back())) {
        s.remove_suffix(1);
    }
    return std::string(s);
}

// Encodes each bigram token as lowercase hex prefixed with 't' so SQLite FTS5
// treats every UTF-8 bigram (including '::', '/', '_', '"', '*') as an exact,
// syntax-safe atomic token with zero tokenizer mismatch.
std::string encode_token_hex(std::string_view token) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(1 + token.size() * 2);
    out.push_back('t');
    for (char ch : token) {
        const auto byte = static_cast<unsigned char>(ch);
        out.push_back(kHex[(byte >> 4) & 0x0Fu]);
        out.push_back(kHex[byte & 0x0Fu]);
    }
    return out;
}

std::string encode_text_for_fts(std::string_view text) {
    const auto tokens = tokenize_utf8_bigrams(text);
    if (tokens.empty()) {
        return {};
    }
    std::string out;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        if (i > 0) {
            out.push_back(' ');
        }
        out.append(encode_token_hex(tokens[i]));
    }
    return out;
}

std::string build_fts_match_query(std::string_view query) {
    const auto tokens = tokenize_utf8_bigrams(query);
    if (tokens.empty()) {
        return {};
    }
    std::string expr;
    std::unordered_set<std::string> seen;
    seen.reserve(tokens.size());
    bool first = true;
    for (const auto& token : tokens) {
        std::string encoded = encode_token_hex(token);
        if (!seen.insert(encoded).second) {
            continue;
        }
        if (!first) {
            expr.append(" AND ");
        }
        first = false;
        expr.append(encoded);
    }
    return expr;
}

void set_error(std::string* error_out, std::string msg) {
    if (error_out != nullptr) {
        *error_out = std::move(msg);
    }
}

void ensure_parent_dir(std::string_view db_path) {
    if (db_path.empty() || db_path == ":memory:") {
        return;
    }
    std::u8string u8;
    u8.reserve(db_path.size());
    for (char ch : db_path) {
        u8.push_back(static_cast<char8_t>(static_cast<unsigned char>(ch)));
    }
    const std::filesystem::path p(u8);
    if (p.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
    }
}

int compute_match_rank(const FileRecord& file, std::string_view query_lower) {
    const std::string name_lower = to_ascii_lower(file.filename);
    if (name_lower == query_lower) {
        return 0;  // exact filename
    }
    if (name_lower.rfind(query_lower, 0) == 0) {
        return 1;  // filename prefix
    }
    if (name_lower.find(query_lower) != std::string::npos) {
        return 2;  // filename substring
    }
    return 3;      // path match
}

struct StmtGuard {
    sqlite3_stmt* stmt = nullptr;
    ~StmtGuard() {
        if (stmt != nullptr) {
            sqlite3_finalize(stmt);
        }
    }
};

}  // namespace

IndexStore::~IndexStore() {
    close();
}

IndexStore::IndexStore(IndexStore&& other) noexcept : db_(other.db_) {
    other.db_ = nullptr;
}

IndexStore& IndexStore::operator=(IndexStore&& other) noexcept {
    if (this != &other) {
        close();
        db_ = other.db_;
        other.db_ = nullptr;
    }
    return *this;
}

bool IndexStore::open(std::string_view db_path, std::string* error_out) {
    close();
    if (db_path.empty()) {
        set_error(error_out, "Database path must not be empty");
        return false;
    }

    ensure_parent_dir(db_path);

    const std::string path_str(db_path);
    const int rc = sqlite3_open_v2(
        path_str.c_str(),
        &db_,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
        nullptr);
    if (rc != SQLITE_OK) {
        const std::string msg = db_ ? sqlite3_errmsg(db_) : "Failed to open SQLite database";
        close();
        set_error(error_out, msg);
        return false;
    }

    sqlite3_busy_timeout(db_, 3000);
    if (!init_schema(error_out)) {
        close();
        return false;
    }
    return true;
}

void IndexStore::close() noexcept {
    if (db_ != nullptr) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

bool IndexStore::exec_sql(const char* sql, std::string* error_out) const {
    if (db_ == nullptr) {
        set_error(error_out, "Database is not open");
        return false;
    }
    char* errmsg = nullptr;
    const int rc = sqlite3_exec(db_, sql, nullptr, nullptr, &errmsg);
    if (rc != SQLITE_OK) {
        std::string msg = errmsg ? errmsg : sqlite3_errmsg(db_);
        if (errmsg != nullptr) {
            sqlite3_free(errmsg);
        }
        set_error(error_out, std::move(msg));
        return false;
    }
    return true;
}

bool IndexStore::init_schema(std::string* error_out) {
    if (!exec_sql("PRAGMA journal_mode=WAL;", error_out)) {
        return false;
    }
    if (!exec_sql("PRAGMA synchronous=NORMAL;", error_out)) {
        return false;
    }
    if (!exec_sql("PRAGMA foreign_keys=ON;", error_out)) {
        return false;
    }

    static constexpr const char* kSchemaSql =
        "CREATE TABLE IF NOT EXISTS files ("
        "    id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "    path TEXT NOT NULL UNIQUE,"
        "    filename TEXT NOT NULL,"
        "    ext TEXT NOT NULL,"
        "    size INTEGER NOT NULL,"
        "    mtime INTEGER NOT NULL,"
        "    kind TEXT NOT NULL"
        ");"
        "CREATE VIRTUAL TABLE IF NOT EXISTS files_fts USING fts5("
        "    filename_tokens,"
        "    path_tokens,"
        "    tokenize = 'ascii'"
        ");";

    return exec_sql(kSchemaSql, error_out);
}

bool IndexStore::upsert_file_no_tx(const FileRecord& record, std::string* error_out) {
    if (record.path.empty()) {
        set_error(error_out, "FileRecord.path must not be empty");
        return false;
    }

    static constexpr const char* kUpsertFileSql =
        "INSERT INTO files (path, filename, ext, size, mtime, kind) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6) "
        "ON CONFLICT(path) DO UPDATE SET "
        "    filename = excluded.filename,"
        "    ext = excluded.ext,"
        "    size = excluded.size,"
        "    mtime = excluded.mtime,"
        "    kind = excluded.kind "
        "RETURNING id;";

    sqlite3_int64 rowid = 0;
    {
        StmtGuard upsert;
        if (sqlite3_prepare_v2(db_, kUpsertFileSql, -1, &upsert.stmt, nullptr) != SQLITE_OK) {
            set_error(error_out, sqlite3_errmsg(db_));
            return false;
        }

        sqlite3_bind_text(upsert.stmt, 1, record.path.data(), static_cast<int>(record.path.size()), SQLITE_TRANSIENT);
        sqlite3_bind_text(upsert.stmt, 2, record.filename.data(), static_cast<int>(record.filename.size()), SQLITE_TRANSIENT);
        sqlite3_bind_text(upsert.stmt, 3, record.ext.data(), static_cast<int>(record.ext.size()), SQLITE_TRANSIENT);
        sqlite3_bind_int64(upsert.stmt, 4, record.size);
        sqlite3_bind_int64(upsert.stmt, 5, record.mtime);
        sqlite3_bind_text(upsert.stmt, 6, record.kind.data(), static_cast<int>(record.kind.size()), SQLITE_TRANSIENT);

        if (sqlite3_step(upsert.stmt) != SQLITE_ROW) {
            set_error(error_out, sqlite3_errmsg(db_));
            return false;
        }
        rowid = sqlite3_column_int64(upsert.stmt, 0);
    }

    StmtGuard del_fts;
    if (sqlite3_prepare_v2(db_, "DELETE FROM files_fts WHERE rowid = ?1;", -1, &del_fts.stmt, nullptr) != SQLITE_OK) {
        set_error(error_out, sqlite3_errmsg(db_));
        return false;
    }
    sqlite3_bind_int64(del_fts.stmt, 1, rowid);
    if (sqlite3_step(del_fts.stmt) != SQLITE_DONE) {
        set_error(error_out, sqlite3_errmsg(db_));
        return false;
    }

    const std::string name_tokens = encode_text_for_fts(record.filename);
    const std::string path_tokens = encode_text_for_fts(record.path);

    StmtGuard ins_fts;
    if (sqlite3_prepare_v2(
            db_,
            "INSERT INTO files_fts (rowid, filename_tokens, path_tokens) VALUES (?1, ?2, ?3);",
            -1,
            &ins_fts.stmt,
            nullptr) != SQLITE_OK) {
        set_error(error_out, sqlite3_errmsg(db_));
        return false;
    }
    sqlite3_bind_int64(ins_fts.stmt, 1, rowid);
    sqlite3_bind_text(ins_fts.stmt, 2, name_tokens.data(), static_cast<int>(name_tokens.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(ins_fts.stmt, 3, path_tokens.data(), static_cast<int>(path_tokens.size()), SQLITE_TRANSIENT);

    if (sqlite3_step(ins_fts.stmt) != SQLITE_DONE) {
        set_error(error_out, sqlite3_errmsg(db_));
        return false;
    }

    return true;
}

bool IndexStore::upsert_file(const FileRecord& record, std::string* error_out) {
    if (db_ == nullptr) {
        set_error(error_out, "Database is not open");
        return false;
    }
    if (!exec_sql("BEGIN IMMEDIATE;", error_out)) {
        return false;
    }
    if (!upsert_file_no_tx(record, error_out)) {
        (void)exec_sql("ROLLBACK;", nullptr);
        return false;
    }
    return exec_sql("COMMIT;", error_out);
}

bool IndexStore::upsert_files(const std::vector<FileRecord>& records, std::string* error_out) {
    if (db_ == nullptr) {
        set_error(error_out, "Database is not open");
        return false;
    }
    if (records.empty()) {
        return true;
    }
    if (!exec_sql("BEGIN IMMEDIATE;", error_out)) {
        return false;
    }
    for (const auto& rec : records) {
        if (!upsert_file_no_tx(rec, error_out)) {
            (void)exec_sql("ROLLBACK;", nullptr);
            return false;
        }
    }
    return exec_sql("COMMIT;", error_out);
}

bool IndexStore::remove_file(std::string_view path, std::string* error_out) {
    if (db_ == nullptr) {
        set_error(error_out, "Database is not open");
        return false;
    }
    if (!exec_sql("BEGIN IMMEDIATE;", error_out)) {
        return false;
    }

    bool found = false;
    sqlite3_int64 rowid = 0;
    {
        StmtGuard del_file;
        if (sqlite3_prepare_v2(db_, "DELETE FROM files WHERE path = ?1 RETURNING id;", -1, &del_file.stmt, nullptr) != SQLITE_OK) {
            set_error(error_out, sqlite3_errmsg(db_));
            (void)exec_sql("ROLLBACK;", nullptr);
            return false;
        }
        sqlite3_bind_text(del_file.stmt, 1, path.data(), static_cast<int>(path.size()), SQLITE_TRANSIENT);
        const int rc = sqlite3_step(del_file.stmt);
        if (rc == SQLITE_ROW) {
            found = true;
            rowid = sqlite3_column_int64(del_file.stmt, 0);
        } else if (rc != SQLITE_DONE) {
            set_error(error_out, sqlite3_errmsg(db_));
            (void)exec_sql("ROLLBACK;", nullptr);
            return false;
        }
    }

    if (found) {
        StmtGuard del_fts;
        if (sqlite3_prepare_v2(db_, "DELETE FROM files_fts WHERE rowid = ?1;", -1, &del_fts.stmt, nullptr) != SQLITE_OK) {
            set_error(error_out, sqlite3_errmsg(db_));
            (void)exec_sql("ROLLBACK;", nullptr);
            return false;
        }
        sqlite3_bind_int64(del_fts.stmt, 1, rowid);
        if (sqlite3_step(del_fts.stmt) != SQLITE_DONE) {
            set_error(error_out, sqlite3_errmsg(db_));
            (void)exec_sql("ROLLBACK;", nullptr);
            return false;
        }
    }

    return exec_sql("COMMIT;", error_out);
}

std::int64_t IndexStore::file_count() const {
    if (db_ == nullptr) {
        return 0;
    }
    StmtGuard stmt;
    if (sqlite3_prepare_v2(db_, "SELECT COUNT(*) FROM files;", -1, &stmt.stmt, nullptr) != SQLITE_OK) {
        return 0;
    }
    if (sqlite3_step(stmt.stmt) == SQLITE_ROW) {
        return sqlite3_column_int64(stmt.stmt, 0);
    }
    return 0;
}

std::vector<SearchHit> IndexStore::search(std::string_view query,
                                          std::size_t limit,
                                          std::string* error_out) const {
    if (db_ == nullptr) {
        set_error(error_out, "Database is not open");
        return {};
    }
    const std::string trimmed = trim_whitespace(query);
    if (trimmed.empty() || limit == 0) {
        return {};
    }

    const std::string match_expr = build_fts_match_query(trimmed);
    if (match_expr.empty()) {
        return {};
    }

    // Guard limit * 4 against size_t / sqlite3_int64 overflow.
    static constexpr std::size_t kMinCandidates = 200;
    static constexpr std::size_t kMaxCandidates =
        static_cast<std::size_t>(std::numeric_limits<sqlite3_int64>::max());
    const std::size_t scaled_limit =
        (limit > kMaxCandidates / 4) ? kMaxCandidates : limit * 4;
    const std::size_t candidate_limit = std::max(scaled_limit, kMinCandidates);

    // Order by BM25 with filename weighted higher than path so exact/prefix filename
    // matches are prioritized ahead of path-only hits before C++ lexical re-ranking.
    static constexpr const char* kSearchSql =
        "SELECT f.path, f.filename, f.ext, f.size, f.mtime, f.kind "
        "FROM files_fts "
        "JOIN files f ON f.id = files_fts.rowid "
        "WHERE files_fts MATCH ?1 "
        "ORDER BY bm25(files_fts, 10.0, 1.0) "
        "LIMIT ?2;";

    StmtGuard stmt;
    if (sqlite3_prepare_v2(db_, kSearchSql, -1, &stmt.stmt, nullptr) != SQLITE_OK) {
        set_error(error_out, sqlite3_errmsg(db_));
        return {};
    }

    sqlite3_bind_text(stmt.stmt, 1, match_expr.data(), static_cast<int>(match_expr.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt.stmt, 2, static_cast<sqlite3_int64>(candidate_limit));

    const std::string query_lower = to_ascii_lower(trimmed);
    std::vector<SearchHit> hits;

    int rc = SQLITE_OK;
    while ((rc = sqlite3_step(stmt.stmt)) == SQLITE_ROW) {
        FileRecord rec;
        auto col_text = [&](int col) -> std::string {
            const unsigned char* text = sqlite3_column_text(stmt.stmt, col);
            const int bytes = sqlite3_column_bytes(stmt.stmt, col);
            if (text == nullptr || bytes <= 0) {
                return {};
            }
            return std::string(reinterpret_cast<const char*>(text), static_cast<std::size_t>(bytes));
        };
        rec.path = col_text(0);
        rec.filename = col_text(1);
        rec.ext = col_text(2);
        rec.size = sqlite3_column_int64(stmt.stmt, 3);
        rec.mtime = sqlite3_column_int64(stmt.stmt, 4);
        rec.kind = col_text(5);

        SearchHit hit;
        hit.match_rank = compute_match_rank(rec, query_lower);
        hit.file = std::move(rec);
        hits.push_back(std::move(hit));
    }
    if (rc != SQLITE_DONE) {
        set_error(error_out, sqlite3_errmsg(db_));
        return {};
    }

    std::sort(hits.begin(), hits.end(), [](const SearchHit& a, const SearchHit& b) {
        if (a.match_rank != b.match_rank) {
            return a.match_rank < b.match_rank;
        }
        if (a.file.mtime != b.file.mtime) {
            return a.file.mtime > b.file.mtime;
        }
        return a.file.path < b.file.path;
    });

    if (hits.size() > limit) {
        hits.resize(limit);
    }
    return hits;
}

}  // namespace kestrel

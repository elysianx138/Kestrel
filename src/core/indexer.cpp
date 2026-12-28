#include "kestrel/indexer.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace kestrel {
namespace {

std::string path_to_utf8(const std::filesystem::path& p) {
    const std::u8string u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::filesystem::path path_from_utf8(std::string_view utf8) {
    std::u8string u8;
    u8.reserve(utf8.size());
    for (char ch : utf8) {
        u8.push_back(static_cast<char8_t>(static_cast<unsigned char>(ch)));
    }
    return std::filesystem::path(u8);
}

std::string to_ascii_lower(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        if (ch >= 'A' && ch <= 'Z') {
            out.push_back(static_cast<char>(ch + ('a' - 'A')));
        } else {
            out.push_back(ch);
        }
    }
    return out;
}

std::string classify_kind(std::string_view ext_lower) {
    if (ext_lower == ".png" || ext_lower == ".jpg" || ext_lower == ".jpeg" ||
        ext_lower == ".webp" || ext_lower == ".bmp" || ext_lower == ".gif" ||
        ext_lower == ".svg") {
        return "image";
    }
    if (ext_lower == ".md" || ext_lower == ".txt" || ext_lower == ".pdf" ||
        ext_lower == ".doc" || ext_lower == ".docx" || ext_lower == ".xls" ||
        ext_lower == ".xlsx" || ext_lower == ".ppt" || ext_lower == ".pptx") {
        return "doc";
    }
    if (ext_lower == ".c" || ext_lower == ".cc" || ext_lower == ".cpp" ||
        ext_lower == ".cxx" || ext_lower == ".h" || ext_lower == ".hpp" ||
        ext_lower == ".py" || ext_lower == ".js" || ext_lower == ".ts" ||
        ext_lower == ".rs" || ext_lower == ".go" || ext_lower == ".json" ||
        ext_lower == ".yaml" || ext_lower == ".yml" || ext_lower == ".toml" ||
        ext_lower == ".cmake") {
        return "code";
    }
    return "file";
}

std::int64_t to_unix_seconds(std::filesystem::file_time_type ftime) {
    const auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        ftime - std::filesystem::file_time_type::clock::now() +
        std::chrono::system_clock::now());
    return std::chrono::duration_cast<std::chrono::seconds>(sctp.time_since_epoch()).count();
}

#ifdef _WIN32
std::string read_local_appdata_utf8() {
    const DWORD needed = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    if (needed == 0) {
        return {};
    }
    std::wstring buf(static_cast<std::size_t>(needed), L'\0');
    const DWORD written = GetEnvironmentVariableW(L"LOCALAPPDATA", buf.data(), needed);
    if (written == 0 || written >= needed) {
        return {};
    }
    buf.resize(written);
    const int utf8_len = WideCharToMultiByte(CP_UTF8, 0, buf.data(),
                                             static_cast<int>(buf.size()),
                                             nullptr, 0, nullptr, nullptr);
    if (utf8_len <= 0) {
        return {};
    }
    std::string utf8(static_cast<std::size_t>(utf8_len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, buf.data(), static_cast<int>(buf.size()),
                        utf8.data(), utf8_len, nullptr, nullptr);
    return utf8;
}
#endif

}  // namespace

std::string default_db_path() {
#ifdef _WIN32
    const std::string local_app_data = read_local_appdata_utf8();
    if (!local_app_data.empty()) {
        return local_app_data + R"(\Kestrel\index.db)";
    }
#endif
    return "index.db";
}

IndexStats index_directory(std::string_view root_dir,
                           IndexStore& store,
                           const PathFilter& filter,
                           std::string* error_out) {
    IndexStats stats;
    if (!store.is_open()) {
        if (error_out != nullptr) {
            *error_out = "IndexStore is not open";
        }
        ++stats.errors;
        return stats;
    }

    std::filesystem::path root = path_from_utf8(root_dir);
    std::error_code ec;
    if (!std::filesystem::exists(root, ec) || !std::filesystem::is_directory(root, ec)) {
        if (error_out != nullptr) {
            *error_out = "Directory does not exist or is not accessible: " + std::string(root_dir);
        }
        ++stats.errors;
        return stats;
    }

    // Canonicalize to an absolute path so relative inputs (e.g. ".") match
    // canonical system prefix exclusions and never create duplicate records.
    std::error_code canon_ec;
    std::filesystem::path abs_root = std::filesystem::weakly_canonical(root, canon_ec);
    if (canon_ec) {
        canon_ec.clear();
        abs_root = std::filesystem::absolute(root, canon_ec);
    }
    if (!canon_ec) {
        root = std::move(abs_root);
    }

    // Check root directory itself since recursive_directory_iterator only yields descendants.
    if (filter.should_exclude(path_to_utf8(root), /*is_directory=*/true)) {
        ++stats.skipped;
        return stats;
    }

    const auto opts = std::filesystem::directory_options::skip_permission_denied;
    std::filesystem::recursive_directory_iterator it(root, opts, ec);
    const std::filesystem::recursive_directory_iterator end;
    if (ec) {
        if (error_out != nullptr) {
            *error_out = ec.message();
        }
        ++stats.errors;
        return stats;
    }

    constexpr std::size_t kBatchSize = 1000;
    std::vector<FileRecord> batch;
    batch.reserve(kBatchSize);

    for (; it != end; it.increment(ec)) {
        if (ec) {
            ++stats.errors;
            ec.clear();
            continue;
        }

        const auto& entry = *it;
        const std::string entry_path = path_to_utf8(entry.path());

        std::error_code type_ec;
        const bool is_dir = entry.is_directory(type_ec);
        if (type_ec) {
            ++stats.errors;
            continue;
        }

        if (is_dir) {
            if (filter.should_exclude(entry_path, /*is_directory=*/true)) {
                ++stats.skipped;
                it.disable_recursion_pending();
            }
            continue;
        }

        std::error_code reg_ec;
        if (!entry.is_regular_file(reg_ec) || reg_ec) {
            continue;
        }

        ++stats.scanned;
        if (filter.should_exclude(entry_path, /*is_directory=*/false)) {
            ++stats.skipped;
            continue;
        }

        FileRecord rec;
        rec.path = entry_path;
        rec.filename = path_to_utf8(entry.path().filename());
        rec.ext = to_ascii_lower(path_to_utf8(entry.path().extension()));
        rec.kind = classify_kind(rec.ext);

        std::error_code meta_ec;
        const auto fsize = entry.file_size(meta_ec);
        rec.size = meta_ec ? 0 : static_cast<std::int64_t>(fsize);

        meta_ec.clear();
        const auto ftime = entry.last_write_time(meta_ec);
        rec.mtime = meta_ec ? 0 : to_unix_seconds(ftime);

        batch.push_back(std::move(rec));
        if (batch.size() >= kBatchSize) {
            if (!store.upsert_files(batch, error_out)) {
                stats.errors += batch.size();
                return stats;
            }
            stats.indexed += batch.size();
            batch.clear();
        }
    }

    if (!batch.empty()) {
        if (!store.upsert_files(batch, error_out)) {
            stats.errors += batch.size();
            return stats;
        }
        stats.indexed += batch.size();
    }

    return stats;
}

}  // namespace kestrel

#include "kestrel/index_store.hpp"
#include "kestrel/indexer.hpp"
#include "kestrel/path_filter.hpp"
#include "kestrel/version.hpp"

#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace {

std::vector<std::string> get_utf8_args(int argc, char* argv[]) {
#ifdef _WIN32
    int wargc = 0;
    LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
    if (wargv != nullptr) {
        std::vector<std::string> args;
        args.reserve(static_cast<std::size_t>(wargc));
        for (int i = 0; i < wargc; ++i) {
            const std::wstring_view ws(wargv[i]);
            if (ws.empty()) {
                args.emplace_back();
                continue;
            }
            const int len = WideCharToMultiByte(CP_UTF8, 0, ws.data(),
                                                static_cast<int>(ws.size()),
                                                nullptr, 0, nullptr, nullptr);
            if (len > 0) {
                std::string utf8(static_cast<std::size_t>(len), '\0');
                WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()),
                                    utf8.data(), len, nullptr, nullptr);
                args.push_back(std::move(utf8));
            } else {
                args.emplace_back();
            }
        }
        LocalFree(wargv);
        return args;
    }
#endif
    std::vector<std::string> args;
    args.reserve(static_cast<std::size_t>(argc));
    for (int i = 0; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }
    return args;
}

std::string json_escape(std::string_view input) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(input.size() + 8);
    for (char ch : input) {
        const auto c = static_cast<unsigned char>(ch);
        switch (ch) {
            case '"':  out.append(R"(\")"); break;
            case '\\': out.append(R"(\\)"); break;
            case '\b': out.append(R"(\b)"); break;
            case '\f': out.append(R"(\f)"); break;
            case '\n': out.append(R"(\n)"); break;
            case '\r': out.append(R"(\r)"); break;
            case '\t': out.append(R"(\t)"); break;
            default:
                if (c < 0x20u) {
                    out.append(R"(\u00)");
                    out.push_back(kHex[(c >> 4) & 0x0Fu]);
                    out.push_back(kHex[c & 0x0Fu]);
                } else {
                    out.push_back(ch);
                }
                break;
        }
    }
    return out;
}

void print_usage() {
    std::cerr
        << "Usage:\n"
        << "  kestrel --version\n"
        << "  kestrel index <dir> [--db <path>] [--ignore <file>]\n"
        << "  kestrel search <query> [--limit N] [--json] [--db <path>]\n";
}

int cmd_index(const std::vector<std::string>& args) {
    if (args.size() < 3) {
        print_usage();
        return 1;
    }

    const std::string_view target_dir = args[2];
    std::string db_path = kestrel::default_db_path();
    std::string ignore_file;

    for (std::size_t i = 3; i < args.size(); ++i) {
        if (args[i] == "--db" && i + 1 < args.size()) {
            db_path = args[++i];
        } else if (args[i] == "--ignore" && i + 1 < args.size()) {
            ignore_file = args[++i];
        } else {
            print_usage();
            return 1;
        }
    }

    kestrel::PathFilter filter;
    if (!ignore_file.empty() && !filter.load_ignore_file(ignore_file)) {
        std::cerr << "Error: failed to load ignore file: " << ignore_file << '\n';
        return 1;
    }

    kestrel::IndexStore store;
    std::string err;
    if (!store.open(db_path, &err)) {
        std::cerr << "Error: failed to open index database '" << db_path << "': " << err << '\n';
        return 1;
    }

    const auto stats = kestrel::index_directory(target_dir, store, filter, &err);
    if (!err.empty()) {
        std::cerr << "Error: " << err << '\n';
        return 1;
    }

    std::cout << "Indexed " << stats.indexed << " files (scanned " << stats.scanned
              << ", skipped " << stats.skipped << ", errors " << stats.errors
              << ") into " << db_path << '\n';
    return 0;
}

int cmd_search(const std::vector<std::string>& args) {
    if (args.size() < 3) {
        print_usage();
        return 1;
    }

    const std::string_view query = args[2];
    std::string db_path = kestrel::default_db_path();
    std::size_t limit = 20;
    bool json_output = false;

    for (std::size_t i = 3; i < args.size(); ++i) {
        if (args[i] == "--db" && i + 1 < args.size()) {
            db_path = args[++i];
        } else if (args[i] == "--limit" && i + 1 < args.size()) {
            const std::string_view raw = args[++i];
            std::size_t parsed = 0;
            const auto [ptr, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), parsed);
            if (raw.empty() || ec != std::errc{} || ptr != raw.data() + raw.size() || parsed == 0) {
                std::cerr << "Error: --limit must be a positive integer within range\n";
                return 1;
            }
            limit = parsed;
        } else if (args[i] == "--json") {
            json_output = true;
        } else {
            print_usage();
            return 1;
        }
    }

    kestrel::IndexStore store;
    std::string err;
    if (!store.open(db_path, &err)) {
        std::cerr << "Error: failed to open index database '" << db_path << "': " << err << '\n';
        return 1;
    }

    const auto hits = store.search(query, limit, &err);
    if (!err.empty()) {
        std::cerr << "Error: search failed: " << err << '\n';
        return 1;
    }

    if (json_output) {
        std::cout << '[';
        for (std::size_t i = 0; i < hits.size(); ++i) {
            if (i > 0) {
                std::cout << ',';
            }
            const auto& f = hits[i].file;
            std::cout << "{\"path\":\"" << json_escape(f.path)
                      << "\",\"filename\":\"" << json_escape(f.filename)
                      << "\",\"ext\":\"" << json_escape(f.ext)
                      << "\",\"size\":" << f.size
                      << ",\"mtime\":" << f.mtime
                      << ",\"kind\":\"" << json_escape(f.kind)
                      << "\",\"match_rank\":" << hits[i].match_rank << '}';
        }
        std::cout << "]\n";
        return 0;
    }

    for (const auto& hit : hits) {
        std::cout << hit.file.path << '\n';
    }
    return 0;
}

}  // namespace

int main(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif

    const auto args = get_utf8_args(argc, argv);
    if (args.size() == 2 && args[1] == "--version") {
        std::cout << kestrel::version() << '\n';
        return 0;
    }
    if (args.size() >= 2 && args[1] == "index") {
        return cmd_index(args);
    }
    if (args.size() >= 2 && args[1] == "search") {
        return cmd_search(args);
    }

    print_usage();
    return 1;
}

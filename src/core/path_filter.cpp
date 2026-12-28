#include "kestrel/path_filter.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace kestrel {
namespace {

char ascii_lower(char ch) noexcept {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<char>(ch + ('a' - 'A'));
    }
    return ch;
}

std::string to_ascii_lower(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (char ch : input) {
        out.push_back(ascii_lower(ch));
    }
    return out;
}

std::string_view trim_ascii_whitespace(std::string_view s) noexcept {
    while (!s.empty() &&
           (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
        s.remove_prefix(1);
    }
    while (!s.empty() &&
           (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s.remove_suffix(1);
    }
    return s;
}

std::filesystem::path path_from_utf8(std::string_view utf8) {
    std::u8string u8;
    u8.reserve(utf8.size());
    for (char ch : utf8) {
        u8.push_back(static_cast<char8_t>(static_cast<unsigned char>(ch)));
    }
    return std::filesystem::path(u8);
}

#ifdef _WIN32
std::string wide_to_utf8(std::wstring_view wide) {
    if (wide.empty()) {
        return {};
    }
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wide.data(),
                                           static_cast<int>(wide.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string utf8(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                        utf8.data(), needed, nullptr, nullptr);
    return utf8;
}

std::string read_env_utf8(const wchar_t* name) {
    const DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
    if (needed == 0) {
        return {};
    }
    std::wstring buf(static_cast<std::size_t>(needed), L'\0');
    const DWORD written = GetEnvironmentVariableW(name, buf.data(), needed);
    if (written == 0 || written >= needed) {
        return {};
    }
    buf.resize(written);
    return wide_to_utf8(buf);
}
#else
std::string read_env_utf8(const char* name) {
    if (const char* val = std::getenv(name); val != nullptr && *val != '\0') {
        return val;
    }
    return {};
}
#endif

bool has_prefix_boundary(std::string_view normalized_path,
                         std::string_view normalized_prefix) noexcept {
    if (normalized_prefix.empty() || normalized_path.size() < normalized_prefix.size()) {
        return false;
    }
    if (normalized_path.substr(0, normalized_prefix.size()) != normalized_prefix) {
        return false;
    }
    if (normalized_path.size() == normalized_prefix.size()) {
        return true;
    }
    if (normalized_prefix.back() == '\\') {
        return true;
    }
    return normalized_path[normalized_prefix.size()] == '\\';
}

bool contains_dir_component(std::string_view normalized_path,
                            std::string_view normalized_dir_name) noexcept {
    if (normalized_dir_name.empty() || normalized_path.empty()) {
        return false;
    }

    std::size_t start = 0;
    while (start < normalized_path.size()) {
        const std::size_t sep = normalized_path.find('\\', start);
        const std::size_t end =
            (sep == std::string_view::npos) ? normalized_path.size() : sep;
        if (end > start) {
            const std::string_view segment = normalized_path.substr(start, end - start);
            if (segment == normalized_dir_name) {
                return true;
            }
        }
        if (sep == std::string_view::npos) {
            break;
        }
        start = sep + 1;
    }
    return false;
}

}  // namespace

PathFilterConfig PathFilterConfig::defaults() {
    PathFilterConfig cfg;

#ifdef _WIN32
    constexpr const wchar_t* kSystemEnvVars[] = {
        L"WINDIR",
        L"ProgramFiles",
        L"ProgramFiles(x86)",
        L"ProgramData",
        L"LOCALAPPDATA",
        L"APPDATA",
    };
#else
    constexpr const char* kSystemEnvVars[] = {
        "WINDIR",
        "ProgramFiles",
        "ProgramFiles(x86)",
        "ProgramData",
        "LOCALAPPDATA",
        "APPDATA",
    };
#endif

    for (const auto* var : kSystemEnvVars) {
        std::string val = read_env_utf8(var);
        if (!val.empty()) {
            cfg.excluded_prefixes.push_back(std::move(val));
        }
    }

    cfg.ignored_dir_names = {
        ".git",
        "node_modules",
        "build",
        "out",
        "dist",
        "__pycache__",
        "$RECYCLE.BIN",
        "System Volume Information",
    };

    return cfg;
}

std::string normalize_windows_path(std::string_view path) {
    if (path.empty()) {
        return {};
    }

    std::string out;
    out.reserve(path.size());

    std::size_t i = 0;
    // Preserve leading UNC double backslash ("\\server\share").
    if (path.size() >= 2 &&
        (path[0] == '\\' || path[0] == '/') &&
        (path[1] == '\\' || path[1] == '/')) {
        out.append("\\\\");
        i = 2;
        while (i < path.size() && (path[i] == '\\' || path[i] == '/')) {
            ++i;
        }
    }

    bool prev_sep = false;
    for (; i < path.size(); ++i) {
        const char ch = path[i];
        if (ch == '/' || ch == '\\') {
            if (!prev_sep) {
                out.push_back('\\');
                prev_sep = true;
            }
        } else {
            out.push_back(ascii_lower(ch));
            prev_sep = false;
        }
    }

    // Strip trailing '\', except for drive roots like "c:\" or UNC root "\\".
    while (out.size() > 1 && out.back() == '\\') {
        if (out.size() == 3 && out[1] == ':') {
            break;
        }
        if (out.size() == 2 && out[0] == '\\' && out[1] == '\\') {
            break;
        }
        out.pop_back();
    }

    return out;
}

PathFilter::PathFilter(PathFilterConfig config) : config_(std::move(config)) {
    rebuild_cache();
}

void PathFilter::rebuild_cache() {
    normalized_prefixes_.clear();
    normalized_prefixes_.reserve(config_.excluded_prefixes.size());
    for (const auto& p : config_.excluded_prefixes) {
        std::string norm = normalize_windows_path(p);
        if (!norm.empty()) {
            normalized_prefixes_.push_back(std::move(norm));
        }
    }

    normalized_dir_names_.clear();
    normalized_dir_names_.reserve(config_.ignored_dir_names.size());
    for (const auto& d : config_.ignored_dir_names) {
        std::string norm = to_ascii_lower(trim_ascii_whitespace(d));
        if (!norm.empty()) {
            normalized_dir_names_.push_back(std::move(norm));
        }
    }
}

bool PathFilter::should_exclude(std::string_view path) const {
    if (path.empty()) {
        return false;
    }

    const std::string normalized = normalize_windows_path(path);
    for (const auto& prefix : normalized_prefixes_) {
        if (has_prefix_boundary(normalized, prefix)) {
            return true;
        }
    }

    for (const auto& dir_name : normalized_dir_names_) {
        if (contains_dir_component(normalized, dir_name)) {
            return true;
        }
    }

    return false;
}

bool PathFilter::load_ignore_file(std::string_view file_path) {
    if (file_path.empty()) {
        return false;
    }

    std::ifstream in(path_from_utf8(file_path));
    if (!in.is_open()) {
        return false;
    }

    std::string line;
    while (std::getline(in, line)) {
        const std::string_view trimmed = trim_ascii_whitespace(line);
        if (trimmed.empty() || trimmed.front() == '#') {
            continue;
        }
        // Treat entries containing path separators (e.g. "D:\TempCache\") as prefix rules.
        if (trimmed.find('\\') != std::string_view::npos ||
            trimmed.find('/') != std::string_view::npos) {
            config_.excluded_prefixes.emplace_back(trimmed);
        } else {
            config_.ignored_dir_names.emplace_back(trimmed);
        }
    }

    rebuild_cache();
    return true;
}

}  // namespace kestrel

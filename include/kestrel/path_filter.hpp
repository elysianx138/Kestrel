#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace kestrel {

struct PathFilterConfig {
    // Absolute path prefixes excluded canonically (case-insensitive on Windows).
    std::vector<std::string> excluded_prefixes;

    // Configurable directory-name ignore list (e.g. ".git", "node_modules").
    std::vector<std::string> ignored_dir_names;

    // Populates OS system prefixes from environment variables and default noise dirs.
    [[nodiscard]] static PathFilterConfig defaults();
};

// Normalizes path separators to '\', strips Win32 extended-length prefixes ("\\?\" / "\\?\UNC\"),
// collapses duplicate separators and '.' / '..' segments (clamped at drive/UNC root),
// strips trailing '\' (except drive roots like "c:\" or UNC root "\\"), and ASCII-lowercases.
[[nodiscard]] std::string normalize_windows_path(std::string_view path);

class PathFilter {
public:
    explicit PathFilter(PathFilterConfig config = PathFilterConfig::defaults());

    // Returns true if `path` falls under an excluded system prefix or contains an ignored
    // directory component. When `is_directory` is false (default), the leaf segment is treated
    // as a filename and is NOT matched against `ignored_dir_names`.
    [[nodiscard]] bool should_exclude(std::string_view path, bool is_directory = false) const;

    // Loads additional ignore directory names (or absolute path prefixes) from a UTF-8 ignore
    // file (e.g. .kestrelignore). Strips leading UTF-8 BOM and skips blank/'#' comment lines.
    // Returns false if the file cannot be opened.
    [[nodiscard]] bool load_ignore_file(std::string_view file_path);

    [[nodiscard]] const PathFilterConfig& config() const noexcept { return config_; }

private:
    PathFilterConfig config_;
    std::vector<std::string> normalized_prefixes_;
    std::vector<std::string> normalized_dir_names_;

    void rebuild_cache();
};

}  // namespace kestrel

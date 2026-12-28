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

// Normalizes path separators to '\', collapses duplicate separators (preserving UNC \\ prefix),
// strips trailing '\' (except drive roots like "C:\"), and ASCII-lowercases for Windows matching.
[[nodiscard]] std::string normalize_windows_path(std::string_view path);

class PathFilter {
public:
    explicit PathFilter(PathFilterConfig config = PathFilterConfig::defaults());

    // Returns true if `path` falls under an excluded system prefix or contains an ignored
    // directory component.
    [[nodiscard]] bool should_exclude(std::string_view path) const;

    // Loads additional ignore directory names (or absolute path prefixes ending with '\' or '/')
    // from a UTF-8 ignore file (e.g. .kestrelignore). Blank lines and '#' comments are skipped.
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

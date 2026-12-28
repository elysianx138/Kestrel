#pragma once

#include "kestrel/index_store.hpp"
#include "kestrel/path_filter.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace kestrel {

struct IndexStats {
    std::size_t scanned = 0;
    std::size_t indexed = 0;
    std::size_t skipped = 0;
    std::size_t errors = 0;
};

// Returns the default UTF-8 index database path (%LOCALAPPDATA%\Kestrel\index.db on Windows).
[[nodiscard]] std::string default_db_path();

// Walks `root_dir` (UTF-8), applies `filter` (pruning excluded directories before descending),
// and batch-upserts discovered file metadata into `store`.
[[nodiscard]] IndexStats index_directory(std::string_view root_dir,
                                         IndexStore& store,
                                         const PathFilter& filter,
                                         std::string* error_out = nullptr);

}  // namespace kestrel

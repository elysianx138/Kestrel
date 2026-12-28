#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace kestrel {

// Splits UTF-8 text into overlapping 2-code-point bigrams (with ASCII lowercasing).
// Whitespace separates contiguous runs; a 1-code-point run emits itself as a unigram.
// Invalid UTF-8 bytes are skipped safely.
[[nodiscard]] std::vector<std::string> tokenize_utf8_bigrams(std::string_view text);

// Joins tokenized bigrams with single spaces for storage/querying.
[[nodiscard]] std::string join_utf8_bigrams(std::string_view text);

}  // namespace kestrel

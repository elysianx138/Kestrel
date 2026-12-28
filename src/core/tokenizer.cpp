#include "kestrel/tokenizer.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace kestrel {
namespace {

bool is_ascii_whitespace(unsigned char ch) noexcept {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' ||
           ch == '\v' || ch == '\f';
}

bool is_continuation(unsigned char ch) noexcept {
    return (ch & 0xC0u) == 0x80u;
}

// Decodes one valid UTF-8 code point starting at index `i`.
// Returns 0 if the byte sequence at `i` is invalid UTF-8.
std::size_t decode_utf8_len(std::string_view text, std::size_t i) noexcept {
    const auto b0 = static_cast<unsigned char>(text[i]);
    if (b0 < 0x80u) {
        return 1;
    }
    if (b0 >= 0xC2u && b0 <= 0xDFu) {
        if (i + 1 < text.size() &&
            is_continuation(static_cast<unsigned char>(text[i + 1]))) {
            return 2;
        }
        return 0;
    }
    if (b0 >= 0xE0u && b0 <= 0xEFu) {
        if (i + 2 < text.size()) {
            const auto b1 = static_cast<unsigned char>(text[i + 1]);
            const auto b2 = static_cast<unsigned char>(text[i + 2]);
            if (is_continuation(b1) && is_continuation(b2)) {
                const uint32_t cp =
                    ((b0 & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) | (b2 & 0x3Fu);
                if (cp >= 0x800u && !(cp >= 0xD800u && cp <= 0xDFFFu)) {
                    return 3;
                }
            }
        }
        return 0;
    }
    if (b0 >= 0xF0u && b0 <= 0xF4u) {
        if (i + 3 < text.size()) {
            const auto b1 = static_cast<unsigned char>(text[i + 1]);
            const auto b2 = static_cast<unsigned char>(text[i + 2]);
            const auto b3 = static_cast<unsigned char>(text[i + 3]);
            if (is_continuation(b1) && is_continuation(b2) &&
                is_continuation(b3)) {
                const uint32_t cp = ((b0 & 0x07u) << 18) |
                                    ((b1 & 0x3Fu) << 12) |
                                    ((b2 & 0x3Fu) << 6) | (b3 & 0x3Fu);
                if (cp >= 0x10000u && cp <= 0x10FFFFu) {
                    return 4;
                }
            }
        }
        return 0;
    }
    return 0;
}

void flush_run(const std::vector<std::string>& run,
               std::vector<std::string>& out) {
    if (run.empty()) {
        return;
    }
    if (run.size() == 1) {
        out.push_back(run[0]);
        return;
    }
    out.reserve(out.size() + run.size() - 1);
    for (std::size_t i = 0; i + 1 < run.size(); ++i) {
        std::string bigram;
        bigram.reserve(run[i].size() + run[i + 1].size());
        bigram.append(run[i]);
        bigram.append(run[i + 1]);
        out.push_back(std::move(bigram));
    }
}

}  // namespace

std::vector<std::string> tokenize_utf8_bigrams(std::string_view text) {
    std::vector<std::string> tokens;
    std::vector<std::string> run;

    std::size_t i = 0;
    while (i < text.size()) {
        const auto ch = static_cast<unsigned char>(text[i]);
        if (is_ascii_whitespace(ch)) {
            flush_run(run, tokens);
            run.clear();
            ++i;
            continue;
        }

        const std::size_t len = decode_utf8_len(text, i);
        if (len == 0) {
            // Skip invalid UTF-8 byte safely.
            ++i;
            continue;
        }

        if (len == 1 && ch >= 'A' && ch <= 'Z') {
            run.emplace_back(1, static_cast<char>(ch + ('a' - 'A')));
        } else {
            run.emplace_back(text.substr(i, len));
        }
        i += len;
    }

    flush_run(run, tokens);
    return tokens;
}

std::string join_utf8_bigrams(std::string_view text) {
    const auto tokens = tokenize_utf8_bigrams(text);
    if (tokens.empty()) {
        return {};
    }

    std::size_t total = tokens.size() - 1;
    for (const auto& t : tokens) {
        total += t.size();
    }

    std::string joined;
    joined.reserve(total);
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        if (i > 0) {
            joined.push_back(' ');
        }
        joined.append(tokens[i]);
    }
    return joined;
}

}  // namespace kestrel

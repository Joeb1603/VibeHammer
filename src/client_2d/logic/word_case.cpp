#include "word_case.hpp"

#include <algorithm>
#include <array>

namespace wh40k::client {

namespace {

// ASCII only: the locale's functions would read a UTF-8 byte as a letter.
bool lower(char c) { return c >= 'a' && c <= 'z'; }
bool upper(char c) { return c >= 'A' && c <= 'Z'; }

}  // namespace

std::string title_words(std::string_view text) {
    if (text.size() > 2 && text.front() == '[' && text.find(']') == text.size() - 1) text = text.substr(1, text.size() - 2);
    std::string out(text);
    if (std::any_of(out.begin(), out.end(), lower)) return out;
    static constexpr std::array<std::string_view, 9> kSmall{"OF", "THE", "AND", "IN", "TO", "FOR", "A", "ON", "WITH"};
    std::size_t start = 0;
    while (start < out.size()) {
        // A word: letters, digits and apostrophes; a space or a hyphen starts the next.
        std::size_t end = start;
        while (end < out.size() && out[end] != ' ' && out[end] != '-') ++end;
        const std::string_view word = std::string_view(text).substr(start, end - start);
        const bool minor = start > 0 && std::find(kSmall.begin(), kSmall.end(), word) != kSmall.end();
        bool first = !minor;
        for (std::size_t i = start; i < end; ++i) {
            if (!upper(out[i])) continue;
            if (!first) out[i] = static_cast<char>(out[i] - 'A' + 'a');
            first = false;
        }
        start = end + 1;
    }
    return out;
}

}  // namespace wh40k::client

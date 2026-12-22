#include "core/model/dice_expr.hpp"

#include <cctype>
#include <optional>
#include <stdexcept>

#include "core/data/load_error.hpp"

namespace wh40k::core {

namespace {

// Parses a run of decimal digits at `pos`; advances `pos`. Returns nullopt if none.
std::optional<int> parse_uint(std::string_view s, std::size_t& pos) {
    const std::size_t start = pos;
    int value = 0;
    while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos])) != 0) {
        value = value * 10 + (s[pos] - '0');
        if (value > 1000) {
            return std::nullopt;
        }
        ++pos;
    }
    if (pos == start) {
        return std::nullopt;
    }
    return value;
}

[[noreturn]] void malformed(std::string_view text) {
    throw DataError("01.05: malformed dice expression '" + std::string(text) + "'");
}

DiceExpr parse(std::string_view text, bool subtracted);

}  // namespace

int DiceExpr::fixed_value() const {
    if (!is_fixed()) {
        // D-069: a random value is rolled (roll_characteristic); asking for a fixed one is a programmer error.
        throw std::logic_error("D-069: random characteristic " + to_string(*this) +
                               " used where a fixed value is required");
    }
    return modifier;
}

DiceExpr parse_dice_expr(std::string_view text) { return parse(text, false); }

DiceExpr parse_modified_dice_expr(std::string_view text) { return parse(text, true); }

namespace {

// `subtracted`: "D6-1" is read too (D-183).
DiceExpr parse(std::string_view text, bool subtracted) {
    // Strip surrounding whitespace.
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    if (text.empty()) {
        malformed(text);
    }
    // M161 (D-167): "(D6+1)/2" or "D6/2": a random value divided once rolled.
    if (const std::size_t slash = text.rfind('/'); slash != std::string_view::npos) {
        std::size_t p = slash + 1;
        const std::optional<int> by = parse_uint(text, p);
        std::string_view inner = text.substr(0, slash);
        if (!inner.empty() && inner.front() == '(' && inner.back() == ')') inner = inner.substr(1, inner.size() - 2);
        if (!by || p != text.size() || *by < 2 || *by > 255) malformed(text);
        DiceExpr out = parse(inner, subtracted);
        if (out.is_fixed() || out.divide != 0) malformed(text);
        out.divide = static_cast<std::uint8_t>(*by);
        return out;
    }

    std::size_t pos = 0;
    const std::optional<int> lead = parse_uint(text, pos);
    if (pos == text.size()) {
        if (!lead) {
            malformed(text);
        }
        return DiceExpr::fixed(*lead);  // plain integer
    }
    if (text[pos] != 'D' && text[pos] != 'd') {
        malformed(text);
    }
    ++pos;
    const int num_dice = lead.value_or(1);
    const std::optional<int> sides = parse_uint(text, pos);
    if (!sides || (*sides != 3 && *sides != 6) || num_dice < 1 || num_dice > 20) {
        malformed(text);
    }
    int modifier = 0;
    if (pos < text.size()) {
        const bool minus = subtracted && text[pos] == '-';
        if (text[pos] != '+' && !minus) {
            malformed(text);
        }
        ++pos;
        const std::optional<int> mod = parse_uint(text, pos);
        if (!mod || pos != text.size()) {
            malformed(text);
        }
        modifier = minus ? -*mod : *mod;
    }
    return DiceExpr{static_cast<std::uint8_t>(num_dice), static_cast<std::uint8_t>(*sides),
                    static_cast<std::int16_t>(modifier)};
}

}  // namespace

std::string to_string(const DiceExpr& expr) {
    if (expr.is_fixed()) {
        return std::to_string(expr.modifier);
    }
    std::string out;
    if (expr.num_dice > 1) {
        out += std::to_string(expr.num_dice);
    }
    out += 'D';
    out += std::to_string(expr.sides);
    if (expr.modifier > 0) {
        out += '+';
        out += std::to_string(expr.modifier);
    } else if (expr.modifier < 0) {  // D-183: a random value a rule subtracts from ("D6-1")
        out += std::to_string(expr.modifier);
    }
    if (expr.divide > 1) {  // M161 (D-167)
        if (expr.modifier != 0) out = "(" + out + ")";
        out += '/';
        out += std::to_string(expr.divide);
    }
    return out;
}

}  // namespace wh40k::core

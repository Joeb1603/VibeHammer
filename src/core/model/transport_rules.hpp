#pragma once

// M213 (D-243): what a datasheet's transport capacity (18.01, core/model/transport.hpp) says of a model and of a load,
// written once: the army list's check (data/army_list.cpp, a datasheet's keywords) and play (state/transports.cpp, a
// model's keywords and the records in play) differ only in how a keyword is looked up. `has` is that lookup, a datasheet's
// name counted as a keyword (app 02.01.01, D-211); `wounds` is the model's W characteristic.

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "core/model/transport.hpp"

namespace wh40k::core {

// The spaces a unit takes: in the capacity (`main`), in its second pool (`also`, M185, D-211) and in its other load
// (`other`, M213, D-243).
struct TransportLoad {
    int main = 0;
    int also = 0;
    int other = 0;
    TransportLoad& operator+=(const TransportLoad& o) {
        main += o.main;
        also += o.also;
        other += o.other;
        return *this;
    }
};

// The pool a model takes its space in: the first it is eligible for.
enum class TransportPlace { Main, Also, Other, None };

template <typename Has>
[[nodiscard]] bool has_every_keyword(const std::vector<std::string>& keywords, const Has& has) {
    return std::all_of(keywords.begin(), keywords.end(), [&](const std::string& k) { return has(k); });
}

// Why a model isn't eligible for the capacity itself: each keyword it lacks, then each exclusion it meets, as the
// parenthesis of a problem; empty when it is eligible.
template <typename Has>
[[nodiscard]] std::vector<std::string> transport_refusals(const TransportCapacity& cap, const Has& has) {
    std::vector<std::string> out;
    for (const std::string& k : cap.keywords) {
        if (!has(k)) out.push_back("it is not " + k);
    }
    if (!cap.any_of.empty() && std::none_of(cap.any_of.begin(), cap.any_of.end(),
                                            [&](const auto& set) { return has_every_keyword(set, has); })) {
        std::string sets;
        for (const std::vector<std::string>& set : cap.any_of) {
            if (!sets.empty()) sets += ", ";
            for (std::size_t i = 0; i < set.size(); ++i) sets += (i > 0 ? " " : "") + set[i];
        }
        out.push_back("it is none of: " + sets);
    }
    for (const std::string& k : cap.excluded_keywords) {
        if (has(k)) out.push_back("it can't transport " + k + " models");
    }
    for (const TransportExclusion& x : cap.excluded_unless) {
        if (has(x.keyword) && std::none_of(x.unless.begin(), x.unless.end(), [&](const std::string& k) { return has(k); })) {
            out.push_back("it can't transport " + x.keyword + " models");
        }
    }
    return out;
}

template <typename Has>
[[nodiscard]] TransportPlace transport_place(const TransportCapacity& cap, const Has& has, int wounds) {
    if (transport_refusals(cap, has).empty()) return TransportPlace::Main;
    if (cap.also && has_every_keyword(cap.also->keywords, has)) return TransportPlace::Also;
    if (cap.other && has_every_keyword(cap.other->keywords, has) &&
        (cap.other->wounds_at_most == 0 || wounds <= cap.other->wounds_at_most)) {
        return TransportPlace::Other;
    }
    return TransportPlace::None;
}

// The space a model takes in the capacity itself: the highest of the costs that count for it, else 1.
template <typename Has>
[[nodiscard]] int transport_cost(const TransportCapacity& cap, const Has& has, int wounds) {
    int spaces = 1;
    for (const TransportCost& c : cap.costs) {
        if ((c.keyword.empty() || has(c.keyword)) && (c.wounds_over == 0 || wounds > c.wounds_over)) {
            spaces = std::max(spaces, c.models);
        }
    }
    return spaces;
}

// Why a unit (`who`: "it", "unit 3") with the load `need` doesn't fit the TRANSPORT (`where`) with `used` already taken,
// rule-cited; nullopt when it fits.
[[nodiscard]] std::optional<std::string> transport_load_problem(const TransportCapacity& cap, const TransportLoad& used,
                                                                const TransportLoad& need, const std::string& who,
                                                                const std::string& where);

}  // namespace wh40k::core

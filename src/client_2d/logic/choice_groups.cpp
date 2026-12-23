#include "choice_groups.hpp"

#include <algorithm>

namespace wh40k::client {

namespace {

std::string heading_of(const std::string& label) {
    const std::size_t at = label.find(": ");
    return at == std::string::npos ? std::string() : label.substr(0, at);
}

ChoiceGroup single(const std::string& label, std::size_t index) {
    return ChoiceGroup{std::string(), {index}, {label}};
}

}  // namespace

std::vector<ChoiceGroup> group_choices(const std::vector<std::string>& labels, std::size_t min_labels) {
    std::vector<ChoiceGroup> out;
    if (labels.size() < min_labels) {
        for (std::size_t i = 0; i < labels.size(); ++i) out.push_back(single(labels[i], i));
        return out;
    }
    const auto shared = [&](const std::string& h) {
        return !h.empty() && std::count_if(labels.begin(), labels.end(),
                                           [&](const std::string& l) { return heading_of(l) == h; }) > 1;
    };
    for (std::size_t i = 0; i < labels.size(); ++i) {
        const std::string h = heading_of(labels[i]);
        if (!shared(h)) {
            out.push_back(single(labels[i], i));
            continue;
        }
        const auto it = std::find_if(out.begin(), out.end(), [&](const ChoiceGroup& g) { return g.heading == h; });
        ChoiceGroup& g = it != out.end() ? *it : out.emplace_back(ChoiceGroup{h, {}, {}});
        g.indices.push_back(i);
        g.items.push_back(labels[i].substr(h.size() + 2));
    }
    return out;
}

}  // namespace wh40k::client

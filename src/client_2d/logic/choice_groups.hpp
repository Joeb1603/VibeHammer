#pragma once

// Look A (D-190, part 3): a long list of answers grouped by what they are, so the action panel shows a few headings
// instead of one button per stratagem, cost and unit (the playability review's finding 10).

#include <cstddef>
#include <string>
#include <vector>

namespace wh40k::client {

struct ChoiceGroup {
    std::string heading;               // the labels' shared part before ": " ("PREDATORY IMPERATIVE (1 CP)"); empty: ungrouped
    std::vector<std::size_t> indices;  // into the labels, in their order
    std::vector<std::string> items;    // each label's own part (after ": "), or the whole label when ungrouped
};

// The labels grouped by the part before their first ": ", groups in the order first met. A label without ": ", or one
// whose heading no other label shares, stays a group of its own with an empty heading and its whole label. Fewer than
// `min_labels` labels give one ungrouped group per label (short lists are shown as they were).
[[nodiscard]] std::vector<ChoiceGroup> group_choices(const std::vector<std::string>& labels, std::size_t min_labels = 7);

}  // namespace wh40k::client

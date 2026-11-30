#pragma once

// M111 (D-113): 18.01 Transport Capacity as datasheet data. "TRANSPORT models have a transport capacity listed on their
// datasheet. This determines the type and maximum number of friendly models that are eligible to embark within them."
// A datasheet's "transport" block (D-113 part 2; the fetch tool doesn't read BSData's free text yet): up to `capacity`
// models; a model is eligible to embark when it has every keyword of `keywords` (02.05: faction keywords count; per
// model, D-109) and none of `excluded_keywords`; a model with a keyword of `costs` takes up the space of that many
// models (of several, the highest), any other 1. One-model TRANSPORTs only (checked at load).

#include <string>
#include <vector>

namespace wh40k::core {

// "Each <keyword> model takes up the space of <models> models."
struct TransportCost {
    std::string keyword;
    int models = 2;
    friend bool operator==(const TransportCost&, const TransportCost&) = default;
};

struct TransportCapacity {
    int capacity = 0;
    std::vector<std::string> keywords;           // every one required (e.g. "Infantry")
    std::vector<std::string> excluded_keywords;  // any one excludes (e.g. "Terminator")
    std::vector<TransportCost> costs;
    std::string text;  // the datasheet's wording, shown
    friend bool operator==(const TransportCapacity&, const TransportCapacity&) = default;
};

// Load-time bounds (D-113 part 2).
inline constexpr int kMaxTransportCapacity = 100;
inline constexpr int kMinTransportCost = 2;
inline constexpr int kMaxTransportCost = 10;

}  // namespace wh40k::core

#pragma once

// M111 (D-113): 18.01 Transport Capacity as datasheet data. "TRANSPORT models have a transport capacity listed on their
// datasheet. This determines the type and maximum number of friendly models that are eligible to embark within them."
// A datasheet's "transport" block (D-113 part 2; the fetch tool doesn't read BSData's free text yet): up to `capacity`
// models; a model is eligible to embark when it has every keyword of `keywords` (02.05: faction keywords count; per
// model, D-109) and none of `excluded_keywords`; a model with a keyword of `costs` takes up the space of that many
// models (of several, the highest), any other 1. One-model TRANSPORTs only (checked at load). What a block says of a model
// is read in one place, core/model/transport_rules.hpp, by the army list's checks and by play (M213, D-243). A keyword
// here may be a datasheet's name (app 02.01.01), in every field.

#include <optional>
#include <string>
#include <vector>

namespace wh40k::core {

// "Each <keyword> model takes up the space of <models> models."
struct TransportCost {
    std::string keyword;
    int models = 2;
    // M213 (D-243): "with a Wounds characteristic of more than 1" (the Tyrannocyte): only models of W above this. JSON
    // "wounds_over", omitted at 0; with it the keyword may be empty (the Hierophant: every such model).
    int wounds_over = 0;
    friend bool operator==(const TransportCost&, const TransportCost&) = default;
};

// M185 (D-211): a second pool beside the capacity: "and 1 NECRONS INFANTRY CHARACTER model" (the Ghost Ark): a model
// not eligible for the capacity's own keywords that has every keyword of `keywords` takes one of its spaces.
struct TransportPool {
    int capacity = 0;
    std::vector<std::string> keywords;
    friend bool operator==(const TransportPool&, const TransportPool&) = default;
};

// M213 (D-243): "it cannot transport YNNARI models (excluding ASURYANI, YVRAINE and THE VISARCH models)" (the Wave
// Serpent): a model with `keyword` and none of `unless`.
struct TransportExclusion {
    std::string keyword;
    std::vector<std::string> unless;
    friend bool operator==(const TransportExclusion&, const TransportExclusion&) = default;
};

// M213 (D-243): one load or another: "20 TYRANIDS INFANTRY models, or 1 TYRANIDS MONSTER model with a Wounds
// characteristic of 12 or less" (the Tyrannocyte): up to `capacity` models with every keyword of `keywords` (and a W of
// at most `wounds_at_most`; 0: any), each taking one space. While one is embarked the TRANSPORT's own capacity is `with`
// instead: 0, or "while transporting 1 DREADNOUGHT unit, this unit also has a transport capacity of 6 ADEPTUS CUSTODES
// INFANTRY models" (the Orion Assault Dropship).
struct TransportAlternative {
    int capacity = 0;
    std::vector<std::string> keywords;
    int wounds_at_most = 0;  // JSON omitted at 0
    int with = 0;            // JSON omitted at 0
    friend bool operator==(const TransportAlternative&, const TransportAlternative&) = default;
};

struct TransportCapacity {
    int capacity = 0;
    std::vector<std::string> keywords;           // every one required (e.g. "Infantry")
    std::vector<std::string> excluded_keywords;  // any one excludes (e.g. "Terminator")
    std::vector<TransportCost> costs;
    std::string text;  // the datasheet's wording, shown
    // M185 (D-211): "a transport capacity of 1 NECRONS INFANTRY unit" (the Night Scythe): `capacity` counts units, each
    // taking one space whatever its models (no `costs`, no `also`). JSON "units": true, omitted otherwise.
    bool units = false;
    std::optional<TransportPool> also;  // M185 (D-211): JSON "also": {"capacity", "keywords"}, omitted when absent
    // M213 (D-243): "11 SKITARII INFANTRY or TECH-PRIEST INFANTRY models", "models from the following units: ...": a model
    // needs every keyword of one of these sets (and of `keywords`, then empty). JSON "any_of", omitted when empty.
    std::vector<std::vector<std::string>> any_of;
    std::vector<TransportExclusion> excluded_unless;  // M213 (D-243): JSON "excluded_unless", omitted when empty
    std::optional<TransportAlternative> other;        // M213 (D-243): JSON "or", omitted when absent
    friend bool operator==(const TransportCapacity&, const TransportCapacity&) = default;
};

// Load-time bounds (D-113 part 2).
inline constexpr int kMaxTransportCapacity = 100;
inline constexpr int kMinTransportCost = 2;
inline constexpr int kMaxTransportCost = 10;

}  // namespace wh40k::core

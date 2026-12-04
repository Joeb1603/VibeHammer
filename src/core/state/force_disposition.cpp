// M123 (D-125): the five force dispositions' names (core/state/force_disposition.hpp).

#include "core/state/force_disposition.hpp"

namespace wh40k::core {

std::string_view force_disposition_name(ForceDisposition d) {
    switch (d) {
        case ForceDisposition::TakeAndHold: return "take_and_hold";
        case ForceDisposition::PurgeTheFoe: return "purge_the_foe";
        case ForceDisposition::Reconnaissance: return "reconnaissance";
        case ForceDisposition::PriorityAssets: return "priority_assets";
        case ForceDisposition::Disruption: return "disruption";
    }
    return "take_and_hold";
}

std::optional<ForceDisposition> force_disposition_from_name(std::string_view name) {
    for (const ForceDisposition d : kForceDispositions) {
        if (force_disposition_name(d) == name) return d;
    }
    return std::nullopt;
}

std::string_view force_disposition_title(ForceDisposition d) {
    switch (d) {
        case ForceDisposition::TakeAndHold: return "Take and Hold";
        case ForceDisposition::PurgeTheFoe: return "Purge the Foe";
        case ForceDisposition::Reconnaissance: return "Reconnaissance";
        case ForceDisposition::PriorityAssets: return "Priority Assets";
        case ForceDisposition::Disruption: return "Disruption";
    }
    return "Take and Hold";
}

}  // namespace wh40k::core

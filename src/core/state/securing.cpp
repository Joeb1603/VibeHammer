#include "core/state/securing.hpp"

namespace wh40k::core {

std::string secure_rule_timing_text(const SecureRule& rule) {
    return "the end of your " + std::string(phase_name(rule.at_end_of)) + " phase";
}

}  // namespace wh40k::core

#include "core/model/transport_rules.hpp"

namespace wh40k::core {

std::optional<std::string> transport_load_problem(const TransportCapacity& cap, const TransportLoad& used,
                                                  const TransportLoad& need, const std::string& who,
                                                  const std::string& where) {
    const auto left = [](int capacity, int taken) { return std::to_string(std::max(0, capacity - taken)); };
    if (cap.also && need.also > 0 && used.also + need.also > cap.also->capacity) {  // M185 (D-211)
        return "18.01 (D-211): " + who + " has " + std::to_string(need.also) + " model(s) for " + where +
               "'s capacity of " + std::to_string(cap.also->capacity) + " such model(s), with " +
               left(cap.also->capacity, used.also) + " left";
    }
    if (cap.units) {  // M185 (D-211)
        if (used.main + need.main <= cap.capacity) return std::nullopt;
        return "18.01: " + where + " has a transport capacity of " + std::to_string(cap.capacity) + " unit(s), and " +
               std::to_string(used.main) + " already embarked";
    }
    // M213 (D-243): one load or another.
    if (cap.other && used.other + need.other > 0) {
        if (need.other > 0 && used.other + need.other > cap.other->capacity) {
            return "18.01 (D-243): " + who + " has " + std::to_string(need.other) + " model(s) for " + where +
                   "'s other load of " + std::to_string(cap.other->capacity) + " such model(s), with " +
                   left(cap.other->capacity, used.other) + " left";
        }
        if (used.main + need.main > cap.other->with) {
            return "18.01 (D-243): " + where + " carries one load or the other: with " +
                   std::to_string(used.other + need.other) + " such model(s) aboard its transport capacity is " +
                   std::to_string(cap.other->with) + ", not " + std::to_string(used.main + need.main);
        }
        return std::nullopt;
    }
    if (need.main > 0 && used.main + need.main > cap.capacity) {
        return "18.01: " + who + " takes up the space of " + std::to_string(need.main) + " models, and " + where +
               " has " + left(cap.capacity, used.main) + " left of its transport capacity of " +
               std::to_string(cap.capacity);
    }
    return std::nullopt;
}

}  // namespace wh40k::core

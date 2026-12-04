// M127 (D-129): the secondary missions' names (core/state/secondary.hpp).

#include "core/state/secondary.hpp"

namespace wh40k::core {

namespace {

template <typename E, std::size_t N>
std::optional<E> from_names(std::string_view name, const std::array<E, N>& all, std::string_view (*to)(E)) {
    for (const E e : all) {
        if (to(e) == name) return e;
    }
    return std::nullopt;
}

}  // namespace

std::string_view secondary_mode_name(SecondaryMode mode) {
    switch (mode) {
        case SecondaryMode::Undecided: return "undecided";
        case SecondaryMode::Fixed: return "fixed";
        case SecondaryMode::Tactical: return "tactical";
    }
    return "undecided";
}

std::optional<SecondaryMode> secondary_mode_from_name(std::string_view name) {
    return from_names(name, std::array{SecondaryMode::Undecided, SecondaryMode::Fixed, SecondaryMode::Tactical},
                      secondary_mode_name);
}

std::string_view when_drawn_redraw_name(WhenDrawnRedraw redraw) {
    switch (redraw) {
        case WhenDrawnRedraw::None: return "none";
        case WhenDrawnRedraw::Discard: return "discard";
        case WhenDrawnRedraw::ShuffleBack: return "shuffle_back";
    }
    return "none";
}

std::optional<WhenDrawnRedraw> when_drawn_redraw_from_name(std::string_view name) {
    return from_names(name, std::array{WhenDrawnRedraw::None, WhenDrawnRedraw::Discard, WhenDrawnRedraw::ShuffleBack},
                      when_drawn_redraw_name);
}

std::string_view secondary_step_name(SecondaryStep step) {
    switch (step) {
        case SecondaryStep::Draw: return "draw";
        case SecondaryStep::WhenDrawn: return "when_drawn";
        case SecondaryStep::Swap: return "swap";
        case SecondaryStep::Achieve: return "achieve";
        case SecondaryStep::Discard: return "discard";
    }
    return "draw";
}

std::optional<SecondaryStep> secondary_step_from_name(std::string_view name) {
    return from_names(name,
                      std::array{SecondaryStep::Draw, SecondaryStep::WhenDrawn, SecondaryStep::Swap,
                                 SecondaryStep::Achieve, SecondaryStep::Discard},
                      secondary_step_name);
}

std::string_view secondary_discard_name(SecondaryDiscard why) {
    switch (why) {
        case SecondaryDiscard::WhenDrawn: return "when_drawn";
        case SecondaryDiscard::ShuffledBack: return "shuffled_back";
        case SecondaryDiscard::Swap: return "swap";
        case SecondaryDiscard::EndOfTurn: return "end_of_turn";
    }
    return "when_drawn";
}

std::optional<SecondaryDiscard> secondary_discard_from_name(std::string_view name) {
    return from_names(name,
                      std::array{SecondaryDiscard::WhenDrawn, SecondaryDiscard::ShuffledBack, SecondaryDiscard::Swap,
                                 SecondaryDiscard::EndOfTurn},
                      secondary_discard_name);
}

}  // namespace wh40k::core

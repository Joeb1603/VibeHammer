#pragma once

// D-159 (the playtest feedback of 2026-12-12, item 5): who is attacking whom. While a unit's attacks are resolved
// (GameState::flow.attack: a Shooting phase volley, Fire Overwatch's snap shooting, a fight), each attacking model's
// line to the target unit it attacks, coloured by weapon, with the batch being resolved now marked, and a one-line
// banner ("Termagants shooting at Intercessor Squad: Fleshborer"). The client keeps the last view up while its dice
// cards are still showing (AttackViewHold), so the bot's attacks stay drawn as its dice are read. No raylib.

#include <optional>
#include <string>
#include <vector>

#include "core/rules/terrain.hpp"
#include "core/state/game_state.hpp"
#include "session.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

enum class AttackLineState { Waiting, Now, Done };

struct AttackLine {
    core::ModelId model;          // the attacking model
    core::UnitId target;          // the unit it attacks
    core::Position from;          // the model's position
    core::Position to;            // the target unit's model closest to it
    int weapon = 0;               // index into AttackView::weapons (its colour)
    AttackLineState state = AttackLineState::Waiting;
    friend bool operator==(const AttackLine&, const AttackLine&) = default;
};

struct AttackWeapon {
    std::string name;  // "Fleshborer", or the profile name of a weapon with several ("Bolt rifle - Rapid fire")
    Rgb colour;
    friend bool operator==(const AttackWeapon&, const AttackWeapon&) = default;
};

struct AttackView {
    core::UnitId attacker;
    core::Side side = core::Side::A;
    std::vector<AttackLine> lines;      // one per attacking model, weapon and target
    std::vector<AttackWeapon> weapons;  // in order of first use
    std::string banner;                 // "Termagants shooting at Intercessor Squad: Fleshborer"
    bool melee = false;                 // a fight: its lines need no line of sight
    friend bool operator==(const AttackView&, const AttackView&) = default;
};

// The view of the attacks being resolved now (or declared and waiting for the rules their selection triggered,
// FlowState::deferred_shooting, D-185); nullopt when no unit's attacks are.
[[nodiscard]] std::optional<AttackView> attack_view(const core::GameState& state);

// The view of the last attack started in `log` from entry `from` on (its ShootingStarted or MeleeAttacksDeclared event),
// drawn on `shown` (the state on screen while its dice show: the one before the action), every line Now; nullopt when
// none started. For an attack resolved within one submit, which no drawn state holds (Codex's review of PR 109).
[[nodiscard]] std::optional<AttackView> attack_view_of_events(const core::GameState& shown,
                                                              const std::vector<LogEntry>& log, std::size_t from);

// The colour of the n-th weapon of a view (a fixed palette that reads on the board, repeating).
[[nodiscard]] Rgb attack_weapon_colour(int index);

// D-190 part 27 (Joe's playtest of 2026-12-26: "these are allowed to shoot through wall?"): where a shot's line is
// drawn: along a line of sight the model really has to the target (core's clear_sight_line), so that a legal shot isn't
// drawn through a wall; nullopt when it has none (indirect fire). Each is worked out once and kept until the shooting
// model or the target unit's models move or leave; when the models it could see are casualties, its last line stays.
class SightLines {
public:
    [[nodiscard]] std::optional<core::SightLine> between(const core::GameState& state, core::ModelId model,
                                                         core::UnitId target);
    void clear() noexcept { kept_.clear(); }

private:
    struct Kept {
        core::ModelId model;
        core::UnitId target;
        core::Position from;
        std::vector<core::Position> targets;
        std::optional<core::SightLine> line;
    };
    std::vector<Kept> kept_;
};

// Keeps the last attack view while the client still shows its dice cards: update() each frame with the state and
// whether a dice card is up; the view goes once neither has it.
class AttackViewHold {
public:
    void update(const core::GameState& state, bool dice_showing);
    // Takes `view` (attack_view_of_events after a submit, on `shown`) when there is one; kept as update() keeps any.
    void capture(const core::GameState& shown, std::optional<AttackView> view);
    [[nodiscard]] const std::optional<AttackView>& view() const noexcept { return view_; }
    void clear() noexcept { view_.reset(); }

private:
    // Draws a shooting view's lines along the lines of sight on `state` (D-190 part 27).
    void aim(const core::GameState& state, AttackView& view);
    std::optional<AttackView> view_;
    SightLines sight_;
};

}  // namespace wh40k::client

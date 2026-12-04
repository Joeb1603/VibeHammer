import os, sys
os.chdir('/home/user/VibeHammer')

def edit(path, old, new, count=1):
    s = open(path).read()
    n = s.count(old)
    if n != count:
        print(f'FAIL {path}: found {n}: {old[:80]!r}')
        sys.exit(1)
    open(path, 'w').write(s.replace(old, new))

R = 'src/core/rules/scoring.cpp'
edit(R, '''    return std::any_of(ms->tags.begin(), ms->tags.end(), [&](const MissionTag& t) {
        return t.name == f.name && t.subject == subject && (!by || t.owner == *by) && (!f.this_turn || t.turn == now);
    });
}''', '''    return std::any_of(ms->tags.begin(), ms->tags.end(), [&](const MissionTag& t) {
        if (t.name != f.name || t.subject != subject || (by && t.owner != *by) || (f.this_turn && t.turn != now)) {
            return false;
        }
        if (!f.about_within_range) return true;
        // M128 (D-130): the unit the tag is about is on the battlefield within range of the tagged objective.
        if (!t.about || t.about->kind != SubjectKind::Unit || subject.kind != SubjectKind::Objective) return false;
        const Unit* u = state.find_unit(UnitId{t.about->index});
        if (u == nullptr || is_destroyed(*u)) return false;
        const std::vector<std::size_t> in_range = objectives_in_range(state, *u);
        return std::find(in_range.begin(), in_range.end(), std::size_t{subject.index}) != in_range.end();
    });
}''')
edit(R, '''    if (const std::optional<Side> c = side_of(f.controlled_by, you); c && o.controller != *c) return false;
    if (f.kind && o.kind != *f.kind) return false;''', '''    if (const std::optional<Side> c = side_of(f.controlled_by, you); c && o.controller != *c) return false;
    if (const std::optional<Side> c = side_of(f.not_controlled_by, you); c && o.controller == *c) return false;  // D-130
    if (f.kind && o.kind != *f.kind) return false;''')
edit(R, '''bool unit_passes(const GameState& state, Side you, const Unit& u, const ScoringCount& c, const Items& those) {
    if (const std::optional<Side> s = side_of(c.side, you); s && u.side != *s) return false;
    if (c.not_aircraft_or_battle_shocked && (is_aircraft(u) || u.battle_shocked)) return false;''',
'''bool unit_passes(const GameState& state, Side you, const Unit& u, const ScoringCount& c, const Items& those) {
    if (const std::optional<Side> s = side_of(c.side, you); s && u.side != *s) return false;
    if (c.not_aircraft_or_battle_shocked && (is_aircraft(u) || u.battle_shocked)) return false;
    // M128 (D-130): a starting strength of X or more; one or more CHARACTER models, or models with W of X or more
    // (D-106's per-model characteristics; destroyed models are removed from Unit::models); within X" of an edge.
    if (u.starting_strength < c.starting_strength_at_least) return false;
    if (c.character && std::none_of(u.models.begin(), u.models.end(), [&u](const Model& m) { return is_character(u, m); })) {
        return false;
    }
    if (c.model_wounds_at_least > 0 &&
        std::none_of(u.models.begin(), u.models.end(),
                     [&c](const Model& m) { return m.characteristics.wounds >= c.model_wounds_at_least; })) {
        return false;
    }
    if (c.within_edge_in > 0.0f && !unit_within_any_edge(state, u, inches_to_mm(c.within_edge_in))) return false;''')
edit(R, '''// A unit on the battlefield against the unit filters''', '''// M128 (D-130): within X of one or more battlefield edges (any model, D-009).
bool unit_within_any_edge(const GameState& state, const Unit& u, float mm) {
    for (const BattlefieldEdge e : {BattlefieldEdge::North, BattlefieldEdge::South, BattlefieldEdge::East,
                                    BattlefieldEdge::West}) {
        if (unit_within_edge(state, u, e, mm)) return true;
    }
    return false;
}

// A unit on the battlefield against the unit filters''')
edit(R, '''Items unit_items(const GameState& state, Side you, const ScoringCount& c, const Items& those) {
    Items out;
    for (const Unit& u : state.units) {
        if (is_destroyed(u)) continue;  // D-123: units on the battlefield
        if (unit_passes(state, you, u, c, those)) out.push_back(u.id.v);
    }
    return out;
}''', '''Items unit_items(const GameState& state, Side you, const ScoringCount& c, const Items& those) {
    Items out;
    for (const Unit& u : state.units) {
        if (is_destroyed(u)) continue;  // D-123: units on the battlefield
        if (unit_passes(state, you, u, c, those)) out.push_back(u.id.v);
    }
    if (c.also == AlsoUnits::None) return out;
    // M128 (D-130): also the units embarked within a TRANSPORT on the battlefield, or every unit not destroyed
    // (embarked anywhere, in strategic reserves); by unit id.
    for (const EmbarkedUnit& e : state.embarked) {
        const Unit* transport = state.find_unit(e.transport);
        const bool on_battlefield = transport != nullptr && !is_destroyed(*transport);
        if ((on_battlefield || c.also == AlsoUnits::NotDestroyed) && !is_destroyed(e.unit) &&
            unit_passes(state, you, e.unit, c, those)) {
            out.push_back(e.unit.id.v);
        }
    }
    if (c.also == AlsoUnits::NotDestroyed) {
        for (const Unit& u : state.reserves) {
            if (!is_destroyed(u) && unit_passes(state, you, u, c, those)) out.push_back(u.id.v);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

// M128 (D-130): Outflank's "two or more friendly units ... are within 6" of opposite battlefield edges and one or more
// of those units is not within your territory". A pair of opposite edges (0: the west and east edges, 1: the south and
// north edges; the Designer's Note: "those parallel to each other") counts when two different units passing the
// count's unit filters are within X" of its two edges, one of each, and (with `one_not_within`) one or both of them are
// not within that region.
Items opposite_edge_items(const GameState& state, Side you, const ScoringCount& c) {
    Items out;
    ScoringCount filters = c;
    filters.within_edge_in = 0.0f;
    const float mm = inches_to_mm(c.within_edge_in);
    std::vector<const Unit*> units;
    for (const Unit& u : state.units) {
        if (!is_destroyed(u) && unit_passes(state, you, u, filters, {})) units.push_back(&u);
    }
    const std::array<std::array<BattlefieldEdge, 2>, 2> pairs{{{BattlefieldEdge::West, BattlefieldEdge::East},
                                                               {BattlefieldEdge::South, BattlefieldEdge::North}}};
    for (std::size_t p = 0; p < pairs.size(); ++p) {
        bool found = false;
        for (const Unit* a : units) {
            if (found || !unit_within_edge(state, *a, pairs[p][0], mm)) continue;
            for (const Unit* b : units) {
                if (b->id.v == a->id.v || !unit_within_edge(state, *b, pairs[p][1], mm)) continue;
                if (c.one_not_within != ScoringRegion::None &&
                    unit_in_region(state, *a, c.one_not_within, you, false) &&
                    unit_in_region(state, *b, c.one_not_within, you, false)) {
                    continue;
                }
                found = true;
                break;
            }
        }
        if (found) out.push_back(static_cast<std::uint32_t>(p));
    }
    return out;
}''')
edit(R, '''    const int turn = turn_number(state, which_turn(c));
    const std::optional<Side> s = side_of(c.side, you);
    for (std::size_t i = 0; i < ms->history.destroyed_models.size(); ++i) {''', '''    const int turn = turn_number(state, which_turn(c));
    const std::optional<Side> s = side_of(c.side, you);
    if (c.during_battle) {
        // M128 (D-130): the CHARACTER models that player has lost during the battle (D-121's count), as 0 .. n-1.
        if (!s) return out;
        for (int i = 0; i < ms->history.character_models_destroyed[side_index(*s)]; ++i) {
            out.push_back(static_cast<std::uint32_t>(i));
        }
        return out;
    }
    for (std::size_t i = 0; i < ms->history.destroyed_models.size(); ++i) {''')
edit(R, '''        case ScoringSet::TableQuarters: out = quarter_items(state, side, count); break;
    }
    if (count.of_those) {''', '''        case ScoringSet::TableQuarters: out = quarter_items(state, side, count); break;
        case ScoringSet::OppositeEdges: out = opposite_edge_items(state, side, count); break;
    }
    if (count.of_those) {''')
# allowed_part
edit(R, '''            a.destroyed_units_of = c.destroyed_units_of;  // M122 (D-124), with its turn
            if (c.destroyed_units_of) a.previous_turn = c.previous_turn;
            break;''', '''            a.destroyed_units_of = c.destroyed_units_of;  // M122 (D-124), with its turn
            if (c.destroyed_units_of) a.previous_turn = c.previous_turn;
            a.starting_strength_at_least = c.starting_strength_at_least;  // M128 (D-130)
            a.character = c.character;
            a.model_wounds_at_least = c.model_wounds_at_least;
            a.also = c.also;
            a.within_edge_in = c.within_edge_in;
            break;''')
edit(R, '''            a.character = c.character;
            a.wounds_at_least = c.wounds_at_least;
            break;''', '''            a.character = c.character;
            a.wounds_at_least = c.wounds_at_least;
            a.during_battle = c.during_battle;  // M128 (D-130)
            break;''')
edit(R, '''        case ScoringSet::TableQuarters:
            a.side = c.side;
            a.not_aircraft_or_battle_shocked = c.not_aircraft_or_battle_shocked;
            a.not_within_centre_in = c.not_within_centre_in;
            break;
    }
    return a;''', '''        case ScoringSet::TableQuarters:
            a.side = c.side;
            a.not_aircraft_or_battle_shocked = c.not_aircraft_or_battle_shocked;
            a.not_within_centre_in = c.not_within_centre_in;
            break;
        case ScoringSet::OppositeEdges:  // M128 (D-130)
            a.side = c.side;
            a.not_aircraft_or_battle_shocked = c.not_aircraft_or_battle_shocked;
            a.within_edge_in = c.within_edge_in;
            a.one_not_within = c.one_not_within;
            break;
    }
    return a;''')
edit(R, '''void check_tag(const TagFilter& t, std::string_view where) {
    if (t.name.empty() && (t.by != Whose::You || t.this_turn)) fail(where, "a tag filter needs the tag's name");
}''', '''void check_tag(const TagFilter& t, std::string_view where) {
    if (t.name.empty() && (t.by != Whose::You || t.this_turn || t.about_within_range)) {
        fail(where, "a tag filter needs the tag's name");
    }
}''')
edit(R, '''    check_tag(c.area.tag, where);
    check_tag(c.unit_tag, where);''', '''    check_tag(c.area.tag, where);
    check_tag(c.unit_tag, where);
    if (c.area.tag.about_within_range || c.unit_tag.about_within_range ||
        (c.started_within_area && c.started_within_area->tag.about_within_range)) {
        fail(where, "only an objective's tag is about a unit within range of it (D-130)");
    }''')
edit(R, '''    if (c.starting_strength_at_least < 0 || c.wounds_at_least < 0) fail(where, "a minimum is negative");''',
'''    if (c.starting_strength_at_least < 0 || c.wounds_at_least < 0 || c.model_wounds_at_least < 0) {
        fail(where, "a minimum is negative");
    }
    // M128 (D-130).
    if (c.within_edge_in < 0.0f || c.within_edge_in > 100.0f || !std::isfinite(c.within_edge_in)) {
        fail(where, "a distance from the battlefield edges must be 0-100\\"");
    }
    if (c.set == ScoringSet::OppositeEdges && c.within_edge_in <= 0.0f) {
        fail(where, "an opposite_edges count says how close to the edges its units are (within_edge_in)");
    }
    if (region_needs_map(c.one_not_within)) needs.map = true;
    if (c.also != AlsoUnits::None &&
        (c.wholly_within != ScoringRegion::None || c.within != ScoringRegion::None ||
         c.not_within != ScoringRegion::None || c.within_centre_in > 0.0f || c.not_within_centre_in > 0.0f ||
         c.within_range || c.not_within_range || c.within_area_of_those_markers || c.within_edge_in > 0.0f)) {
        fail(where, "a count of units not on the battlefield takes no filter on where they are (D-130)");
    }
    if (c.during_battle && (!c.character || c.side == Whose::Any || c.previous_turn || c.wounds_at_least != 0)) {
        fail(where, "\\"during_battle\\" counts the CHARACTER models one player has lost (D-130)");
    }''')
# card rules check
edit(R, '''    if (r.remove_opponents_markers) bad("only \\"each time a friendly unit ends a move\\" removes markers");
}''', '''    if (r.remove_opponents_markers) bad("only \\"each time a friendly unit ends a move\\" removes markers");
    // M128 (D-130).
    if (r.for_each_objective && (kind != ItemKind::Unit || per_unit || r.tag.empty() || r.place_marker ||
                                 !r.otherwise.empty())) {
        bad("a selection for each objective selects units and tags that objective (D-130)");
    }
    if (r.opponent_selects && (per_unit || r.for_each_objective)) {
        bad("an opponent's selection is one selection (D-130)");
    }
}''')
edit(R, '''    if (!is_selection(r.when)) {
        if (!r.select.empty() || !r.otherwise.empty() || !r.for_each_unit_tagged.empty() || r.place_marker ||
            r.remove_unit_tag) {''', '''    if (!is_selection(r.when)) {
        if (!r.select.empty() || !r.otherwise.empty() || !r.for_each_unit_tagged.empty() || r.place_marker ||
            r.remove_unit_tag || r.for_each_objective || r.opponent_selects) {''')
edit(R, '''        const bool ok = d.card < m.cards.size() && d.rule < m.cards[d.card].rules.size() &&
                        is_selection(m.cards[d.card].rules[d.rule].when) &&
                        d.unit.has_value() == !m.cards[d.card].rules[d.rule].for_each_unit_tagged.empty() &&
                        (!d.unit || find_unit_anywhere(state, *d.unit) != nullptr);''', '''        const bool ok = d.card < m.cards.size() && d.rule < m.cards[d.card].rules.size() &&
                        is_selection(m.cards[d.card].rules[d.rule].when) &&
                        d.unit.has_value() == !m.cards[d.card].rules[d.rule].for_each_unit_tagged.empty() &&
                        (!d.unit || find_unit_anywhere(state, *d.unit) != nullptr) &&
                        // M128 (D-130): one per objective for a selection for each objective.
                        d.objective.has_value() == m.cards[d.card].rules[d.rule].for_each_objective &&
                        (!d.objective || *d.objective < m.objectives.size());''')
print('rules ok')

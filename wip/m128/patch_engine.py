import os, sys
os.chdir('/home/user/VibeHammer')

def edit(path, old, new, count=1):
    s = open(path).read()
    n = s.count(old)
    if n != count:
        print(f'FAIL {path}: found {n}: {old[:80]!r}')
        sys.exit(1)
    open(path, 'w').write(s.replace(old, new))

RC = 'src/core/rules/card_rules.cpp'
edit(RC, '''    const CardRule& rule = card.rules[due.rule];
    if (!is_selection(rule.when) || rule.select.empty()) return std::nullopt;''', '''    const CardRule& rule = card.rules[due.rule];
    if (!is_selection(rule.when) || rule.select.empty()) return std::nullopt;
    // M128 (D-130): a selection for each objective names its objective.
    if (rule.for_each_objective != due.objective.has_value() ||
        (due.objective && *due.objective >= state.mission->objectives.size())) {
        return std::nullopt;
    }''')
edit(RC, '''    return CardSelection{card.side, item_kind(rule.select.front().set), std::move(candidates), min, max};''',
'''    // M128 (D-130): "Your opponent selects ...".
    const Side chooser = rule.opponent_selects ? opponent(card.side) : card.side;
    return CardSelection{chooser, item_kind(rule.select.front().set), std::move(candidates), min, max};''')

E = 'src/core/engine/card_rules.cpp'
edit(E, '''// The index of the first due the decision answers (card, rule, unit), or none.
std::optional<std::size_t> due_index(const GameState& state, std::size_t card, std::size_t rule,
                                     std::optional<UnitId> unit) {
    const std::vector<SelectionDue>& dues = state.mission->selections_due;
    for (std::size_t i = 0; i < dues.size(); ++i) {
        if (dues[i].card == card && dues[i].rule == rule && dues[i].unit == unit) return i;
    }
    return std::nullopt;
}''', '''// The index of the first due the decision answers (card, rule, unit, objective), or none.
std::optional<std::size_t> due_index(const GameState& state, std::size_t card, std::size_t rule,
                                     std::optional<UnitId> unit, std::optional<std::size_t> objective) {
    const std::vector<SelectionDue>& dues = state.mission->selections_due;
    for (std::size_t i = 0; i < dues.size(); ++i) {
        if (dues[i].card == card && dues[i].rule == rule && dues[i].unit == unit && dues[i].objective == objective) {
            return i;
        }
    }
    return std::nullopt;
}''')
edit(E, '''        if (r.when != when) continue;
        if (r.for_each_unit_tagged.empty()) {
            m.selections_due.push_back(SelectionDue{ci, ri, std::nullopt});
            continue;
        }''', '''        if (r.when != when) continue;
        if (r.for_each_objective) {
            // M128 (D-130): "For each objective, you can select ...": one selection each, in objective order.
            for (std::size_t o = 0; o < m.objectives.size(); ++o) {
                m.selections_due.push_back(SelectionDue{ci, ri, std::nullopt, o});
            }
            continue;
        }
        if (r.for_each_unit_tagged.empty()) {
            m.selections_due.push_back(SelectionDue{ci, ri, std::nullopt, std::nullopt});
            continue;
        }''')
edit(E, '''                m.selections_due.push_back(SelectionDue{ci, ri, u.id});''',
'''                m.selections_due.push_back(SelectionDue{ci, ri, u.id, std::nullopt});''')
edit(E, '''            return PendingDecision{s->side, decision::SelectCardItems{due.card, due.rule, due.unit}};''',
'''            return PendingDecision{s->side, decision::SelectCardItems{due.card, due.rule, due.unit, due.objective}};''')
edit(E, '''    const std::optional<CardSelection> s = card_selection(state, SelectionDue{d.card, d.rule, d.unit});
    if (!s) return out;''', '''    const std::optional<CardSelection> s = card_selection(state, SelectionDue{d.card, d.rule, d.unit, d.objective});
    if (!s) return out;''')
edit(E, '''    for (std::vector<std::uint32_t>& p : picks) out.push_back(action::SelectCardItems{d.card, d.rule, d.unit, std::move(p)});''',
'''    for (std::vector<std::uint32_t>& p : picks) {
        out.push_back(action::SelectCardItems{d.card, d.rule, d.unit, std::move(p), d.objective});
    }''')
edit(E, '''    if (a.card != d.card || a.rule != d.rule || a.unit != d.unit) {
        return ValidationResult::failure("D-124: the decision is another card rule's selection");
    }
    const std::optional<CardSelection> s = card_selection(state, SelectionDue{d.card, d.rule, d.unit});''', '''    if (a.card != d.card || a.rule != d.rule || a.unit != d.unit || a.objective != d.objective) {
        return ValidationResult::failure("D-124: the decision is another card rule's selection");
    }
    const std::optional<CardSelection> s = card_selection(state, SelectionDue{d.card, d.rule, d.unit, d.objective});''')
edit(E, '''    const std::optional<CardSelection> s = card_selection(state, SelectionDue{a.card, a.rule, a.unit});
    const ItemKind kind = s ? s->kind : ItemKind::Objective;
    // The due answered, and every due passed over before it, are done.
    if (const std::optional<std::size_t> i = due_index(state, a.card, a.rule, a.unit)) {''', '''    const std::optional<CardSelection> s = card_selection(state, SelectionDue{a.card, a.rule, a.unit, a.objective});
    const ItemKind kind = s ? s->kind : ItemKind::Objective;
    // The due answered, and every due passed over before it, are done.
    if (const std::optional<std::size_t> i = due_index(state, a.card, a.rule, a.unit, a.objective)) {''')
edit(E, '''    for (const std::uint32_t item : a.items) {
        const MissionSubject subject = subject_of(kind, item);
        if (!rule.tag.empty()) {''', '''    for (const std::uint32_t item : a.items) {
        const MissionSubject subject = subject_of(kind, item);
        if (rule.for_each_objective && a.objective) {
            // M128 (D-130): the objective is tagged, about the unit selected (Burden of Trust's guard).
            events.push_back(
                add_tag(state, MissionTag{rule.tag, objective_subject(*a.objective), card.side, rule.lifetime, 0, subject}));
            continue;
        }
        if (!rule.tag.empty()) {''')

CL = 'src/client_2d/logic/action_text.cpp'
edit(CL, '''                const auto sel = core::card_selection(state, core::SelectionDue{x.card, x.rule, x.unit});''',
'''                const auto sel = core::card_selection(state, core::SelectionDue{x.card, x.rule, x.unit, x.objective});''')
edit(CL, '''                if (x.unit) s += " (" + unit_name(state, *x.unit) + ")";
                return s;''', '''                if (x.unit) s += " (" + unit_name(state, *x.unit) + ")";
                // M128 (D-130): a selection for each objective names its objective.
                if (x.objective) s += " (" + core::subject_label(state, core::objective_subject(*x.objective)) + ")";
                return s;''')
print('engine ok')

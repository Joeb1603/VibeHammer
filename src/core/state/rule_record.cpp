#include "core/state/rule_record.hpp"

#include <algorithm>
#include <initializer_list>

#include "core/data/load_error.hpp"
#include "core/model/unit_ability.hpp"

namespace wh40k::core {

namespace {

using Json = nlohmann::json;

constexpr std::array<std::string_view, 7> kKinds{"core_ability", "army_rule", "datasheet_ability", "wargear_ability",
                                                 "detachment_rule", "enhancement", "stratagem"};

// The keys of D-147's vocabulary that a later milestone adds (refused until then, with the milestone).
std::string later(std::string_view key) {
    static const std::array<std::pair<std::string_view, std::string_view>, 15> kLater{{
        {"for", "M148 (durations, 01.02.02)"},
        {"decision", "M148 (decisions)"},
        {"limit", "M148 (once per, 01.03.01)"},
        {"on", "M148 (triggers)"},
        {"stratagem", "M149 (stratagems)"},
        {"cp", "M149 (stratagems)"},
        {"target", "M149 (stratagems)"},
        {"move", "M150 (moves)"},
        {"test", "M148 (tests)"},
        {"mortal_wounds", "M148 (mortal wounds)"},
        {"heal", "M149 (heal)"},
        {"fight_on_death", "M151 (fight on death)"},
        {"select", "M148 (selections)"},
        {"while", "M148 (conditions beyond \"led\")"},
        {"when", "M149 (a stratagem's WHEN)"},
    }};
    for (const auto& [k, m] : kLater) {
        if (k == key) return std::string(m);
    }
    return {};
}

[[noreturn]] void fail(const std::string& where, const std::string& what) { throw DataError(where + ": " + what); }

void only_keys(const Json& j, std::initializer_list<std::string_view> keys, const std::string& where) {
    if (!j.is_object()) fail(where, "D-148: expected an object, not " + j.dump());
    for (auto it = j.begin(); it != j.end(); ++it) {
        if (std::find(keys.begin(), keys.end(), it.key()) != keys.end()) continue;
        const std::string m = later(it.key());
        fail(where, "D-148: '" + it.key() + "' " +
                        (m.empty() ? std::string("is not a key here (D-147 section 3)")
                                   : "is not read yet: " + m + " adds it (D-147 section 2)"));
    }
}

std::string text(const Json& j, std::string_view key, const std::string& where) {
    if (!j.contains(key)) fail(where, "D-148: missing '" + std::string(key) + "'");
    const Json& v = j.at(key);
    if (!v.is_string() || v.get<std::string>().empty()) {
        fail(where, "D-148: '" + std::string(key) + "' must be a non-empty string, not " + v.dump());
    }
    return v.get<std::string>();
}

int integer(const Json& v, std::string_view key, const std::string& where) {
    if (!v.is_number_integer()) fail(where, "D-148: '" + std::string(key) + "' must be a whole number, not " + v.dump());
    return v.get<int>();
}

std::vector<std::string> keywords(const Json& j, std::string_view key, const std::string& where) {
    std::vector<std::string> out;
    if (!j.contains(key)) return out;
    const Json& v = j.at(key);
    if (!v.is_array() || v.empty()) fail(where, "D-148: '" + std::string(key) + "' must be a non-empty list");
    for (const Json& k : v) {
        if (!k.is_string() || k.get<std::string>().empty()) fail(where, "D-148: a keyword must be a non-empty string");
        out.push_back(k.get<std::string>());
    }
    return out;
}

WeaponKind weapon_kind(const Json& v, const std::string& where) {
    if (v == "ranged") return WeaponKind::Ranged;
    if (v == "melee") return WeaponKind::Melee;
    fail(where, "D-148: a type is \"ranged\" or \"melee\", not " + v.dump());
}

RecordUnitFilter unit_filter(const Json& j, const std::string& where) {
    only_keys(j, {"side", "keywords", "not_keywords"}, where);
    RecordUnitFilter f;
    if (j.contains("side")) {
        const Json& s = j.at("side");
        if (s == "friendly") {
            f.friendly = true;
        } else if (s == "enemy") {
            f.friendly = false;
        } else {
            fail(where, "D-148: a side is \"friendly\" or \"enemy\", not " + s.dump());
        }
    }
    f.keywords = keywords(j, "keywords", where);
    f.not_keywords = keywords(j, "not_keywords", where);
    return f;
}

RecordAttackFilter attack_filter(const Json& j, const std::string& where) {
    only_keys(j, {"type", "against", "target"}, where);
    RecordAttackFilter f;
    if (j.contains("type")) f.type = weapon_kind(j.at("type"), where);
    if (j.contains("against")) {
        if (j.at("against") != true) fail(where, "D-148: \"against\" is true or omitted");
        f.against = true;
    }
    if (j.contains("target")) {
        if (f.against) fail(where, "D-148: an attack against the unit has no \"target\" filter");
        Json target = j.at("target");
        if (target.is_object() && target.contains("within_objective_range")) {
            // M147 (D-149): the target unit within range of one or more objectives (14.02), or of none.
            const Json& w = target.at("within_objective_range");
            if (!w.is_boolean()) fail(where, "D-149: \"within_objective_range\" is true or false");
            f.target_within_objective = w.get<bool>();
            target.erase("within_objective_range");
        }
        f.target = unit_filter(target, where + " target");
        if (f.target.friendly) fail(where, "D-148: an attack's target filter has no side");
    }
    return f;
}

// M147 (D-149): the rolls a record re-rolls or sets.
constexpr std::array<std::pair<RecordRoll, std::string_view>, 7> kRolls{{
    {RecordRoll::Hit, "hit"},
    {RecordRoll::Wound, "wound"},
    {RecordRoll::Save, "save"},
    {RecordRoll::Damage, "damage"},
    {RecordRoll::Advance, "advance"},
    {RecordRoll::Charge, "charge"},
    {RecordRoll::BattleShock, "battle_shock"},
}};

RecordRoll record_roll(const Json& j, const std::string& where) {
    for (const auto& [r, n] : kRolls) {
        if (j == n) return r;
    }
    fail(where, "D-149: a roll is \"hit\", \"wound\", \"save\", \"damage\", \"advance\", \"charge\" or "
                "\"battle_shock\", not " + j.dump());
}

bool is_attack_roll(RecordRoll r) { return r == RecordRoll::Hit || r == RecordRoll::Wound || r == RecordRoll::Damage; }

// A roll whose every die is a roll of its own (one per attack, or the advance roll's one D6): its 1s, or any of its
// dice, can be re-rolled one by one (01.05.02).
bool separate_dice(RecordRoll r) {
    return r == RecordRoll::Hit || r == RecordRoll::Wound || r == RecordRoll::Save || r == RecordRoll::Advance;
}

RecordAttackFilter roll_attacks(const Json& b, RecordRoll roll, const std::string& at) {
    if (!b.contains("attacks")) return {};
    if (!is_attack_roll(roll)) fail(at, "D-149: \"attacks\" goes with a hit, wound or damage roll");
    RecordAttackFilter f = attack_filter(b.at("attacks"), at + " attacks");
    if (f.against) fail(at, "D-149 (own decision): a re-roll or roll change is of the effect's own attacks' rolls");
    return f;
}

RecordReroll reroll_block(const Json& b, const std::string& at) {
    only_keys(b, {"roll", "dice", "attacks"}, at);
    RecordReroll r;
    if (!b.contains("roll")) fail(at, "D-148: missing 'roll'");
    r.roll = record_roll(b.at("roll"), at);
    const std::string dice = text(b, "dice", at);
    if (dice == "ones") {
        r.dice = RecordDice::Ones;
        if (!separate_dice(r.roll)) {
            fail(at, "D-149: \"ones\" re-rolls the 1s of a hit, wound, save or advance roll (a roll of dice added "
                     "together is re-rolled whole, 01.05.02)");
        }
    } else if (dice == "any") {
        r.dice = RecordDice::Any;
        if (r.roll != RecordRoll::Hit && r.roll != RecordRoll::Wound && r.roll != RecordRoll::Save) {
            fail(at, "D-149: \"any\" re-rolls any of a hit, wound or save roll's dice");
        }
    } else if (dice == "one") {
        r.dice = RecordDice::One;
    } else {
        fail(at, "D-149: dice are \"ones\", \"any\" or \"one\", not '" + dice + "'");
    }
    r.attacks = roll_attacks(b, r.roll, at);
    return r;
}

RecordSetRoll set_block(const Json& b, const std::string& at) {
    only_keys(b, {"roll", "set", "attacks"}, at);
    RecordSetRoll r;
    if (!b.contains("roll")) fail(at, "D-148: missing 'roll'");
    r.roll = record_roll(b.at("roll"), at);
    if (!separate_dice(r.roll)) fail(at, "D-149 (own decision): a die of a hit, wound, save or advance roll is set");
    r.value = integer(b.at("set"), "set", at);
    if (r.value < 1 || r.value > 6) fail(at, "D-149 (own decision): a die is set to 1-6 (01.05.08)");
    r.attacks = roll_attacks(b, r.roll, at);
    return r;
}

bool is_roll_rule(const RecordBlock& b) {
    return std::holds_alternative<RecordReroll>(b) || std::holds_alternative<RecordSetRoll>(b);
}

// A value's name: the model's characteristics, an attack's, a roll's. W, A and the other rolls wait (D-148).
struct ValueName {
    ModifiedValue value;
    std::optional<WeaponKind> skill;
};
ValueName value_name(const std::string& n, const std::string& where) {
    static const std::array<std::pair<std::string_view, ModifiedValue>, 15> kNames{{
        {"M", ModifiedValue::Move},
        {"T", ModifiedValue::Toughness},
        {"Sv", ModifiedValue::Save},
        {"InSv", ModifiedValue::InvulnSave},
        {"Ld", ModifiedValue::Leadership},
        {"OC", ModifiedValue::ObjectiveControl},
        {"BS", ModifiedValue::Skill},
        {"WS", ModifiedValue::Skill},
        {"S", ModifiedValue::Strength},
        {"AP", ModifiedValue::ArmourPenetration},
        {"D", ModifiedValue::Damage},
        {"hit", ModifiedValue::HitRoll},
        {"wound", ModifiedValue::WoundRoll},
        {"W", ModifiedValue::Wounds},
        {"A", ModifiedValue::Attacks},
    }};
    for (const auto& [k, v] : kNames) {
        if (k != n) continue;
        if (v == ModifiedValue::Wounds) {
            fail(where, "D-148 (own decision): modifying W (the wounds a model starts with) waits for a rule that needs "
                        "it");
        }
        if (v == ModifiedValue::Attacks) fail(where, "D-148 (own decision): modifying A waits for M148 (Chance for Glory)");
        ValueName out{v, std::nullopt};
        if (n == "BS") out.skill = WeaponKind::Ranged;
        if (n == "WS") out.skill = WeaponKind::Melee;
        return out;
    }
    fail(where, "D-148: '" + n + "' is not a value a record modifies yet (M T Sv InSv Ld OC BS WS S AP D hit wound)");
}

bool is_model_characteristic(ModifiedValue v) {
    return v == ModifiedValue::Move || v == ModifiedValue::Toughness || v == ModifiedValue::Save ||
           v == ModifiedValue::InvulnSave || v == ModifiedValue::Leadership || v == ModifiedValue::ObjectiveControl;
}

// The attack filter's type and the value's own (BS: ranged, WS: melee) must agree.
void check_skill_type(const std::optional<WeaponKind>& skill, RecordAttackFilter& attacks, const std::string& where) {
    if (!skill) return;
    if (attacks.type && *attacks.type != *skill) fail(where, "D-148: BS is ranged attacks', WS melee attacks'");
    attacks.type = skill;
}

RecordModify modify_block(const Json& j, const std::string& where) {
    only_keys(j, {"value", "rule", "set", "add", "subtract", "multiply", "divide", "improve", "worsen", "bound",
                  "not_cumulative", "attacks"},
              where);
    RecordModify m;
    const std::string name = text(j, "value", where);
    if (j.contains("rule")) {
        m.value = ModifiedValue::AuraRange;  // another rule's value: its aura's range (Synaptic Linchpin)
        m.rule = text(j, "rule", where);
        if (name != "range_in") fail(where, "D-148: a rule's value a record modifies is its aura's \"range_in\"");
    } else {
        const ValueName v = value_name(name, where);
        m.value = v.value;
        m.skill = v.skill;
    }
    int ops = 0;
    for (const std::string_view op : {"set", "add", "subtract", "multiply", "divide", "improve", "worsen"}) {
        if (!j.contains(op)) continue;
        ++ops;
        const int n = integer(j.at(op), op, where);
        const ModifierSource none{};
        if (op == "improve") {
            m.modifier = improve(m.value, n, none);
        } else if (op == "worsen") {
            m.modifier = worsen(m.value, n, none);
        } else {
            m.modifier.op = op == "set"        ? ModifierOp::Set
                            : op == "add"      ? ModifierOp::Add
                            : op == "subtract" ? ModifierOp::Subtract
                            : op == "multiply" ? ModifierOp::Multiply
                                               : ModifierOp::Divide;
            m.modifier.amount = DiceExpr::fixed(n);
        }
        if ((op == "improve" || op == "worsen" || op == "add" || op == "subtract") && n < 1) {
            fail(where, "D-148: an amount to " + std::string(op) + " is at least 1");
        }
    }
    if (ops != 1) fail(where, "D-148: a modify has exactly one of set, add, subtract, multiply, divide, improve, worsen");
    if (j.contains("bound")) {
        // D-148 (own decision): a random characteristic's modifiers have no bound of their own (apply_dice_modifiers;
        // 02.02.01's limit of 1 applies), so a bound on D waits for a rule that needs it.
        if (m.value == ModifiedValue::Damage) {
            fail(where, "D-148 (own decision): a bound on D waits for a rule that needs it");
        }
        m.modifier.bound = integer(j.at("bound"), "bound", where);
    }
    if (j.contains("not_cumulative")) {
        const int g = integer(j.at("not_cumulative"), "not_cumulative", where);
        if (g < 1 || g > 255) fail(where, "D-148: a not_cumulative group is 1-255");
        m.modifier.not_cumulative = static_cast<std::uint8_t>(g);
    }
    if (j.contains("attacks")) {
        if (is_model_characteristic(m.value) || m.value == ModifiedValue::AuraRange) {
            fail(where, "D-148: a model's characteristic or a rule's value has no \"attacks\"");
        }
        m.attacks = attack_filter(j.at("attacks"), where + " attacks");
    }
    check_skill_type(m.skill, m.attacks, where);
    return m;
}

// The weapon abilities a record grants in M146: those read through the weapon abilities query or kept for the attack
// (D-148, own decision); the others ([RAPID FIRE], [BLAST], ... read from the profile when the dice are gathered) wait.
bool grantable(const WeaponAbility& a) {
    return std::holds_alternative<ability::Assault>(a) || std::holds_alternative<ability::Heavy>(a) ||
           std::holds_alternative<ability::Lance>(a) || std::holds_alternative<ability::IgnoresCover>(a) ||
           std::holds_alternative<ability::Psychic>(a) ||
           std::holds_alternative<ability::LethalHits>(a) || std::holds_alternative<ability::SustainedHits>(a) ||
           std::holds_alternative<ability::DevastatingWounds>(a) || std::holds_alternative<ability::TwinLinked>(a);
}

RecordGrant grant_block(const Json& j, const std::string& where) {
    only_keys(j, {"weapon_ability", "weapons", "core_ability", "keyword"}, where);
    RecordGrant g;
    const int kinds = static_cast<int>(j.contains("weapon_ability")) + static_cast<int>(j.contains("core_ability")) +
                      static_cast<int>(j.contains("keyword"));
    if (kinds != 1) fail(where, "D-148: a grant has exactly one of weapon_ability, core_ability, keyword");
    if (j.contains("weapon_ability")) {
        const std::string name = text(j, "weapon_ability", where);
        WeaponAbility a = parse_weapon_ability(name);
        if (std::holds_alternative<ability::Unknown>(a)) fail(where, "D-148: '" + name + "' is not a weapon ability (24)");
        if (!grantable(a)) fail(where, "D-148 (own decision): granting [" + name + "] waits for a rule that needs it");
        g.weapon_ability = std::move(a);
        if (j.contains("weapons")) {
            only_keys(j.at("weapons"), {"type"}, where + " weapons");
            g.weapons = weapon_kind(j.at("weapons").at("type"), where);
        }
    } else if (j.contains("weapons")) {
        fail(where, "D-148: \"weapons\" goes with a weapon_ability");
    }
    if (j.contains("core_ability")) {
        AbilityText a = make_ability_text(text(j, "core_ability", where), "");
        const bool ok = a.ability && (std::holds_alternative<unit_ability::FeelNoPain>(*a.ability) ||
                                      std::holds_alternative<unit_ability::Stealth>(*a.ability));
        if (!ok) fail(where, "D-148 (own decision): granting '" + a.name + "' waits (Feel No Pain X+ and Stealth only)");
        g.core_ability = std::move(a);
    }
    if (j.contains("keyword")) g.keyword = text(j, "keyword", where);
    return g;
}

RecordBlock do_block(const Json& j, const std::string& where) {
    if (!j.is_object() || j.size() != 1) fail(where, "D-148: each \"do\" entry is an object with one block");
    const std::string kind = j.begin().key();
    const Json& b = j.at(kind);
    const std::string at = where + " " + kind;
    if (kind == "modify") return modify_block(b, at);
    if (kind == "grant") return grant_block(b, at);
    if (kind == "critical") {
        only_keys(b, {"roll", "on", "attacks"}, at);
        RecordCritical c;
        const std::string roll = text(b, "roll", at);
        if (roll != "hit" && roll != "wound") fail(at, "D-148: a critical roll is \"hit\" or \"wound\"");
        c.wound = roll == "wound";
        if (!b.contains("on")) fail(at, "D-148: missing 'on'");
        c.on = integer(b.at("on"), "on", at);
        if (c.on < 2 || c.on > 6) fail(at, "D-148: a critical threshold is 2-6");
        if (b.contains("attacks")) c.attacks = attack_filter(b.at("attacks"), at + " attacks");
        if (c.attacks.against) fail(at, "D-148 (own decision): a critical threshold is the attacker's");
        return c;
    }
    if (kind == "cover") {
        only_keys(b, {}, at);
        return RecordCover{};
    }
    if (kind == "ignore_modifiers") {
        only_keys(b, {"values", "attacks"}, at);
        RecordIgnoreModifiers ig;
        if (!b.contains("values") || !b.at("values").is_array() || b.at("values").empty()) {
            fail(at, "D-148: \"values\" must be a non-empty list");
        }
        for (const Json& v : b.at("values")) {
            if (!v.is_string()) fail(at, "D-148: a value is a name");
            const ValueName n = value_name(v.get<std::string>(), at);
            if (n.skill) {
                if (ig.skill && *ig.skill != *n.skill) fail(at, "D-148: BS and WS are listed apart");
                ig.skill = n.skill;
            }
            ig.values.push_back(n.value);
        }
        if (b.contains("attacks")) ig.attacks = attack_filter(b.at("attacks"), at + " attacks");
        check_skill_type(ig.skill, ig.attacks, at);
        return ig;
    }
    if (kind == "reroll") return reroll_block(b, at);  // M147 (D-149)
    if (kind == "roll_change") {
        if (b.is_object() && b.contains("set")) return set_block(b, at);  // M147 (D-149): 01.05.08
        only_keys(b, {"roll", "dice"}, at);
        if (text(b, "roll", at) != "battle_shock" || text(b, "dice", at) != "3D6") {
            fail(at, "D-148: the roll change read is {\"roll\": \"battle_shock\", \"dice\": \"3D6\"} (01.07)");
        }
        return RecordRollChange{3};
    }
    const std::string m = later(kind);
    fail(where, "D-148: '" + kind + "' " +
                    (m.empty() ? std::string("is not a block (D-147 section 2)") : "is not read yet: " + m + " adds it"));
}

RecordAura aura_of(const Json& j, const RuleRecord& r, const std::string& where) {
    only_keys(j, {"from", "range", "units"}, where);
    RecordAura a;
    if (j.contains("from")) a.from = unit_filter(j.at("from"), where + " from");
    if (!j.contains("range")) fail(where, "D-148: an aura has a range");
    const Json& range = j.at("range");
    if (range.is_string()) {
        a.range_value = range.get<std::string>();
        const std::optional<int> v = r.value(a.range_value);
        if (!v) fail(where, "D-148: the range '" + a.range_value + "' is not one of the record's values");
        a.range_in = *v;
    } else {
        a.range_in = integer(range, "range", where);
    }
    if (a.range_in < 1) fail(where, "D-148: an aura's range is at least 1\"");
    if (!j.contains("units")) fail(where, "D-148: an aura names the units it affects (22.01)");
    a.units = unit_filter(j.at("units"), where + " units");
    return a;
}

RecordEffect effect_of(const Json& j, const RuleRecord& r, const std::string& where) {
    only_keys(j, {"when", "who", "do", "decision", "limit"}, where);
    RecordEffect e;
    if (j.contains("when")) {
        const Json& w = j.at("when");
        if (!w.is_object() || w.size() != 1) fail(where, "D-148: \"when\" is one condition");
        if (w.contains("aura")) {
            e.when = RecordWhen::Aura;
            e.aura = aura_of(w.at("aura"), r, where + " aura");
        } else if (w.contains("while")) {
            if (w.at("while") != Json{{"led", true}}) {
                fail(where, "D-148: the condition read is {\"led\": true} (19.04); the others: M148 adds them");
            }
            e.when = RecordWhen::Led;
        } else {
            only_keys(w, {"aura", "while"}, where + " when");
        }
    }
    if (j.contains("who")) {
        if (e.when == RecordWhen::Aura) fail(where, "D-148: an aura's \"units\" are its who (22.01)");
        const std::string who = text(j, "who", where);
        if (who == "unit") {
            e.who = RecordWho::Unit;
        } else if (who == "this_model" || who == "bearer") {
            e.who = RecordWho::Models;
        } else if (who == "leaders") {
            e.who = RecordWho::Leaders;
        } else {
            fail(where, "D-148: who is \"unit\", \"this_model\", \"bearer\" or \"leaders\"; the others: M148 adds them");
        }
    }
    if (!j.contains("do") || !j.at("do").is_array() || j.at("do").empty()) fail(where, "D-148: \"do\" is a non-empty list");
    for (const Json& b : j.at("do")) e.blocks.push_back(do_block(b, where));
    // M147 (D-149): the roller's decision and a once-per limit, on re-rolls and roll changes only (M148: the others).
    const bool rolls_only = std::all_of(e.blocks.begin(), e.blocks.end(), is_roll_rule);
    const bool any_roll_rule = std::any_of(e.blocks.begin(), e.blocks.end(), is_roll_rule);
    for (const std::string_view key : {"decision", "limit"}) {
        if (j.contains(key) && !rolls_only) {
            fail(where, "D-148: '" + std::string(key) + "' is not read yet: " + later(key) +
                            " adds it (D-147 section 2); M147 reads it on re-rolls and roll changes only (D-149)");
        }
    }
    if (any_roll_rule && !rolls_only) {
        fail(where, "D-149 (own decision): an effect's re-rolls and roll changes are an effect of their own");
    }
    if (j.contains("decision")) {
        if (j.at("decision") != "optional") fail(where, "D-149: \"decision\" is \"optional\" (absent: mandatory)");
        e.optional = true;
    }
    if (j.contains("limit")) {
        const Json& l = j.at("limit");
        const std::optional<RuleLimit> limit = l.is_string() ? rule_limit_from_string(l.get<std::string>()) : std::nullopt;
        if (!limit) {
            fail(where, "D-149: a limit is \"once_per_phase\", \"once_per_turn\", \"once_per_battle_round\" or "
                        "\"once_per_battle\", not " + l.dump());
        }
        e.limit = *limit;
        if (!e.optional) fail(where, "D-149 (own decision): a once-per limit is on an optional use (\"decision\")");
        if (e.when == RecordWhen::Aura) fail(where, "D-149 (own decision): an aura's once-per limit waits for M148");
    }
    if (any_roll_rule && e.when == RecordWhen::Aura && e.aura.units.friendly != std::optional<bool>(true)) {
        fail(where, "D-149 (own decision): an aura re-rolls or changes friendly units' rolls (the roller's rule)");
    }
    std::vector<RecordRoll> rerolled;
    for (const RecordBlock& b : e.blocks) {
        if (const auto* x = std::get_if<RecordReroll>(&b)) {
            if (x->dice != RecordDice::Ones && !e.optional) {
                fail(where, "D-149: re-rolling \"any\" or \"one\" of a roll is the roller's decision "
                            "(\"decision\": \"optional\")");
            }
            if (std::find(rerolled.begin(), rerolled.end(), x->roll) != rerolled.end()) {
                fail(where, "D-149 (own decision): an effect re-rolls each roll once (one block per roll)");
            }
            rerolled.push_back(x->roll);
        }
        if (std::holds_alternative<RecordSetRoll>(b) && !e.optional) {
            fail(where, "D-149: setting a die is the roller's decision (\"decision\": \"optional\")");
        }
    }
    // The combinations M146 applies (D-148, own decisions).
    for (const RecordBlock& b : e.blocks) {
        if (const auto* g = std::get_if<RecordGrant>(&b)) {
            if ((g->core_ability || !g->keyword.empty()) && e.when == RecordWhen::Aura) {
                fail(where, "D-148 (own decision): a core ability or keyword is granted to the rule's own unit, not by "
                            "an aura (written into the models, 19.04)");
            }
            if (g->core_ability && e.when == RecordWhen::Led && e.who != RecordWho::Leaders) {
                fail(where, "D-148 (own decision): a core ability granted while led goes to the \"leaders\"");
            }
            if (!g->keyword.empty() && (e.who != RecordWho::Models || e.when != RecordWhen::Always)) {
                fail(where, "D-148 (own decision): a keyword is granted to the rule's own models (\"bearer\"), always");
            }
        }
        if (const auto* m = std::get_if<RecordModify>(&b)) {
            if (m->value == ModifiedValue::AuraRange && (e.who != RecordWho::Models || e.when != RecordWhen::Always)) {
                fail(where, "D-148 (own decision): another rule's aura range is modified from the rule's own models");
            }
            if (m->attacks.against && (e.who != RecordWho::Unit && e.when != RecordWhen::Aura)) {
                fail(where, "D-148 (own decision): attacks against a unit are modified for the whole unit");
            }
        }
    }
    return e;
}

}  // namespace

std::string_view to_string(RuleKind k) { return kKinds[static_cast<std::size_t>(k)]; }

std::string_view to_string(RecordRoll r) {
    for (const auto& [k, n] : kRolls) {
        if (k == r) return n;
    }
    return "?";
}

std::optional<RuleKind> rule_kind_from_string(std::string_view s) {
    for (std::size_t i = 0; i < kKinds.size(); ++i) {
        if (kKinds[i] == s) return static_cast<RuleKind>(i);
    }
    return std::nullopt;
}

std::optional<int> RuleRecord::value(std::string_view name) const {
    for (const auto& [k, v] : values) {
        if (k == name) return v;
    }
    return std::nullopt;
}

RuleRecord parse_rule_record(const Json& j, const std::string& where) {
    only_keys(j, {"kind", "source", "army_faction", "values", "effects"}, where);
    if (!j.contains("kind") || j.at("kind") != "vibehammer-army-rule") {
        fail(where, "D-147: a record's kind is \"vibehammer-army-rule\"");
    }
    RuleRecord r;
    r.json = j;
    if (!j.contains("source")) fail(where, "D-147: a record has a source");
    const Json& s = j.at("source");
    const std::string sw = where + " source";
    const std::string kind = text(s, "kind", sw);
    const std::optional<RuleKind> k = rule_kind_from_string(kind);
    if (!k || *k == RuleKind::CoreAbility) fail(sw, "D-147: '" + kind + "' is not a record's source kind");
    r.key.kind = *k;
    switch (*k) {
        case RuleKind::ArmyRule:
            only_keys(s, {"kind", "name", "hash"}, sw);
            r.key.name = text(s, "name", sw);
            break;
        case RuleKind::DatasheetAbility:
            only_keys(s, {"kind", "datasheet", "name", "hash"}, sw);
            r.key.id = text(s, "datasheet", sw);
            r.key.name = text(s, "name", sw);
            break;
        case RuleKind::WargearAbility:
            only_keys(s, {"kind", "datasheet", "entry", "name", "hash"}, sw);
            r.key.id = text(s, "datasheet", sw);
            r.key.name = text(s, "name", sw);
            if (s.contains("entry")) r.key.entry = text(s, "entry", sw);
            break;
        case RuleKind::DetachmentRule:
        case RuleKind::Enhancement:
            only_keys(s, {"kind", "id", "hash"}, sw);
            r.key.id = text(s, "id", sw);
            break;
        case RuleKind::Stratagem:
            fail(sw, "D-148: a stratagem's record waits for M149");
        case RuleKind::CoreAbility:
            break;
    }
    r.hash = text(s, "hash", sw);
    if (r.hash.size() != 24 || r.hash.rfind("fnv1a64:", 0) != 0 ||
        !std::all_of(r.hash.begin() + 8, r.hash.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); })) {
        fail(sw, "D-147: a hash is \"fnv1a64:\" and 16 lower-case hex digits, not '" + r.hash + "'");
    }
    if (j.contains("army_faction")) r.army_faction = text(j, "army_faction", where);
    if (j.contains("values")) {
        const Json& v = j.at("values");
        if (!v.is_object() || v.empty()) fail(where, "D-148: \"values\" is a non-empty object of numbers");
        for (auto it = v.begin(); it != v.end(); ++it) r.values.emplace_back(it.key(), integer(it.value(), it.key(), where));
    }
    if (!j.contains("effects") || !j.at("effects").is_array() || j.at("effects").empty()) {
        fail(where, "D-148: \"effects\" is a non-empty list");
    }
    for (std::size_t i = 0; i < j.at("effects").size(); ++i) {
        r.effects.push_back(effect_of(j.at("effects")[i], r, where + " effect " + std::to_string(i + 1)));
    }
    return r;
}

bool record_is_for(const RuleRecord& record, const RuleKey& key) {
    if (record.key.kind != key.kind) return false;
    switch (key.kind) {
        case RuleKind::ArmyRule: return record.key.name == key.name;
        case RuleKind::DatasheetAbility: return record.key.id == key.id && record.key.name == key.name;
        case RuleKind::WargearAbility:
            return record.key.id == key.id && record.key.name == key.name && record.key.entry == key.entry;
        case RuleKind::DetachmentRule:
        case RuleKind::Enhancement:
        case RuleKind::Stratagem: return record.key.id == key.id;
        case RuleKind::CoreAbility: return false;
    }
    return false;
}

void to_json(Json& j, const RuleRecord& v) { j = v.json; }

void from_json(const Json& j, RuleRecord& v) { v = parse_rule_record(j, "army rules record"); }

}  // namespace wh40k::core

#include "core/state/record_index.hpp"

#include <algorithm>

#include "core/state/army_rules.hpp"

namespace wh40k::core {

namespace {

bool changes_a_range(const RecordEffect& e) {
    // An aura's change is for the units in it, not the bearer's (D-174).
    return e.when != RecordWhen::Aura && std::any_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
               const auto* mod = std::get_if<RecordModify>(&b);
               return mod != nullptr && mod->value == ModifiedValue::AuraRange;
           });
}

}  // namespace

RecordIndex build_record_index(const ArmyRulesState& rules) {
    RecordIndex out;
    out.built = true;
    const auto count = static_cast<std::uint32_t>(rules.records.size());
    out.kinds.resize(count);
    out.attached.resize(2 * static_cast<std::size_t>(count));
    std::vector<bool> changes(count, false);
    std::vector<bool> always(count, false);
    const BlockKinds always_kind = block_kinds<RecordAlwaysInAura>();
    for (std::uint32_t ri = 0; ri < count; ++ri) {
        const RuleRecord& r = rules.records[ri];
        out.doctrines = out.doctrines || r.doctrines;
        out.orders = out.orders || r.orders;
        for (const RecordEffect& e : r.effects) {
            BlockKinds k;
            for (const RecordBlock& b : e.blocks) k.set(b.index());
            out.kinds[ri].push_back(k);
            changes[ri] = changes[ri] || changes_a_range(e);
            always[ri] = always[ri] || (k & always_kind).any();
        }
    }
    for (std::uint32_t ai = 0; ai < rules.attachments.size(); ++ai) {
        const RecordAttachment& a = rules.attachments[ai];
        if (a.record >= count) continue;
        out.attached[2 * static_cast<std::size_t>(a.record) + (a.side == Side::A ? 0 : 1)].push_back(ai);
        if (changes[a.record]) out.range_changers.push_back(ai);
        if (always[a.record]) out.always_in_aura.push_back(ai);
    }
    for (std::uint32_t ri = 0; ri < count; ++ri) {
        const RuleRecord& r = rules.records[ri];
        if (r.stratagem) continue;
        for (const Side side : {Side::A, Side::B}) {
            if (out.attached_to(ri, side).empty()) continue;
            for (std::uint32_t ei = 0; ei < r.effects.size(); ++ei) {
                if (r.effects[ei].trigger) continue;
                out.passive.push_back(PassiveEffect{ri, ei, side, out.kinds[ri][ei]});
                out.passive_kinds |= out.kinds[ri][ei];
            }
        }
    }
    return out;
}

}  // namespace wh40k::core

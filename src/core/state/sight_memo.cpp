#include "core/state/sight_memo.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

#include "core/geometry/visibility.hpp"

namespace wh40k::core {

namespace {

// The words of keys kept before the memo starts afresh (32 MB).
constexpr std::size_t kMaxWords = std::size_t{8} << 20;
// Added to the reach of the bases that can stand in the way, so that no rounding leaves one out that has_line_of_sight
// would read (a base kept too many only makes two questions differ that have the same answer).
constexpr double kSlackMm = 0.1;

// The kinds of question, the first word of each key.
constexpr std::uint32_t kSightQuestion = 1;
constexpr std::uint32_t kCoverQuestion = 2;
constexpr std::uint32_t kDenseQuestion = 3;
constexpr std::uint32_t kSightPastModels = 4;  // past the models only, whatever terrain there is
constexpr std::uint32_t kAnyOval = 8;          // added to either with an oval base somewhere (visibility_detail::any_oval)

double distance_to_segment(double px, double py, double ax, double ay, double bx, double by) {
    const double dx = bx - ax;
    const double dy = by - ay;
    const double len2 = dx * dx + dy * dy;
    double t = len2 > 0.0 ? ((px - ax) * dx + (py - ay) * dy) / len2 : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    return std::hypot(px - (ax + t * dx), py - (ay + t * dy));
}

std::uint64_t hash_of(std::span<const std::uint32_t> key) {
    std::uint64_t h = 0x9E3779B97F4A7C15ULL ^ key.size();
    for (const std::uint32_t w : key) {
        h = (h ^ w) * 0xFF51AFD7ED558CCDULL;
        h ^= h >> 32;
    }
    return h;
}

}  // namespace

SightMemo::SightMemo(std::vector<TerrainArea> terrain) : terrain_(std::move(terrain)), slots_(std::size_t{1} << 12) {}

// A base's words: its shape first, so that no two different lists of bases have the same words. A round base ignores its
// facing (D-074).
void SightMemo::add(const PosedModel& m) {
    const bool round = m.base.shape == BaseShape::Round;
    key_.push_back(round ? 0U : 1U);
    key_.push_back(std::bit_cast<std::uint32_t>(m.position.x));
    key_.push_back(std::bit_cast<std::uint32_t>(m.position.y));
    key_.push_back(std::bit_cast<std::uint32_t>(m.base.diameter_mm));
    if (round) return;
    key_.push_back(std::bit_cast<std::uint32_t>(m.base.length_mm));
    key_.push_back(std::bit_cast<std::uint32_t>(m.facing_deg));
}

std::size_t SightMemo::slot_of(std::uint64_t hash) const {
    const std::size_t last = slots_.size() - 1;
    std::size_t i = static_cast<std::size_t>(hash) & last;
    while (slots_[i].size != 0) {
        const Slot& s = slots_[i];
        if (s.hash == hash && s.size == key_.size() &&
            std::equal(key_.begin(), key_.end(), words_.begin() + static_cast<std::ptrdiff_t>(s.at))) {
            return i;
        }
        i = (i + 1) & last;
    }
    return i;
}

void SightMemo::grow() {
    if (words_.size() > kMaxWords) {
        words_.clear();
        count_ = 0;
        std::fill(slots_.begin(), slots_.end(), Slot{});
        return;
    }
    if (count_ * 2 < slots_.size()) return;
    std::vector<Slot> old(slots_.size() * 2);
    old.swap(slots_);
    const std::size_t last = slots_.size() - 1;
    for (const Slot& s : old) {
        if (s.size == 0) continue;
        std::size_t i = static_cast<std::size_t>(s.hash) & last;
        while (slots_[i].size != 0) i = (i + 1) & last;
        slots_[i] = s;
    }
}

template <typename Work>
bool SightMemo::remember(Work&& work) {
    const std::uint64_t hash = hash_of(key_);
    if (const Slot& s = slots_[slot_of(hash)]; s.size != 0) {
        ++hits_;
        return s.answer;
    }
    const bool answer = work();
    grow();
    const auto at = static_cast<std::uint32_t>(words_.size());
    slots_[slot_of(hash)] = Slot{hash, at, static_cast<std::uint32_t>(key_.size()), answer};
    words_.insert(words_.end(), key_.begin(), key_.end());
    ++count_;
    return answer;
}

bool SightMemo::line_of_sight(const PosedModel& observer, const PosedModel& observed, std::span<const PosedModel> blockers,
                              std::uint32_t mask, std::span<const TerrainShape* const> shapes) {
    // has_line_of_sight reads only the blockers near the line from centre to centre (D-017, D-074, D-088): the bounding
    // circles, each widened by half the line's width.
    const double ax = observer.position.x;
    const double ay = observer.position.y;
    const double bx = observed.position.x;
    const double by = observed.position.y;
    const double reach = static_cast<double>(std::max(circumscribed_radius(observer.base), circumscribed_radius(observed.base))) +
                         static_cast<double>(kLineOfSightWidthMm) + kSlackMm;
    near_.clear();
    const bool any_oval = visibility_detail::any_oval(observer, observed, blockers);
    for (const PosedModel& b : blockers) {
        const double x = b.position.x;
        const double y = b.position.y;
        const double near = reach + static_cast<double>(circumscribed_radius(b.base));
        // Outside the box of the line, grown: farther than `near` (the common case, without a square root).
        if (x < std::min(ax, bx) - near || x > std::max(ax, bx) + near || y < std::min(ay, by) - near ||
            y > std::max(ay, by) + near) {
            continue;
        }
        if (distance_to_segment(x, y, ax, ay, bx, by) <= near) near_.push_back(b);
    }
    if (near_.empty() && shapes.empty()) return true;  // nothing in the way
    key_.clear();
    key_.push_back((shapes.empty() ? kSightPastModels : kSightQuestion) + (any_oval ? kAnyOval : 0U));
    key_.push_back(shapes.empty() ? 0U : mask);
    add(observer);
    add(observed);
    for (const PosedModel& b : near_) add(b);
    return remember([&] {
        return visibility_detail::line_of_sight(observer, observed, std::span<const PosedModel>(near_), shapes, any_oval);
    });
}

bool SightMemo::fully_visible(const PosedModel& observer, const PosedModel& observed, Past past, std::uint32_t mask,
                              std::span<const TerrainShape* const> shapes) {
    if (shapes.empty()) return true;  // as fully_visible_past
    key_.clear();
    key_.push_back(past == Past::CoverBlockers ? kCoverQuestion : kDenseQuestion);
    key_.push_back(past == Past::CoverBlockers ? mask : 0U);
    add(observer);
    add(observed);
    return remember([&] { return fully_visible_past(observer, observed, shapes); });
}

}  // namespace wh40k::core

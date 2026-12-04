#pragma once

// M118 (D-120): a deployment map (data/deployments/): the Attacker's and Defender's battlefield edges and deployment
// zones, and the territory line (the layouts' dashed line), as in the mission pack's layouts
// (docs/gdmissions/layouts.md). A zone is a union of convex polygons (its parts) minus circles (its cut-outs). Held in
// GameState::deployment_map (JSON "deployment_map", omitted when absent). The queries that read it (zones,
// territories, No Man's Land, ...) are in core/state/battlefield_roles.hpp.

#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "core/geometry/primitives.hpp"
#include "core/geometry/region.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/state/battlefield.hpp"

namespace wh40k::core {

// A deployment zone of any shape (mm): the union of `parts` (convex counter-clockwise polygons with disjoint
// interiors) minus `cutouts` (circles).
struct ZoneShape {
    std::vector<TerrainShape> parts;
    std::vector<TerrainShape> cutouts;
    friend bool operator==(const ZoneShape&, const ZoneShape&) = default;
};

// The map's derived geometry (region.hpp): the two zones and the two territories (each the part of the battlefield on
// its zone's side of the territory line).
struct MapGeometry {
    RegionGeometry attacker_zone;
    RegionGeometry defender_zone;
    RegionGeometry attacker_territory;
    RegionGeometry defender_territory;
};

struct DeploymentMap {
    std::string name;  // "Search and Destroy"
    BattlefieldEdge attacker_edge = BattlefieldEdge::North;
    BattlefieldEdge defender_edge = BattlefieldEdge::South;
    ZoneShape attacker_zone;
    ZoneShape defender_zone;
    std::array<Position, 2> territory_line{};  // both ends on the battlefield's edges
    // Derived from the fields above by build_map_geometry (on load and when the state JSON is read): immutable and
    // shared by every copy of the state; operator== and the JSON read only the fields above.
    std::shared_ptr<const MapGeometry> geometry;

    friend bool operator==(const DeploymentMap& a, const DeploymentMap& b) {
        return a.name == b.name && a.attacker_edge == b.attacker_edge && a.defender_edge == b.defender_edge &&
               a.attacker_zone == b.attacker_zone && a.defender_zone == b.defender_zone &&
               a.territory_line == b.territory_line;
    }
};

// D-120: refuses (DataError, naming `where`) a map that breaks the format, then builds its geometry for `field`:
// - a name; the Attacker's and Defender's edges opposite each other;
// - each zone: 1 to 16 parts, each a convex counter-clockwise polygon of 3 to 16 vertices wholly on the battlefield
//   (EPS_MM), the parts' interiors disjoint; at most 4 cut-outs, each a circle with a diameter above 0; something left
//   after the cut-outs; the zone reaching its own battlefield edge;
// - the zones apart (no part of one overlapping a part of the other);
// - the territory line: two distinct points on the battlefield's edges, each zone wholly on its own side of it (on it
//   at most), the two zones on different sides.
void check_and_build_map(DeploymentMap& map, const Battlefield& field, std::string_view where);

// The geometry of a map already checked (copies of a state share it).
void build_map_geometry(DeploymentMap& map, const Battlefield& field);

[[nodiscard]] std::string_view battlefield_edge_name(BattlefieldEdge edge);  // "north", ...

}  // namespace wh40k::core

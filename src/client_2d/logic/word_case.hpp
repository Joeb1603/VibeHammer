#pragma once

// D-190 part 26: the data's capitals ("[SUSTAINED HITS 1]", "BLACK CRUSADE", "GREAT DEVOURER") as the mockups' tags and
// lines read them. Display only.

#include <string>
#include <string_view>

namespace wh40k::client {

// "[SUSTAINED HITS 1]" -> "Sustained Hits 1"; "ANTI-VEHICLE 4+" -> "Anti-Vehicle 4+"; "LET THE GALAXY BURN" -> "Let the
// Galaxy Burn". The brackets round the whole text go; a text with a lower-case letter keeps its letters.
[[nodiscard]] std::string title_words(std::string_view text);

}  // namespace wh40k::client

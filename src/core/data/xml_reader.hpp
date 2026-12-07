#pragma once

// M141 (D-143): a small XML reader for BattleScribe's roster files (.ros), so core needs no XML dependency. It reads
// elements, attributes, text, the five predefined entities and numeric character references, CDATA sections, comments,
// processing instructions (the XML declaration) and a DOCTYPE without an internal subset; namespaces are kept as part of
// the names. The result is BSData's JSON convention (the form of data/bsdata's catalogues): an element is an object of
// its attributes (strings) and children; a child element with no attributes and no text whose element children all have
// one name (or that has none) is a container, an array of them; a child with text only is a string; other text is
// "$text". Takes the text, touches no file. Throws DataError (with the line) on malformed XML.

#include <string_view>

#include <nlohmann/json.hpp>

namespace wh40k::core {

// {"<root element's name>": <its value>}. `where` names the input in errors.
[[nodiscard]] nlohmann::json xml_to_json(std::string_view text, std::string_view where = "xml");

}  // namespace wh40k::core

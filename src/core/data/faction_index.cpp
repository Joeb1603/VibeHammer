#include "core/data/faction_index.hpp"

#include "core/data/rule_records.hpp"

#include <algorithm>
#include <map>
#include <memory>

#include "core/data/datasheet.hpp"
#include "core/data/load_error.hpp"
#include "core/data/unit_files.hpp"

namespace wh40k::core {

namespace {

// "Imperium - Adeptus Astartes - Blood Angels" -> {"Imperium", "Adeptus Astartes", "Blood Angels"}.
std::vector<std::string> name_parts(const std::string& name) {
    std::vector<std::string> out;
    std::size_t at = 0;
    while (true) {
        const std::size_t next = name.find(" - ", at);
        out.push_back(name.substr(at, next == std::string::npos ? std::string::npos : next - at));
        if (next == std::string::npos) break;
        at = next + 3;
    }
    return out;
}

// The name family: every part but the last ("Imperium - Adeptus Astartes"); empty for a one- or two-part name's
// alliance alone, which is no family (D-142: Agents of the Imperium is not every Imperium catalogue's parent).
std::string family(const std::vector<std::string>& parts) {
    if (parts.size() < 3) return {};
    std::string out;
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) out += (i == 0 ? "" : " - ") + parts[i];
    return out;
}

std::size_t alliance_rank(std::string_view a) {
    for (std::size_t i = 0; i < std::size(kAlliances); ++i) {
        if (kAlliances[i] == a) return i;
    }
    return std::size(kAlliances);
}

std::string stem(const std::string& file) { return std::filesystem::path(file).stem().string(); }

}  // namespace

std::vector<FactionIndexEntry> faction_index(const std::filesystem::path& repo_root, const std::vector<Faction>& legacy) {
    struct Read {
        FactionIndexEntry entry;
        std::vector<std::string> parts;
        std::vector<std::string> imports;  // BSData file names of the catalogues whose root entries it imports
        std::string source;                // its own BSData file name
    };
    std::vector<Read> read;
    for (const std::string& file : catalogue_files(repo_root)) {
        const Catalogue c = parse_catalogue(read_json_file(repo_root / file), file);
        if (c.library) continue;
        Read r;
        r.entry.catalogue = file;
        r.entry.id = stem(file);
        for (const Faction& f : legacy) {
            // D-142: data/factions.json's id (older files, the settings). M143 (D-145): after a data swap its catalogue
            // is a frozen copy of this one at the old pin, and the id stays this catalogue's.
            if (unfrozen_path(f.catalogue) == file) r.entry.id = f.id;
        }
        r.entry.bsdata_name = c.name;
        r.entry.bsdata_id = c.id;
        r.parts = name_parts(c.name);
        r.entry.name = r.parts.back();
        r.entry.alliance = alliance_rank(r.parts.front()) < std::size(kAlliances) ? r.parts.front() : "Xenos";
        r.entry.datasheets = static_cast<int>(
            std::count_if(c.datasheets.begin(), c.datasheets.end(), [](const CatalogueDatasheet& d) { return d.path.has_value(); }));
        r.entry.detachments = static_cast<int>(c.detachments.size());
        for (const CatalogueLink& l : c.links) {
            if (l.import_root_entries) r.imports.push_back(l.file);
        }
        r.source = c.source.catalogue;
        read.push_back(std::move(r));
    }
    // D-142: a chapter is a catalogue that imports the root entries of a faction catalogue of its own name family
    // ("Imperium - Adeptus Astartes - Blood Angels" imports "Imperium - Adeptus Astartes - Space Marines").
    for (Read& r : read) {
        const std::string own = family(r.parts);
        if (own.empty()) continue;
        for (const Read& p : read) {
            if (&p == &r || family(p.parts) != own) continue;
            if (std::find(r.imports.begin(), r.imports.end(), p.source) != r.imports.end()) r.entry.parent = p.entry.id;
        }
    }
    // A parent's chapters are not parents themselves (one level).
    for (Read& r : read) {
        if (!r.entry.parent) continue;
        const auto p = std::find_if(read.begin(), read.end(), [&](const Read& x) { return x.entry.id == *r.entry.parent; });
        if (p != read.end() && p->entry.parent) r.entry.parent.reset();
    }
    std::vector<FactionIndexEntry> top;
    std::map<std::string, std::vector<FactionIndexEntry>> chapters;
    for (const Read& r : read) {
        if (r.entry.parent) {
            chapters[*r.entry.parent].push_back(r.entry);
        } else {
            top.push_back(r.entry);
        }
    }
    const auto by_name = [](const FactionIndexEntry& a, const FactionIndexEntry& b) {
        const std::size_t ra = alliance_rank(a.alliance);
        const std::size_t rb = alliance_rank(b.alliance);
        if (ra != rb) return ra < rb;
        if (a.name != b.name) return a.name < b.name;
        return a.id < b.id;
    };
    std::sort(top.begin(), top.end(), by_name);
    std::vector<FactionIndexEntry> out;
    for (const FactionIndexEntry& e : top) {
        out.push_back(e);
        auto it = chapters.find(e.id);
        if (it == chapters.end()) continue;
        std::sort(it->second.begin(), it->second.end(), by_name);
        for (const FactionIndexEntry& c : it->second) out.push_back(c);
    }
    return out;
}

const FactionIndexEntry* find_index_entry(const std::vector<FactionIndexEntry>& index, std::string_view id) {
    const auto it = std::find_if(index.begin(), index.end(), [&](const FactionIndexEntry& e) { return e.id == id; });
    return it == index.end() ? nullptr : &*it;
}

const FactionIndexEntry* find_index_entry_by_bsdata_id(const std::vector<FactionIndexEntry>& index,
                                                       std::string_view bsdata_id) {
    const auto it = std::find_if(index.begin(), index.end(),
                                 [&](const FactionIndexEntry& e) { return !e.bsdata_id.empty() && e.bsdata_id == bsdata_id; });
    return it == index.end() ? nullptr : &*it;
}

Faction catalogue_faction(const std::filesystem::path& repo_root, const FactionIndexEntry& entry) {
    return catalogue_faction(repo_root, entry, shared_rule_records(repo_root));  // M146 (D-148)
}

Faction catalogue_faction(const std::filesystem::path& repo_root, const FactionIndexEntry& entry,
                          std::shared_ptr<const RuleRecords> records) {
    Faction f;
    f.id = entry.id;
    f.name = entry.name;
    f.catalogue = entry.catalogue;
    auto c = std::make_shared<const Catalogue>(load_catalogue(repo_root, entry.catalogue));
    if (c->library) throw DataError("D-142: '" + entry.catalogue + "' is a library, not a faction");
    for (const CatalogueDatasheet& d : c->datasheets) {
        if (d.path && std::find(f.unit_files.begin(), f.unit_files.end(), *d.path) == f.unit_files.end()) {
            f.unit_files.push_back(*d.path);
        }
    }
    const std::vector<std::string>& keywords = army_faction_keywords(*c);
    f.faction_keyword = keywords.empty() ? entry.name : keywords.front();
    f.loaded.data = std::move(c);
    f.loaded.records = std::move(records);
    return f;
}

std::vector<Faction> catalogue_factions(const std::filesystem::path& repo_root,
                                        const std::vector<FactionIndexEntry>& entries) {
    std::vector<Faction> out;
    if (entries.empty()) return out;
    const std::shared_ptr<const RuleRecords> records = shared_rule_records(repo_root);
    out.reserve(entries.size());
    for (const FactionIndexEntry& e : entries) out.push_back(catalogue_faction(repo_root, e, records));
    return out;
}

}  // namespace wh40k::core

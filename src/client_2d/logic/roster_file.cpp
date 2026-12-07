#include "roster_file.hpp"

#include <fstream>
#include <sstream>

#include "core/data/load_error.hpp"

namespace wh40k::client {

namespace fs = std::filesystem;

namespace {

std::string lower_extension(const fs::path& file) {
    std::string ext = file.extension().string();
    for (char& c : ext) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return ext;
}

}  // namespace

std::string read_file_bytes(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw core::DataError("cannot open " + file.generic_string());
    std::ostringstream s;
    s << in.rdbuf();
    if (in.bad()) throw core::DataError("cannot read " + file.generic_string());
    return s.str();
}

bool is_roster_export(const fs::path& file) {
    const std::string ext = lower_extension(file);
    if (ext == ".ros" || ext == ".rosz") return true;
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    std::string head(4096, '\0');
    in.read(head.data(), static_cast<std::streamsize>(head.size()));
    head.resize(static_cast<std::size_t>(in.gcount()));
    std::size_t at = head.rfind("\xEF\xBB\xBF", 0) == 0 ? 3 : 0;
    while (at < head.size() && (head[at] == ' ' || head[at] == '\t' || head[at] == '\n' || head[at] == '\r')) ++at;
    if (head.rfind("PK", 0) == 0) return true;
    if (at < head.size() && head[at] == '<') return true;
    return at < head.size() && head[at] == '{' && head.find("\"roster\"") != std::string::npos &&
           head.find("vibehammer-army") == std::string::npos;
}

core::RosterExport read_roster_export(const fs::path& file) {
    return core::parse_roster_export(read_file_bytes(file), file.filename().string());
}

const core::FactionIndexEntry& export_faction_entry(const core::RosterExport& e,
                                                    const std::vector<core::FactionIndexEntry>& index) {
    const core::RosterForce& f = e.forces.front();
    const core::FactionIndexEntry* entry = core::find_index_entry_by_bsdata_id(index, f.catalogue_id);
    if (entry == nullptr) {
        throw core::DataError("D-143: the roster's force is of catalogue '" + f.catalogue_name + "' (" + f.catalogue_id +
                              "), which data/catalogues has no faction of");
    }
    return *entry;
}

core::RosterImport import_roster_file(const fs::path& file, const fs::path& data_root, std::vector<core::Faction>& factions,
                                      const core::DatasheetResolver& resolve) {
    const core::RosterExport e = read_roster_export(file);
    const std::vector<core::FactionIndexEntry> index = core::faction_index(data_root, factions);
    const core::FactionIndexEntry& entry = export_faction_entry(e, index);
    const core::Faction* faction = core::find_faction(factions, entry.id);
    if (faction == nullptr) {
        factions.push_back(core::catalogue_faction(data_root, entry));
        faction = &factions.back();
    }
    return core::import_roster(e, *faction, resolve);
}

std::vector<std::string> unmatched_lines(const core::RosterImport& r) {
    std::vector<std::string> out;
    for (const core::RosterUnmatched& u : r.unmatched) {
        out.push_back(u.entry + (u.entry_id.empty() ? std::string() : " (" + u.entry_id + ")") + ": " + u.reason);
    }
    return out;
}

}  // namespace wh40k::client

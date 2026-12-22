#include "core/data/text_file.hpp"

#include <fstream>
#include <ios>
#include <string>
#include <system_error>

#include "core/data/load_error.hpp"

namespace wh40k::core {

void write_text_file(const std::filesystem::path& path, std::string_view text) {
    std::filesystem::path tmp = path;
    tmp += ".tmp";
    std::error_code ec;
    bool written = false;
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) throw DataError("cannot write '" + path.string() + "'");
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.close();  // flushes: a full disk shows only here
        written = !out.fail();
    }
    if (!written) {
        std::filesystem::remove(tmp, ec);
        throw DataError("cannot write '" + path.string() + "' (is the disk full?)");
    }
    std::filesystem::rename(tmp, path, ec);  // replaces the old file in one step
    if (ec) {
        const std::string why = ec.message();
        std::filesystem::remove(tmp, ec);
        throw DataError("cannot write '" + path.string() + "': " + why);
    }
}

}  // namespace wh40k::core

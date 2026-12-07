#pragma once

// M141 (D-143): reading a zip archive (a BattleScribe .rosz is a zip holding one .ros) without a dependency: an RFC 1951
// inflater (stored, fixed and dynamic Huffman blocks) and the zip container (APPNOTE: the end of central directory
// record, the central directory, each entry's local header; stored and deflated entries, each checked against its
// CRC-32). Not read: Zip64, encryption, multi-disk archives and other compression methods (a DataError says which).
// Takes bytes, touches no file.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace wh40k::core {

// RFC 1951: the raw DEFLATE stream `data` inflated. Throws DataError on a malformed stream, or when the output would
// pass `max_out` bytes.
[[nodiscard]] std::string inflate_raw(std::string_view data, std::size_t max_out = 256u << 20);

// The CRC-32 of `data` (ISO 3309, as zip and gzip use it).
[[nodiscard]] std::uint32_t crc32(std::string_view data) noexcept;

struct ZipEntry {
    std::string name;  // the path as stored ('/' separated)
    std::string data;  // uncompressed
};

// The archive's files (directories left out), in central directory order. Throws DataError (naming `where`) for an
// archive it can't read.
[[nodiscard]] std::vector<ZipEntry> read_zip(std::string_view bytes, std::string_view where = "zip");

}  // namespace wh40k::core

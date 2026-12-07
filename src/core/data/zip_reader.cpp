#include "core/data/zip_reader.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#include "core/data/load_error.hpp"

namespace wh40k::core {

namespace {

// ---- RFC 1951 (after zlib's puff.c, the reference decoder) ----

constexpr int kMaxBits = 15;       // the longest Huffman code
constexpr int kMaxLitLen = 286;    // literal/length codes
constexpr int kMaxDist = 30;       // distance codes
constexpr int kFixedLitLen = 288;  // the fixed table's literal/length codes

// A canonical Huffman code: how many codes of each length, and the symbols in code order.
struct Huffman {
    std::array<std::uint16_t, kMaxBits + 1> count{};
    std::array<std::uint16_t, kFixedLitLen> symbol{};
};

class Inflater {
public:
    Inflater(std::string_view in, std::size_t max_out) : in_(in), max_out_(max_out) {}

    std::string run() {
        bool last = false;
        while (!last) {
            last = bits(1) == 1;
            const int type = bits(2);
            if (type == 0) {
                stored();
            } else if (type == 1) {
                fixed();
            } else if (type == 2) {
                dynamic();
            } else {
                fail("block type 3 is reserved");
            }
        }
        return std::move(out_);
    }

private:
    [[noreturn]] static void fail(const std::string& what) { throw DataError("RFC 1951 inflate: " + what); }

    int bits(int need) {
        std::uint32_t val = bitbuf_;
        while (bitcnt_ < need) {
            if (pos_ >= in_.size()) fail("the stream ends early");
            val |= static_cast<std::uint32_t>(static_cast<unsigned char>(in_[pos_++])) << bitcnt_;
            bitcnt_ += 8;
        }
        bitbuf_ = val >> need;
        bitcnt_ -= need;
        return static_cast<int>(val & ((1u << need) - 1u));
    }

    void put(char c) {
        if (out_.size() >= max_out_) fail("the output is larger than allowed");
        out_ += c;
    }

    void stored() {
        bitbuf_ = 0;  // to a byte boundary
        bitcnt_ = 0;
        if (pos_ + 4 > in_.size()) fail("a stored block's length is cut off");
        const auto byte = [this](std::size_t i) { return static_cast<unsigned>(static_cast<unsigned char>(in_[i])); };
        const unsigned len = byte(pos_) | (byte(pos_ + 1) << 8);
        const unsigned nlen = byte(pos_ + 2) | (byte(pos_ + 3) << 8);
        pos_ += 4;
        if (len != (~nlen & 0xFFFFu)) fail("a stored block's length doesn't match its complement");
        if (pos_ + len > in_.size()) fail("a stored block is cut off");
        for (unsigned k = 0; k < len; ++k) put(in_[pos_++]);
    }

    // Builds the code from the lengths; incomplete codes are allowed only for a single code (RFC 1951 3.2.7).
    static void construct(Huffman& h, const short* length, int n, bool allow_incomplete) {
        h.count.fill(0);
        for (int s = 0; s < n; ++s) ++h.count[static_cast<std::size_t>(length[s])];
        if (h.count[0] == n) return;  // no codes
        int left = 1;
        for (int len = 1; len <= kMaxBits; ++len) {
            left <<= 1;
            left -= h.count[static_cast<std::size_t>(len)];
            if (left < 0) fail("an over-subscribed Huffman code");
        }
        if (left > 0 && !allow_incomplete) fail("an incomplete Huffman code");
        std::array<std::uint16_t, kMaxBits + 1> offs{};
        for (int len = 1; len < kMaxBits; ++len) {
            offs[static_cast<std::size_t>(len + 1)] =
                static_cast<std::uint16_t>(offs[static_cast<std::size_t>(len)] + h.count[static_cast<std::size_t>(len)]);
        }
        for (int s = 0; s < n; ++s) {
            if (length[s] != 0) h.symbol[offs[static_cast<std::size_t>(length[s])]++] = static_cast<std::uint16_t>(s);
        }
    }

    int decode(const Huffman& h) {
        int code = 0;
        int first = 0;
        int index = 0;
        for (int len = 1; len <= kMaxBits; ++len) {
            code |= bits(1);
            const int count = h.count[static_cast<std::size_t>(len)];
            if (code - count < first) return h.symbol[static_cast<std::size_t>(index + (code - first))];
            index += count;
            first += count;
            first <<= 1;
            code <<= 1;
        }
        fail("a code not in the Huffman table");
    }

    void codes(const Huffman& lencode, const Huffman& distcode) {
        static constexpr std::array<short, 29> kLenBase = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                                           31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static constexpr std::array<short, 29> kLenExtra = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                            2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static constexpr std::array<short, 30> kDistBase = {1,    2,    3,    4,    5,    7,     9,     13,    17,  25,
                                                            33,   49,   65,   97,   129,  193,   257,   385,   513, 769,
                                                            1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static constexpr std::array<short, 30> kDistExtra = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                                             6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        for (;;) {
            int symbol = decode(lencode);
            if (symbol < 256) {
                put(static_cast<char>(symbol));
                continue;
            }
            if (symbol == 256) return;
            symbol -= 257;
            if (symbol >= 29) fail("a length code out of range");
            const int len = kLenBase[static_cast<std::size_t>(symbol)] + bits(kLenExtra[static_cast<std::size_t>(symbol)]);
            const int ds = decode(distcode);
            if (ds >= 30) fail("a distance code out of range");
            const std::size_t dist = static_cast<std::size_t>(kDistBase[static_cast<std::size_t>(ds)] +
                                                              bits(kDistExtra[static_cast<std::size_t>(ds)]));
            if (dist > out_.size()) fail("a distance back past the start of the output");
            for (int k = 0; k < len; ++k) put(out_[out_.size() - dist]);
        }
    }

    void fixed() {
        if (!fixed_built_) {
            std::array<short, kFixedLitLen + kMaxDist> lengths{};
            std::size_t s = 0;
            for (; s < 144; ++s) lengths[s] = 8;
            for (; s < 256; ++s) lengths[s] = 9;
            for (; s < 280; ++s) lengths[s] = 7;
            for (; s < kFixedLitLen; ++s) lengths[s] = 8;
            construct(fixed_len_, lengths.data(), kFixedLitLen, true);
            for (s = 0; s < kMaxDist; ++s) lengths[s] = 5;
            construct(fixed_dist_, lengths.data(), kMaxDist, true);
            fixed_built_ = true;
        }
        codes(fixed_len_, fixed_dist_);
    }

    void dynamic() {
        static constexpr std::array<short, 19> kOrder = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const int nlen = bits(5) + 257;
        const int ndist = bits(5) + 1;
        const int ncode = bits(4) + 4;
        if (nlen > kMaxLitLen || ndist > kMaxDist) fail("too many length or distance codes");
        std::array<short, kMaxLitLen + kMaxDist> lengths{};
        int index = 0;
        for (; index < ncode; ++index) lengths[static_cast<std::size_t>(kOrder[static_cast<std::size_t>(index)])] =
            static_cast<short>(bits(3));
        for (; index < 19; ++index) lengths[static_cast<std::size_t>(kOrder[static_cast<std::size_t>(index)])] = 0;
        Huffman lencode;
        construct(lencode, lengths.data(), 19, false);
        index = 0;
        while (index < nlen + ndist) {
            int symbol = decode(lencode);
            if (symbol < 16) {
                lengths[static_cast<std::size_t>(index++)] = static_cast<short>(symbol);
                continue;
            }
            short len = 0;
            if (symbol == 16) {
                if (index == 0) fail("a repeat with no previous length");
                len = lengths[static_cast<std::size_t>(index - 1)];
                symbol = 3 + bits(2);
            } else if (symbol == 17) {
                symbol = 3 + bits(3);
            } else {
                symbol = 11 + bits(7);
            }
            if (index + symbol > nlen + ndist) fail("too many lengths");
            while (symbol-- > 0) lengths[static_cast<std::size_t>(index++)] = len;
        }
        if (lengths[256] == 0) fail("no end-of-block code");
        int lit_codes = 0;
        for (int s = 0; s < nlen; ++s) lit_codes += lengths[static_cast<std::size_t>(s)] != 0 ? 1 : 0;
        Huffman litcode;
        construct(litcode, lengths.data(), nlen, lit_codes == 1);
        Huffman distcode;
        construct(distcode, lengths.data() + nlen, ndist, true);
        codes(litcode, distcode);
    }

    std::string_view in_;
    std::size_t max_out_;
    std::size_t pos_ = 0;
    std::uint32_t bitbuf_ = 0;
    int bitcnt_ = 0;
    std::string out_;
    bool fixed_built_ = false;
    Huffman fixed_len_;
    Huffman fixed_dist_;
};

// ---- The zip container (PKWARE's APPNOTE) ----

std::uint32_t read_le(std::string_view b, std::size_t at, int size, std::string_view where) {
    if (at + static_cast<std::size_t>(size) > b.size()) {
        throw DataError(std::string(where) + ": the zip archive is cut off");
    }
    std::uint32_t v = 0;
    for (int k = size - 1; k >= 0; --k) {
        v = (v << 8) | static_cast<unsigned char>(b[at + static_cast<std::size_t>(k)]);
    }
    return v;
}

}  // namespace

std::string inflate_raw(std::string_view data, std::size_t max_out) {
    Inflater inflater(data, max_out);
    return inflater.run();
}

std::uint32_t crc32(std::string_view data) noexcept {
    std::uint32_t crc = 0xFFFFFFFFu;
    for (char ch : data) {
        crc ^= static_cast<unsigned char>(ch);
        for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

std::vector<ZipEntry> read_zip(std::string_view bytes, std::string_view where) {
    const std::string w(where);
    // The end of central directory record: the last "PK\5\6" with room for its 22 bytes and its comment.
    if (bytes.size() < 22) throw DataError(w + ": not a zip archive (too short)");
    std::size_t eocd = std::string_view::npos;
    const std::size_t lowest = bytes.size() > 22 + 0xFFFF ? bytes.size() - 22 - 0xFFFF : 0;
    for (std::size_t at = bytes.size() - 22 + 1; at-- > lowest;) {
        if (bytes.substr(at, 4) == std::string_view("PK\x05\x06", 4)) {
            eocd = at;
            break;
        }
    }
    if (eocd == std::string_view::npos) throw DataError(w + ": not a zip archive (no end of central directory)");
    if (read_le(bytes, eocd + 4, 2, where) != 0 || read_le(bytes, eocd + 6, 2, where) != 0) {
        throw DataError(w + ": a multi-disk zip archive is not read (D-143)");
    }
    const std::uint32_t entries = read_le(bytes, eocd + 10, 2, where);
    const std::uint32_t dir_offset = read_le(bytes, eocd + 16, 4, where);
    if (entries == 0xFFFF || dir_offset == 0xFFFFFFFFu) throw DataError(w + ": a Zip64 archive is not read (D-143)");
    std::vector<ZipEntry> out;
    std::size_t at = dir_offset;
    for (std::uint32_t k = 0; k < entries; ++k) {
        if (read_le(bytes, at, 4, where) != 0x02014b50u) throw DataError(w + ": a bad central directory entry");
        const std::uint32_t flags = read_le(bytes, at + 8, 2, where);
        const std::uint32_t method = read_le(bytes, at + 10, 2, where);
        const std::uint32_t crc = read_le(bytes, at + 16, 4, where);
        const std::uint32_t csize = read_le(bytes, at + 20, 4, where);
        const std::uint32_t usize = read_le(bytes, at + 24, 4, where);
        const std::uint32_t name_len = read_le(bytes, at + 28, 2, where);
        const std::uint32_t extra_len = read_le(bytes, at + 30, 2, where);
        const std::uint32_t comment_len = read_le(bytes, at + 32, 2, where);
        const std::uint32_t local = read_le(bytes, at + 42, 4, where);
        if (at + 46 + name_len > bytes.size()) throw DataError(w + ": the zip archive is cut off");
        ZipEntry entry;
        entry.name = std::string(bytes.substr(at + 46, name_len));
        at += 46 + name_len + extra_len + comment_len;
        if (!entry.name.empty() && entry.name.back() == '/') continue;  // a directory
        if ((flags & 1u) != 0) throw DataError(w + ": " + entry.name + " is encrypted (not read, D-143)");
        if (csize == 0xFFFFFFFFu || usize == 0xFFFFFFFFu || local == 0xFFFFFFFFu) {
            throw DataError(w + ": a Zip64 archive is not read (D-143)");
        }
        // The local header: its own name and extra lengths before the data.
        if (read_le(bytes, local, 4, where) != 0x04034b50u) throw DataError(w + ": a bad local header for " + entry.name);
        const std::size_t data_at = local + 30 + read_le(bytes, local + 26, 2, where) + read_le(bytes, local + 28, 2, where);
        if (data_at + csize > bytes.size()) throw DataError(w + ": " + entry.name + " is cut off");
        const std::string_view raw = bytes.substr(data_at, csize);
        if (method == 0) {
            entry.data = std::string(raw);
        } else if (method == 8) {
            try {
                entry.data = inflate_raw(raw, static_cast<std::size_t>(usize) + 1);
            } catch (const DataError& e) {
                throw DataError(w + ": " + entry.name + ": " + e.what());
            }
        } else {
            throw DataError(w + ": " + entry.name + " uses compression method " + std::to_string(method) +
                            " (only stored and deflated are read, D-143)");
        }
        if (entry.data.size() != usize) throw DataError(w + ": " + entry.name + " is not the size its header gives");
        if (crc32(entry.data) != crc) throw DataError(w + ": " + entry.name + " fails its CRC-32 check");
        out.push_back(std::move(entry));
    }
    return out;
}

}  // namespace wh40k::core

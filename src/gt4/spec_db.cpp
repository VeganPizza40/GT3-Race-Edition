// Gran Turismo 4's car database (spec_db.h).

#include "gt4/spec_db.h"

#include <array>

namespace gt3r::gt4 {

SpecTable SpecTable::parse(ByteSpan d, std::vector<std::pair<u32, Bytes>>* every) {
    if (!has_magic(d, "GTDB")) throw FormatError("not a GTDB table");
    SpecTable t;
    const u32 n = rd32(d, 8);
    t.row_size = rd32(d, 12);
    const size_t packed = 16 + size_t(n) * 8;
    if (packed + 520 > d.size() || !t.row_size || t.row_size > 4096) throw FormatError("GTDB: truncated");
    // The codes, by length and bits.
    const size_t base_at = packed + rd32(d, packed);
    const u32 codes = rd32(d, packed + 4);
    std::array<std::map<u32, u8>, 33> code;
    for (u32 i = 0; i < codes; ++i) {
        const size_t at = packed + 520 + size_t(i) * 8;
        const u32 word = rd32(d, at), bits = word & 0xFF;
        if (bits > 32) throw FormatError("GTDB: bad code");
        code[bits][rd32(d, at + 4)] = u8(word >> 8);
    }
    const size_t rows_at = base_at + rd32(d, base_at);
    const u32 bases = rd32(d, base_at + 4);
    if (base_at + 8 + size_t(bases) * t.row_size > d.size() || rows_at > d.size()) throw FormatError("GTDB: truncated");
    const size_t mask = (t.row_size + 7) / 8;
    Bytes s;
    for (u32 i = 0; i < n; ++i) {
        size_t at = rows_at + rd32(d, 16 + size_t(i) * 8 + 4);
        if (at >= d.size()) throw FormatError("GTDB: row past end");
        const size_t count = d[at++];
        s.clear();
        for (size_t bit = 0; s.size() < count;) {
            u32 v = 0, len = 0;
            for (;; ++len) {
                if (len > 32) throw FormatError("GTDB: no such code");
                if (auto it = code[len].find(v); it != code[len].end()) {
                    s.push_back(it->second);
                    break;
                }
                if (len == 32 || at + bit / 8 >= d.size()) throw FormatError("GTDB: no such code");
                v |= u32(d[at + bit / 8] >> (bit % 8) & 1) << len;
                ++bit;
            }
        }
        if (s.empty() || (s[0] & 0x7F) >= bases) throw FormatError("GTDB: no such base row");
        const u8* b = d.data() + base_at + 8 + size_t(s[0] & 0x7F) * t.row_size;
        Bytes row(b, b + t.row_size);
        if (s[0] & 0x80) {
            size_t k = 1 + mask;
            if (s.size() < k) throw FormatError("GTDB: short row");
            for (size_t c = 0; c < t.row_size; ++c)
                if (s[1 + c / 8] >> (c % 8) & 1) {
                    if (k >= s.size()) throw FormatError("GTDB: short row");
                    row[c] = s[k++];
                }
        }
        const u32 id = rd32(d, 16 + size_t(i) * 8);
        if (every) every->emplace_back(id, row);
        t.rows[id] = std::move(row);
    }
    return t;
}

const Bytes* SpecTable::find(u32 id) const {
    auto it = rows.find(id);
    return it == rows.end() ? nullptr : &it->second;
}

namespace {

std::string text_at(ByteSpan d, size_t at) {
    const size_t len = rd16(d, at);
    if (at + 2 + len > d.size()) throw FormatError("a string past its table's end");
    std::string s(reinterpret_cast<const char*>(d.data() + at + 2), len);
    return s.substr(0, s.find('\0'));
}

} // namespace

std::map<std::string, u32> parse_spec_labels(ByteSpan d) {
    if (!has_magic(d, "GTID")) throw FormatError("not a GTID table");
    std::map<std::string, u32> out;
    const u32 n = rd32(d, 4);
    for (u32 i = 0; i < n; ++i) {
        const size_t e = 16 + size_t(i) * 8;
        out[text_at(d, 16 + size_t(n) * 8 + rd32(d, e))] = rd32(d, e + 4);
    }
    return out;
}

std::vector<std::string> parse_spec_strings(ByteSpan d) {
    if (!has_magic(d, "GTST")) throw FormatError("not a GTST table");
    std::vector<std::string> out;
    const u32 n = rd32(d, 4);
    for (u32 i = 0; i < n; ++i) out.push_back(text_at(d, 16 + size_t(n) * 4 + rd32(d, 16 + size_t(i) * 4)));
    return out;
}

} // namespace gt3r::gt4

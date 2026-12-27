#pragma once

// Gran Turismo 4's car database (specdb/<version>/): tables of fixed-size rows (<TABLE>.dbt), their labels (<TABLE>.idi)
// and string tables (<language>_StrDB.sdb, UnistrDB.sdb).
//
//   .dbt  "GTDB", u16 1, u16 8, u32 rows, u32 row size; {u32 id, u32 offset}[rows]; then the packed rows:
//           u32 size of the code table (from here), u32 codes, {u8 symbol, u8 bits}[256] (a lookup by the next eight
//           bits, not needed), {u8 bits, u8 symbol, u16 0, u32 code}[codes] (Huffman codes, first bit lowest);
//           u32 size of the base rows (from here), u32 count, that many rows as they are; then each row at its offset:
//           u8 symbols, their codes. One symbol below 0x80: that base row. Else 0x80 | base row, a mask of the bytes
//           that differ (bit 0 of the first byte: byte 0), and those bytes.
//   .idi  "GTID", u32 rows, u32 0, u32 table; {u32 offset, u32 id}[rows]; the labels: u16 length, text.
//   .sdb  "GTST", u32 strings, u32 1, u32 0; u32 offset[strings]; u16 length, text.
//
// (The formats worked out from the disc's files, each row checked against GT4 Revisited's gt4tool.)

#include "base/bytes.h"

#include <map>
#include <string>
#include <vector>

namespace gt3r::gt4 {

struct SpecTable {
    size_t row_size = 0;
    std::map<u32, Bytes> rows; // by id
    // Throws FormatError.
    // `every` (when given) receives each row in the file's order: a table can hold several of one id (a car's paints).
    static SpecTable parse(ByteSpan dbt, std::vector<std::pair<u32, Bytes>>* every = nullptr);
    const Bytes* find(u32 id) const;
};

std::map<std::string, u32> parse_spec_labels(ByteSpan idi);
std::vector<std::string> parse_spec_strings(ByteSpan sdb);

} // namespace gt3r::gt4

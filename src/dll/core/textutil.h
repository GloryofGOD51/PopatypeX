// UTF-8 text helpers shared by the item search and the perk list. Pure logic,
// no JNI and no platform headers, so the unit tests cover it directly.
#pragma once
#include <cstdint>

namespace textutil {

// Decodes one UTF-8 character at s[*i] and advances *i past it. Returns
// 0xFFFFFFFF for an invalid byte (which is skipped).
uint32_t decodeUtf8At(const char* s, int& i);

// Encodes one code point as UTF-8 into out (needs room for 5 bytes). Returns the length.
int encodeUtf8(uint32_t cp, char* out);

// Case folding for the search: ASCII + Cyrillic (A-Z -> a-z, А..Я -> а..я, Ё -> ё).
uint32_t foldCp(uint32_t c);

// True when the folded code points of `needle` appear in `hay` (in order, as a
// substring). An empty needle matches everything.
bool foldedContains(const char* hay, const char* needle);

}  // namespace textutil

// The text of a backlog card as Tokyo Necro's backlog build (TokyoNecro_en.exe 0x510f50) reads it to
// find its tips (natives_backlog.cpp).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace nyan::diesel {

// The characters the text lays out, each byte with the index of the character it starts (-1 for a
// UTF-8 sequence's later bytes and for spaces, which count as characters but take no colour). Not
// kept: CR, LF and tab, tags (<...>), and in a ruby (#...#) the '#'s, the braces and the ruby text
// between them. A byte whose top bits say it leads a sequence takes that many bytes with it (0xfe /
// 0xff lead none).
struct PlainText {
    std::string text;
    std::vector<int32_t> index;
};
PlainText plainText(const std::string& s);

}  // namespace nyan::diesel

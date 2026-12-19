#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace nyan::diesel {

// The tag-script and .ini readers of the exes that run an N1 story (Saya_en.exe, togainunochi.exe;
// natives_n1.cpp binds them to SQN1ScriptReader and SQIniFileReader).

// One element of a tag-script line: a tag (its name upper-cased, its attributes) or text.
struct N1Element {
    std::string name;   // a tag's, upper-cased; "" for text
    std::string value;  // text's
    std::vector<std::pair<std::string, std::string>> attrs;  // names upper-cased
};
using N1Line = std::vector<N1Element>;

// CN1ScriptReader's read (Saya_en.exe 0x521790, togainunochi.exe 0x522b40): the file's lines added
// to `lines`.
void readN1Script(const uint8_t* data, size_t size, std::vector<N1Line>& lines);

struct IniValue {
    int type = 0;  // 0 an integer, 1 a string (quoted in the file)
    int32_t number = 0;
    std::string text;
};
using IniSections = std::map<std::string, std::map<std::string, IniValue>>;

// CIniFileReader's load after the file is read (togainunochi.exe 0x41b080, Saya_en.exe 0x41ae60):
// the text up to its first 0 byte, a UTF-8 byte-order mark skipped, then parsed into `sections`
// (0x41b2b0 / 0x41b020): 0, or -2 if it does not parse.
int parseIniFile(const uint8_t* data, size_t size, IniSections& sections);

}  // namespace nyan::diesel

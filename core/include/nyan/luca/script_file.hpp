#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "nyan/common/bytes.hpp"

namespace nyan::luca {

// One instruction of a script:
//   i16 length (counted from here; 0 = up to the end of the file), u8 command, u8 flags,
//   [i16 source line, if flags & 1], [u16 text number, if flags & 2], operands.
// The next one starts at the length rounded up to an even number.
struct ScriptInstruction {
    static constexpr int kEnd = -1;  // the command number at the end of the script

    int32_t offset = 0;       // where it starts in the script
    int32_t next = 0;         // where the next one starts
    int command = kEnd;
    uint8_t flags = 0;
    int16_t line = 0;         // the source line, if hasLine()
    uint16_t textNumber = 0;  // if hasTextNumber(): (set of read flags << 14) | number in the set
    ByteSpan operands;        // up to the length as written, not rounded up

    bool hasLine() const { return (flags & 1) != 0; }
    bool hasTextNumber() const { return (flags & 2) != 0; }
    // Flag 4 keeps a jump that runs through the script from stopping here (context +0x4a).
    bool canStopJump() const { return (flags & 4) == 0; }
};

// One script of SCRIPT.PAK.
class ScriptFile {
public:
    ScriptFile(int number, std::string name, Bytes data, int32_t buildTime = 0, uint64_t fileValue = 0);

    int number() const { return number_; }  // its number in the archive, from 1
    const std::string& name() const { return name_; }
    const Bytes& data() const { return data_; }
    int32_t size() const { return static_cast<int32_t>(data_.size()); }
    // Both tell a state from an older build of the script: its entry in `_build_time`, and the value the
    // archive's table 0xb has for it (0 without one).
    int32_t buildTime() const { return buildTime_; }
    uint64_t fileValue() const { return fileValue_; }

    // The instruction at `offset` (Kanon.exe 0x1401816c0, CARTAGRA.exe 0x1401e1e10: the reading part of the fetch).
    // At or past the end: command kEnd. Throws nyan::Error if its head runs past the end; the exe would read on.
    ScriptInstruction at(int32_t offset) const;

private:
    int number_;
    std::string name_;
    Bytes data_;
    int32_t buildTime_;
    uint64_t fileValue_;
};

// The labels of all scripts, by which the game's menus start a scene (`_scr_label` of SCRIPT.PAK: an LZW container of
// UTF-8 text). Line n belongs to script number n (line 0 is empty): "label:offset(source line),label:offset(...),...".
// The scripts themselves jump by offsets.
class ScriptLabels {
public:
    ScriptLabels() = default;
    // Takes the file as it is in the archive (packed or not).
    // `firstLine`: the script its first line belongs to; 1 in the file of LITBUS_WIN32.exe, which has no empty line.
    explicit ScriptLabels(ByteSpan file, int firstLine = 0);

    // Where `label` starts in script `number`; 0 (the start) if it is empty or not there. Compared without regard to
    // ASCII case, the first one wins (Kanon.exe 0x140021f20, CARTAGRA.exe 0x14002cad0).
    int32_t find(int number, std::string_view label) const;

    struct Label {
        std::string name;
        int32_t offset = 0;
    };
    const std::vector<Label>& of(int number) const;
    size_t scripts() const { return lines_.size(); }

private:
    std::vector<std::vector<Label>> lines_;
};

// `_build_time`: how many languages the game's texts have, and when each script was built.
struct ScriptBuildTimes {
    int languages = 0;           // i16; 3 in all games so far
    std::vector<int32_t> times;  // the first one is script 1's (Kanon.exe 0x1401f60c0)

    static ScriptBuildTimes parse(ByteSpan file);
    // `_build_count` of LOOPERS: 16 bits per script and nothing in front of them; the languages stay 0 (Data: the file
    // has exactly one number for each script before it. Not checked in LOOPERS.exe).
    static ScriptBuildTimes parseCounts(ByteSpan file);
    int32_t of(int number) const {
        return number > 0 && static_cast<size_t>(number) <= times.size() ? times[static_cast<size_t>(number) - 1] : 0;
    }
};

// SCRIPT.PAK as the machine sees it: scripts by number and by name.
class ScriptLibrary {
public:
    // The archive's names in order, the number of the first one (1 in all games), and how to read an entry's data and
    // its value in the archive's table 0xb (may be empty: 0). Data is read when a script is first asked for and kept.
    ScriptLibrary(std::vector<std::string> names, int firstNumber, std::function<Bytes(size_t)> read,
                  std::function<uint64_t(size_t)> fileValue = {});

    // -1 if there is none. Without regard to ASCII case (Kanon.exe 0x140023dc0 on 0x140f61dd8).
    int numberOf(std::string_view name) const;
    std::string nameOf(int number) const;  // empty if there is none
    // nullptr if there is none.
    std::shared_ptr<const ScriptFile> script(int number);
    std::shared_ptr<const ScriptFile> script(std::string_view name) { return script(numberOf(name)); }

    int firstNumber() const { return first_; }
    size_t count() const { return names_.size(); }

    void setBuildTimes(ScriptBuildTimes times);
    const ScriptBuildTimes& buildTimes() const { return times_; }

private:
    std::vector<std::string> names_;
    int first_;
    std::function<Bytes(size_t)> read_;
    std::function<uint64_t(size_t)> fileValue_;
    std::unordered_map<std::string, int> byLowerName_;
    std::vector<std::shared_ptr<const ScriptFile>> loaded_;
    ScriptBuildTimes times_;
};

// The exe reads UTF-8 with sequences of up to three bytes only (Kanon.exe 0x1400ae630 and every inlined copy of it):
// a byte below 0x80 stands for itself, the others below 0xE0 take one more byte, the rest two. A character outside the
// first plane therefore does not come out as one. Bytes missing at the end count as 0.
std::u16string utf8ToUtf16(std::string_view text);  // back: utf16ToUtf8() in exe_image.hpp

}  // namespace nyan::luca

#pragma once

// Cuts of a sheet that LITBUS_WIN32.exe holds as numbers: rows of u, v, w, h. Addresses without a name are its.

#include <cstdint>
#include <vector>

#include "nyan/luca/exe_tables.hpp"

namespace nyan::luca {

class Engine;
class Image;

class LitbusCuts {
public:
    struct Cut {
        int u = 0, v = 0, w = 0, h = 0;
    };
    LitbusCuts() = default;
    LitbusCuts(std::vector<int32_t> numbers, uint64_t at) : numbers_(std::move(numbers)), at_(at) {}
    LitbusCuts(const ExeImage& exe, const ExeTable& table) : LitbusCuts(readExeNumbers(exe, table), table.address) {}

    // The tables lie one behind the other, and a row before or behind one is a row of its neighbour, as in the exe.
    Cut cut(uint32_t table, int row) const {
        const int64_t at = (static_cast<int64_t>(table) - static_cast<int64_t>(at_)) / 2 + int64_t{row} * 4;
        if (at < 0 || at + 4 > static_cast<int64_t>(numbers_.size())) return {};
        const int32_t* const c = &numbers_[static_cast<size_t>(at)];
        return {c[0], c[1], c[2], c[3]};
    }
    void set(Image& image, uint32_t table, int row) const;  // 0x433c60 and 0x4540c0
    void draw(Engine& engine, Image& sheet, uint32_t table, int row, float x, float y, uint32_t colour) const;  // 0x468430

private:
    std::vector<int32_t> numbers_;
    uint64_t at_ = 0;
};

}  // namespace nyan::luca

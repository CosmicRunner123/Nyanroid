#pragma once

// A picture of three by three cells, drawn as large as it is asked for: the corners keep their size, the rest is drawn out.
// KOUSAI_TOSHI.exe 0x1403c5b60, for the plates under its pages' marks. (With six edges in place of four it has five cells in a row, which
// is asked for by nobody who was read.)

#include <array>
#include <cstdint>

#include "nyan/luca/image.hpp"
#include "nyan/luca/services.hpp"

namespace nyan::luca {

// `across`, `down`: the edges of the cells in the picture.
void drawNineCells(Services& services, Image& image, uint32_t colour, int x, int y, int w, int h, const std::array<int, 4>& across, const std::array<int, 4>& down);

}  // namespace nyan::luca

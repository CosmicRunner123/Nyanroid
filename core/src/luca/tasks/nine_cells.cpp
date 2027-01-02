#include "nyan/luca/tasks/nine_cells.hpp"

#include "nyan/luca/draw.hpp"

namespace nyan::luca {

void drawNineCells(Services& services, Image& image, uint32_t colour, int x, int y, int w, int h, const std::array<int, 4>& across, const std::array<int, 4>& down) {
    struct Cell {
        int at, size, from, own;
    };
    const auto cells = [](const std::array<int, 4>& edges, int place, int size) {
        const int more = size - (edges[3] - edges[0]);
        return std::array<Cell, 3>{{{place, edges[1] - edges[0], edges[0], edges[1] - edges[0]},
                                    {place + edges[1] - edges[0], edges[2] - edges[1] + more, edges[1], edges[2] - edges[1]},
                                    {place + edges[2] - edges[0] + more, edges[3] - edges[2], edges[2], edges[3] - edges[2]}}};
    };
    image.setPlace(0, 0);
    image.prepare();
    if (image.stateNow() < 5) return;
    Canvas& canvas = *services.canvas;
    const auto real = [](int value) { return static_cast<float>(value); };
    canvas.beginBatch(image.params, image.params.texture, 9);
    for (const Cell& row : cells(down, y, h)) {
        for (const Cell& column : cells(across, x, w)) {
            canvas.batchRect(image.params, colour, colour, colour, colour, image.drawX() + real(column.at), image.drawY() + real(row.at), real(column.size), real(row.size),
                             real(column.from), real(row.from), real(column.own), real(row.own));
        }
    }
    canvas.endBatch(image.params);
}

}  // namespace nyan::luca

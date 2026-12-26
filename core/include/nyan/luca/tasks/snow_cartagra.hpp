#pragma once

// The falling snow of CARTAGRA.exe (class task::cSnow, vtable 0x140514db8, object 0x1418983a0, constructor 0x140022080): 400 or 500
// flakes, the same ones as the specks of its title (title_specks.hpp), drawn at the task's place in the scene. It snows until the
// script or a change of the picture ends the task. Kanon.exe has a class of the same name with other flakes and another picture
// (its MAIN 0x140366580): that is another port.

#include <vector>

#include "nyan/luca/image.hpp"
#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/image_linked.hpp"
#include "nyan/luca/tasks/title_specks.hpp"

namespace nyan::luca {

class SnowCartagra : public ImageLinkedTask {
public:
    explicit SnowCartagra(Engine& engine);

    // (38 is the base class's: the place alone.)
    void prepareDraw() override;        // 3: 0x1403cea50
    void main() override;               // 12: 0x1403ce580
    void draw(DrawStep step) override;  // 18: 0x1403cead0
    void resetFields() override;        // 26: 0x1403ceba0

    // The flakes of a new snowfall; `heavy`: the script's variable 6068 is 2. In 0x1403ce580.
    static std::vector<TitleSpeck> makeFlakes(const TitleSpeck::Frame& frame, bool heavy);

private:
    TitleSpeck::Frame frame();
    // The last picture of the scene that covers the screen by its kind, or a plain colour of a picture or layer; 0 = none.
    // 0x1401ebd40.
    int sceneryPicture();

    RandomGenerator random_;          // +0x1040, 0x1418993e0; the exe's title uses this one for its specks, too
    Image picture_;                   // +0x1a08
    std::vector<TitleSpeck> flakes_;  // [+0x3b00], their number +0x103c; empty: MAIN hasn't made them
    uint32_t color_ = 0xffffff;       // of all flakes (+0x11c of each)
};

}  // namespace nyan::luca

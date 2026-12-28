#pragma once

// The pictures' page of LITBUS_WIN32.exe, the task CGMode (class cCGMode, vtable 0x79c754, object 0xf628f0): pages of twenty
// thumbnails, and one screen lower the picture that was chosen. The later games' page is CGGallery (tasks/cg_gallery.hpp).

#include <functional>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/params.hpp"
#include "nyan/luca/tasks/early_extra.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"
#include "nyan/luca/tasks/page_render.hpp"

namespace nyan::luca {

class EarlyGallery : public EarlyExtra {
public:
    explicit EarlyGallery(Engine& engine);

    void init() override;                      // 9, 0x525a90
    void onStart() override;                   // 12, 0x525dc0
    void main() override;                      // 10, 0x525de0
    void prepareDraw() override;               // 2, 0x528850
    void draw(DrawStep step) override;         // 14, 0x528900
    void resetFields() override;
    void listFiles(FileList& files) override;  // 24, 0x525ae0
    void writeConfig(Bytes& out) override;     // 53, 0x5297e0
    void readConfig(ByteReader& in) override;  // 54, 0x529830
    bool hasItem(int page, int column, int row) override;  // 62, 0x529990
    int total() override;                      // 63, 0x437360
    int unseen() override;                     // 64, 0x437400

    using Seen = std::function<bool(int picture)>;
    // Of a tab, below 0 of all.
    static int totalOf(const CgGallery& table, int tab);
    static int unseenOf(const CgGallery& table, int tab, const Seen& seen);
    static int sizeOf(const CgGallery& table, int tab, int place);                   // 0x437300
    static int seenOf(const CgGallery& table, int tab, int place, const Seen& seen);  // 0x4374d0

private:
    static constexpr int kColumns = 5, kRows = 4, kCells = kColumns * kRows, kStepX = 0xee, kStepY = 0x8a;

    bool seen(int picture) const;
    int count() const;                          // places of the tab
    int placeUnderCursor() const;
    int picture(int place, int number) const;   // 0x437200
    int nextSeen(int place, int from, int step) const;
    void openPictures();
    void openThumbs();                          // 0x528ca0, with the wait for it
    void cursorToThumb();                       // 0x5299f0
    void keepMusic();                           // 0x5298b0
    bool closeAsked();
    void chooseMusic();
    bool view();                                // 0x526e30
    void showPicture(int picture);              // 0x5284b0
    void turnTo(int picture, int side);
    void captureView();                         // 0x5287c0
    bool viewMoves();
    void stopView();
    void drawPage(int x, int page);             // 0x528d10
    void drawSeen(int x, int y, int seen, int size);
    void drawViewer();
    void drawNumber();

    PageRender lastView_;                       // the exe takes the next of the renders for masks
    bool lastViewFollows_ = false;
    int lastViewX_ = 0;
    ImageList base_;                            // +0x1378
    ImageList thumbList_;
    PicturePointer<Image> percent_;             // +0x1200
    PicturePointer<Image> numberDigits_;        // +0x1600
    PicturePointer<Image> seenDigits_;          // +0x1604
    PicturePointer<Image> plate_;               // +0x1608
    std::vector<PicturePointer<Image>> thumbs_;  // +0x1610
    PicturePointer<Image> viewed_;              // +0x1c54
    TouchAreas cells_;                          // +0x1588
    bool shown_ = false;                        // +0x1c58
    int tab_ = 0;                               // +0x1c5c: nothing in the exe sets it
    int number_ = 0;                            // +0x1e00: which one of the place is shown
    EvScroll scroll_;                           // +0x1e08
    int music_ = -1;                            // +0x2a18: chosen in BGMSelect; 0 = none, below 0 = the title's
    Fader<int> numberSign_;                     // +0x2a1c
    int below_ = 0;                             // +0x2a84: where the viewer is
};

}  // namespace nyan::luca

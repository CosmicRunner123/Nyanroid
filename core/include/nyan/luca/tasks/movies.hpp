#pragma once

// The gallery of films behind the title's "extras" (class task::cMovies, Kanon.exe vtable 0x140487378, CARTAGRA.exe 0x1404f6898,
// LUNARiA.exe 0x140484370, AIR.exe 0x14047f4e8): the films the player has seen can be played again.
//
// Only CARTAGRA.exe's title leads here, and only its exe has films in the list (0x140017030). In the other three the list
// (Kanon.exe 0x140f291a8, LUNARiA.exe 0x140f6a358, AIR.exe 0x140f6fc90) is never filled and nothing opens the page: a script's
// TASK would show an empty one. SummerPocketsRB.exe has the class too (not checked in SummerPocketsRB.exe).
//
// Not ported: task::cMovies::cVolumeSetting (Kanon.exe 0x140080300, 0x140081170; CARTAGRA.exe 0x1400d7480, 0x1400d87e0), the child
// task "VolumeSetting" that slot 11 (0x14007e4b0, 0x1400d4c50) registers: a window in which the developers set a film's volume.
// Only a hint that is there with their switch 0x140583b0c (CARTAGRA.exe 0x1405c1de8) opens it.

#include <cstdint>
#include <string>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/tasks/extra_base.hpp"
#include "nyan/luca/tasks/extra_look.hpp"

namespace nyan::luca {

class Engine;
class ExeImage;

// A film of the list, 0x48 bytes in the exe.
struct GalleryFilm {
    int32_t variable = 0;     // +0x00: set by the script when it has been seen
    std::string name;         // +0x08: read from the exe
    float volume = 1.0f;      // +0x30
    int32_t before = 65001;   // +0x34: the colour the page fades to, 65000 white or 65001 black
    int32_t after = 65001;    // +0x38: the colour the page comes back from
    bool there = false;       // +0x3c: it has a file
    int32_t wait = 0;         // +0x40: frames the last colour stays, if the film has run to its end
};
// The films of a game; empty for all but CARTAGRA.exe, whose names are in the exe (0x140017030).
std::vector<GalleryFilm> galleryFilms(const ExeImage& exe);

class Movies : public ExtraBase {
public:
    explicit Movies(Engine& engine);

    void beforeFibers() override;              // 1, Kanon.exe 0x14007e650, CARTAGRA.exe 0x1400d54b0
    void main() override;                      // 12, 0x14007e690, 0x1400d5540
    void onStart() override;                   // 14, 0x14007e570, 0x1400d4cc0
    void draw(DrawStep step) override;         // 18, 0x14007ff60, 0x1400d7180
    void resetFields() override;               // 26, 0x140080000, 0x1400d71f0
    void listFiles(FileList& files) override;  // 31, CARTAGRA.exe 0x1400d4c90
    void onLanguageChange() override;          // CARTAGRA.exe's 69, 0x1400d5500
    int total(int group) override;             // 83, 0x1400800b0, CARTAGRA.exe's 85, 0x1400d72a0
    int unseen(int group) override;            // 84, 0x140080120, CARTAGRA.exe's 86, 0x1400d72f0

private:
    void openPictures();
    void addFilms();
    void drawItem(ItemSelect::Item& item, ItemSelect::Cursor& cursor);  // CARTAGRA.exe 0x1400d6f40
    bool seen(int film);     // 0x140080010, CARTAGRA.exe 0x1400d7200
    bool listBusy() const;   // CARTAGRA.exe 0x140031450
    bool closeAsked();
    void playChosen();
    void playFilm(const GalleryFilm& film);
    void retakeTitleIfMouse();

    Engine& engine_;
    ExtraLook look_;                        // +0xdf8 to +0x3b97, +0x5fc0 on
    ItemSelect list_;                       // +0x8b38, CARTAGRA.exe +0x8e98
    // CARTAGRA.exe's offsets.
    ImageList front_;                       // +0xb530: everything but the captions of what has been seen
    ImageList captions_;                    // +0x5c10
    PicturePointer<Image> stills_;          // +0xbc48: one cell for every film, and one for those not seen yet
    PicturePointer<Image> frame_;           // +0xbc80: the cursor and its light, one above the other
    PicturePointer<ImageRef> closed_;       // +0xbcb8
    PicturePointer<ImageRef> open_;         // +0xbcf0
    PicturePointer<ImageRef> cursor_;       // +0xbd28
    PicturePointer<ImageRef> cursorLight_;  // +0xbd60
    // (+0xbda8: a picture of a list of its own, +0xb788, that never gets a file. +0xbde0: the group of films, always 0.)
    std::vector<GalleryFilm> films_;        // the exe's global table, 0x140fc4378
    int left_ = 0;                          // +0xbc3c, Kanon.exe +0xb5e4: where the list begins
    bool shown_ = false;                    // +0xbc38, Kanon.exe +0xb5e0
    bool playing_ = false;                  // +0xbc40, Kanon.exe +0xb5e8: a film runs
};

}  // namespace nyan::luca

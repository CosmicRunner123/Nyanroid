#pragma once

// The music page of LITBUS_WIN32.exe, the task MusicMode (class cMusicMode, vtable 0x79f4ec): four pages of two columns with eight
// pieces each, and at the top what plays with a few words about it. The later games' page is Music (tasks/music.hpp).

#include <array>
#include <vector>

#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/music_tracks.hpp"
#include "nyan/luca/tasks/early_extra.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class EarlyMusic : public EarlyExtra {
public:
    explicit EarlyMusic(Engine& engine);

    void init() override;
    void onStart() override;                   // 12, 0x533880
    void main() override;                      // 10, 0x533a30
    void draw(DrawStep step) override;         // 14, 0x534480
    void afterFibers() override;               // the loudness goes on; in the exe the sound channel does that itself
    void resetFields() override;
    void listFiles(FileList& files) override;  // 24, 0x533630
    bool hasItem(int page, int column, int row) override;  // 62, 0x534b80
    int total() override;                      // 63, 0x534c10
    int unseen() override;                     // 64, 0x534c20

    // The index of the piece at a place, -1 = none there.
    int pieceAt(int page, int column, int row) const;
    int playing() const { return playing_; }

private:
    static constexpr int kColumns = 2, kRows = 8, kStepX = 0x25a, kStepY = 0x46;

    void openPictures();
    void choose();
    bool closeAsked();
    bool heard(int number) const;              // 0x534bd0
    void drawPage(int x, int page);            // 0x534740
    void drawPlaying();

    std::vector<MusicTrack> pieces_;           // [0x9c4c78]
    int left_ = 0;                             // +0x1544
    int playing_ = -1;                         // +0x154c: which piece was chosen
    std::array<Text, 2> notes_;                // +0x1560, 0x378 each
    ImageList pictures_;                       // +0x1378
    TouchAreas cells_;                         // +0x14d8
    PicturePointer<Image> digits_;             // +0x1200
    PicturePointer<Image> plate_, playingRow_, sign_;  // +0x1554, +0x1558, +0x155c
    Fader<int> loudness_;                      // the music channel's
    bool ownLoudness_ = false;
    bool shown_ = false;
};

}  // namespace nyan::luca

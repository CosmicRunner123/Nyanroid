#pragma once

// A small game of LITBUS_WIN32.exe: four things are put together before the player's eyes, piece by piece; he takes each when it is
// complete and before a piece too many comes. class cMgHZ. Addresses without a name are LITBUS_WIN32.exe's.

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/litbus_cuts.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"

namespace nyan::luca {

class LitbusSculptures final : public LitbusEffect {
public:
    static constexpr int kPlaces = 4, kParts = 20, kKinds = 3;

    explicit LitbusSculptures(Engine& engine);
    void listFiles(FileList& list) override;  // 0x58b900
    void onStart() override;                  // 0x58b9e0
    void main() override;                     // 0x58be10
    void afterFibers() override { languageKeyFocused(); }  // 0x49dba0
    void draw(DrawStep step) override;        // 0x58e8c0
    void onEnd() override;                    // 0x5916c0
    bool rebuild() override { return false; }  // 0x438fb0: it stays as it is

    // ---- arithmetic
    // One piece of a kind: a row of little_busters::kSculptureParts.
    struct Part {
        int32_t group = -1;                  // 0 comes by itself, 1 the main one, of which there is one alone; 2 to 5 what comes with it
        std::array<int32_t, 2> needs{-1, -1};         // pieces that have to be there, -1 none
        std::array<int32_t, 3> without{-1, -1, -1};   // and those that must not be
        int32_t wanted = 0;                  // 1 it has to be there, 2 it must not, 0 there is no such piece
        int32_t cut = -1;
        int32_t x = 0, y = 0;                // for a screen 800 wide
    };
    using Parts = std::span<const Part>;     // the twenty of a kind
    using There = std::array<bool, kParts>;  // which are on show
    static std::vector<Part> partsFrom(std::span<const int32_t> numbers);
    static bool complete(Parts parts, const There& there);              // 0x58ed30
    static bool mayCome(Parts parts, const There& there, int part);     // in 0x58be10, 0x58d292 to 0x58d5cb
    // What is said about a thing that the player has taken, and whether it was right. 0x58ede0.
    struct Verdict {
        int remark = -1;
        bool right = false;
    };
    static Verdict judge(int kind, Parts parts, const There& there, RandomGenerator& random);
    // Which of the pieces that may come does: groups 0, 1 to 3, and 4 and 5. `passed`: places that no piece of group 0 was found for.
    // In 0x58be10, 0x58d603 to 0x58d924.
    struct Choice {
        enum class From : uint8_t { None, Free, Attached, Extra } from = From::None;
        int index = 0;
    };
    static Choice choose(int free, int attached, int extra, int passed, std::span<const int32_t> chances, RandomGenerator& random);
    static std::array<int, 3> orderOf(int number);  // one of the six orders of the kinds, 0x58bb70
    static int resultOf(int score);                 // 0x58ddfb
    // Which row of numbers says how the pieces that lie there make room for this one, as an address; 0 = they stay. 0x5913f0.
    static uint32_t roomFor(int kind, int part);

private:
    struct PlaceOf {
        int kind = 0;                            // +0x16e0
        int voice = 0, channel = 0;              // +0x16e4, +0x16e8
        bool waits = false;                      // +0x16ec: nothing more can come here
        bool taken = false;                      // +0x16ed
        Image* body = nullptr;                   // +0x16f0; (+0x16f4 is an empty picture nobody uses)
        std::array<ImageRef*, kParts> parts{};   // +0x16f8
        Image* answer = nullptr;                 // +0x1ef78
        int64_t since = 0;                       // +0x1ef80: the last piece, ms
        int left = 0;                            // +0x1ef88: frames until the next body comes
    };

    void openPictures();
    void title();
    void appear();              // phase 100
    void play();                // phase 101
    void result();              // phase 102
    void finish();              // from 0x58e18c on
    void nextKind(PlaceOf& place);
    void bodyAt(PlaceOf& place, int number, int frames);
    void quietVoices();         // 0x58cb35
    void newBodies();           // 0x58cbd8
    void nextPart();            // 0x58d014
    void makeRoom(PlaceOf& place, int part);  // 0x5913f0
    void partSound(int place, int part);      // 0x591580
    bool input();               // 0x58da1f on; true: the player leaves
    bool asked();
    bool mayTake(const PlaceOf& place) const;
    void take(int number);      // 0x58e470
    void clear(PlaceOf& place);  // 0x58ec10
    void say(PlaceOf& place, int remark);     // 0x58fe00
    void putCursor();
    There there(const PlaceOf& place) const;
    Parts partsOf(int kind) const;
    void letGo();

    std::vector<Part> parts_;
    std::vector<int32_t> chances_, room_;
    LitbusCuts cuts_;
    RandomGenerator random_;              // +0xce0
    ImageList things_, board_, titles_;   // +0xa58, +0xb08, +0xbb8
    ImageList pieces_;                    // the places' pictures: drawn one by one over everything
    std::array<PlaceOf, kPlaces> places_;
    std::array<Image*, 15> cutOuts_{};    // +0xc74
    Image *cursor_ = nullptr, *digitTens_ = nullptr, *digitOnes_ = nullptr;  // +0xccc, +0xcd4, +0xcd8
    Image *scoreBoard_ = nullptr;         // +0xcb4
    int left_ = 0, top_ = 0;              // +0x16a8, +0x16ac
    bool drawn_ = false;                  // +0x16b0
    int score_ = 0, taken_ = 0;           // +0x16b4, +0x16bc
    int chosen_ = -1;                     // +0x16b8: the place the keys have chosen, -1 none
    std::array<int, 18> order_{};         // +0x779a0
    int next_ = 0;                        // +0x779e8
    int64_t shines_ = 0;                  // +0x77a00: the cursor is bright until then
    Fader<int> shade_;                    // +0x77a08
    std::array<int, kPlaces> pressed_{};  // +0x77b68 (+0x77b48, the same for those held, stays -1: nothing writes it)
    TouchAreas bodies_, field_;           // +0x77a70, +0x77adc
};

}  // namespace nyan::luca

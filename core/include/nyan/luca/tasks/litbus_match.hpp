#pragma once

// The baseball match of LITBUS_WIN32.exe: who plays, the board, the players' pictures, the ball's flight. The scenario plays the match
// itself and tells this task what to show, one state after another. class cGm. Addresses without a name are LITBUS_WIN32.exe's.

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "nyan/luca/context.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"

namespace nyan::luca {

class LitbusMatch final : public LitbusEffect {
public:
    explicit LitbusMatch(Engine& engine);
    void startFromScript(ScriptVm& script) override;                     // 38: 0x57cf40
    void filesOfWalk(Context& walker, FileList& list) override;  // slot 60: 0x581e40
    void onStart() override;                                             // 0x57fd80
    bool onOpen() override;                                              // 0x57fdf0
    bool onContinue() override;                                          // 0x580680
    bool onClose() override;                                             // 0x5819a0
    void draw(DrawStep step) override;                                   // 0x581a40
    void writeState(Bytes& out) override;                                // 0x582060
    void readState(ByteReader& in) override;                             // 0x5820d0
    bool rebuild() override { return false; }                            // 0x438fb0: it stays as it is

    // ---- arithmetic
    // The picture of a player in a pose, 0 = none; the opponents look one way or the other. 0x583760.
    static int pictureOf(int player, int pose, int opponents);
    // One row of a curve of the ball.
    struct Arc {
        int32_t until = 0;  // part of the whole time in 1/10000, 0 = the end of the curve
        int32_t height = 0;
        int32_t halfTurns = 0;
    };
    // How high the ball is `passed` ms after it began, in the part that began at `began` and ends at `until`. In 0x580680.
    static float heightOf(const Arc& arc, int32_t passed, int32_t began, int32_t until);
    static int32_t endOf(const Arc& arc, int32_t time) { return arc.until * time / 10000; }
    // Where the ball's window comes from and goes to, and the ball in it, `d` wide. States 300 to 319 of 0x57cf40.
    struct Flight {
        int field = 0, ball = 0;         // the cuts
        int windowX = 0, windowY = 0, windowToX = 0;
        int x = 0, y = 0, toX = 0;       // the ball's middle; the end is its left edge
        int frames = 0, time = 0;        // of its way; ms of its height
        bool easesOut = false;
    };
    static Flight flightOf(int number, int w, int h, int d);
    // The digits of a number on the boards: up to three of them. 0x583230, 0x583600.
    struct Digits {
        std::array<int, 3> value{};
        int count = 1;
    };
    static Digits digitsOf(int32_t value);

private:
    struct Cut {
        int u = 0, v = 0, w = 0, h = 0;
    };
    Cut cut(uint32_t table, int row) const;  // 0x433c60 takes one as an image's source
    void setCut(Image& image, uint32_t table, int row) const;
    void drawCut(Image& sheet, uint32_t table, int row, float x, float y, uint32_t colour) const;  // 0x468430
    static uint32_t whiteAs(const Image& image);  // white with the alpha that it was drawn with

    void listState(FileList& list, int state, int player, int pose, int opponents) const;  // 0x57f9d0
    void letGo(int state);                                                  // 0x581f70
    bool runState(ScriptVm& script);
    void keepScript(Context& context);
    void takeKept(bool andScreen);
    void giveUp();
    bool wantsToGiveUp() const;

    void showPlayers();
    void showName(int player);  // 0x584a50
    void showBall(const Flight& flight, int curve);
    void windowOpens(int field, int ball);  // 0x584390
    void lineUp();              // 0x5821f0
    bool callOut(ScriptVm& script, int kind, int32_t ms, int text);
    void callOutMoves();
    void ballMoves();
    bool ballEnds();

    void drawBoard();                                          // 0x582e60
    void drawBoardNumber(int32_t value, int side, int column);  // 0x583230
    void drawResult();                                         // 0x5834f0
    void drawResultNumber(int32_t value, int x, int y);         // 0x583600
    void drawLamps();                                          // 0x5845e0
    void drawPlayerNumber(int32_t value, int x, int y);         // 0x585490
    void drawScore(int32_t value, int x, int y);                // 0x585540

    std::vector<int32_t> cuts_, places_;
    std::vector<int32_t> curves_;

    int state_ = 0;           // +0xedc: the last one asked for
    int running_ = 0;         // +0x9fc: what runs; with 998 and 999 the player gives up
    int resumes_ = 0;         // +0x19d8
    int openStep_ = 0;        // +0x9f8
    bool drawn_ = false;      // +0xed8
    bool lamps_ = true;       // +0x1980
    int64_t boardSince_ = 0;  // +0x1988
    int player_ = -1;         // +0x1990
    int pose_ = -1;           // +0x1994

    ImageList field_, ball_, call_, result_;  // +0xac8, +0xb78, +0xc28, +0xcd8
    Fader<int> black_, leaves_;               // +0xee8, +0xf50
    RandomGenerator random_;                  // +0xfb8

    // field_
    Image *plate_ = nullptr, *name_ = nullptr, *kana_ = nullptr, *nameLine_ = nullptr;  // +0xd88, +0xd8c, +0xd90, +0xd94
    Image *order_ = nullptr, *position_ = nullptr, *plateDigits_ = nullptr;             // +0xd98, +0xd9c, +0xda0
    Image *list_ = nullptr, *cursor_ = nullptr;                                         // +0xda4, +0xda8
    std::array<Image*, 9> rowNames_{}, rowNumbers_{}, rowPositions_{};                  // +0xdac, +0xdd0, +0xdf4
    std::array<Image*, 5> runners_{};                                                   // +0xe18
    Image* lampSheet_ = nullptr;                                                        // +0xe2c
    Image *half_ = nullptr, *inning_ = nullptr, *scoreDigits_ = nullptr;                // +0xe34, +0xe38, +0xe3c
    Image *scorePlate_ = nullptr, *scoreLine_ = nullptr, *scoreSide_ = nullptr;         // +0xe40, +0xe44, +0xe48
    Image *board_ = nullptr, *boardDigits_ = nullptr;                                   // +0xe4c, +0xe50
    Image* cutIn_ = nullptr;                                                            // +0xe64
    // result_
    Image *word_ = nullptr, *results_ = nullptr, *resultMiddle_ = nullptr, *resultDigits_ = nullptr;  // +0xe54, +0xe58, +0xe5c, +0xe60
    // ball_
    Image *window_ = nullptr, *windowRegion_ = nullptr, *flying_ = nullptr;             // +0xe68, +0xe6c, +0xe70
    Image *callGround_ = nullptr, *callSheet_ = nullptr;                                // +0xe74, +0xe7c
    // call_
    Image *callRegion_ = nullptr, *callText_ = nullptr;                                 // +0xe78, +0xe80
    std::array<ImageRef*, 18> lines_{};                                                 // +0xe84 twelve, +0xeb4 two, +0xebc four
    int64_t callUntil_ = 0;                                                             // +0xed0

    int curve_ = -1, arc_ = 0;                    // +0x1998: the curve and its row, -1 = none
    int64_t curveSince_ = 0;                      // +0x19a0
    int32_t arcBegan_ = 0, curveTime_ = 0;        // +0x19a8, +0x19ac
    float height_ = 0.0f;                         // +0x19b4
    int windowW_ = 0, windowH_ = 0, ballW_ = 0;   // +0x19e0, +0x19e4, +0x19e8
    int ballWait_ = 0;                            // +0xee0

    // What TASK 998 has kept of the scenario, to go back to when the player gives up: +0x19bc, and that it has, +0x19b8.
    bool kept_ = false;
    Bytes keptBytes_;
};

}  // namespace nyan::luca

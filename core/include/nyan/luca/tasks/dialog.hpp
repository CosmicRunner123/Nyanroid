#pragma once

// All questions and messages of the game (class task::cDialog, Kanon.exe vtable 0x14048dd48): a box in the middle of the
// screen with a text, buttons or a list of choices, over a shade. The exe has three objects of the class (engine.hpp):
//   dialog()   Dialog  (0x1410b69f0), over the menus: nearly all questions
//   dialog2()  Dialog2 (0x1410c8610), with the message window's text and under the menus: ClearSave
//   dialog3()  Dialog3 (0x1410da230), over everything and all fades, and it alone gets the input: Exit
//
// How a task asks:
//     Dialog& dialog = engine.dialog();
//     dialog.shadeAtOnce(engine.style->pageShade);          // or the shade comes with the box
//     dialog.ask(Dialog::kQuestion, dialog.fixedText(FixedText::AskLoad));
//     while (dialog.open()) Fiber::yield();
//     if (dialog.answer == 1) ...

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/render_picture.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

// The texts the exe itself holds and hands out to every page (cDefineBase's constructor: Kanon.exe 0x14008cf40, CARTAGRA.exe
// 0x1400e3d40, LUNARiA.exe 0x14008c3f0, AIR.exe 0x14008d070): questions, messages, and the captions of key hints. The numbers
// are Kanon.exe's globals. fixedText() reads them from the player's exe.
enum class FixedText {
    LanguageName,            // 0x141034ab0
    Yes, No, Close,          // 0x141034b30, bb0, c30: the dialogs' buttons
    ClearDataSaved,          // 0x141034cb0
    NoQuickSave,             // 0x141034d30: there is none
    QuickSaveForbidden,      // 0x141034db0
    QuickLoadForbidden,      // 0x141034e30
    AskJumpToMessage,        // 0x141034eb0: from the log
    QuickSaving,             // 0x141034f30
    SystemDataSaving,        // 0x141034fb0
    SystemDataBroken,        // 0x141035030: asks whether to try again
    SystemDataOverwrite,     // 0x1410350b0: asks whether to write over the broken file
    VoiceDataBroken,         // 0x141035130: asks whether to try again
    VoiceDataOverwrite,      // 0x1410351b0: asks whether to write over the broken file
    QuickSaveBroken,         // 0x141035230
    AskLoad,                 // 0x1410352b0
    SaveBroken,              // 0x141035330
    ReadError,               // 0x1410353b0
    AskSave,                 // 0x141035430
    AskOverwrite,            // 0x1410354b0
    Saving,                  // 0x1410356b0
    SystemDataSavingBox,     // 0x141035730
    ClearDataSaving,         // 0x1410357b0
    Saved,                   // 0x141035530
    AskDelete,               // 0x1410355b0
    DeleteForbidden,         // 0x141035630
    AskToPage,               // 0x141035830: back to where the scene was started
    AskToTitle,              // 0x1410358b0
    AskDefaults,             // 0x141035930: this page of the options
    ChangingFonts,           // 0x1410359b0
    AskJumpToChoice,         // 0x141035a30
    AskJumpToChapter,        // 0x141035ab0
    AskJumpToEither,         // 0x141035b30
    JumpingToChoice,         // 0x141035bb0
    JumpingToChapter,        // 0x141035c30
    JumpingToEither,         // 0x141035cb0
    JumpStopped,             // 0x141035d30: at a text that hasn't been read
    AskBackToChoice,         // 0x141035db0
    AskToChapterStart,       // 0x141035e30
    AskBackToChapter,        // 0x141035eb0
    AskToGameStart,          // 0x141035f30
    AskLoadAutoSave,         // 0x141035fb0: written when the game crashed
    HintClose, HintBack, HintLink, HintBack2, HintDelete,        // 0x141036030, 0b0, 130, 1b0, 230: captions of key hints
    HintLatest, HintDefaults, HintSampleVoice, HintControls,     // 0x1410362b0, 330, 3b0, 430
    HintLanguages, HintPlayVoice, HintJump, HintVoiceList,       // 0x1410364b0, 530, 5b0, 630
    HintMusic, HintReset, HintLog, HintDeleteVoice, HintToPlaylist,  // 0x1410366b0, 730, 7b0, 830, 8b0
    HintToVoiceList, HintContinuous, HintMusic2, HintEdit,       // 0x141036930, 9b0, a30, ab0
    HintShowPreview, HintHidePreview, HintHoldContinuous,        // 0x141036b30, bb0, c30
    TextPreview,             // 0x141036cb0: the options' sample text
    TextPreviewLong,         // 0x141036d28
    ChooseLanguages,         // 0x141036da0
    SoundOutputLater,        // 0x141036e20
    // Only in CARTAGRA.exe (its globals)
    AskQuickSave,            // 0x1410e6660
    AskEndPlayback,          // 0x1410e71a0
    NoVoiceHere,             // 0x1410e7aa0
    VoiceListFull,           // 0x1410e7b30
    PlaylistFull,            // 0x1410e7bc0
    PlaylistHelp,            // 0x1410e7c50
    ChooseMusicHelp,         // 0x1410e7ce0
    AskClearVoiceList,       // 0x1410e7d70
    AskClearPlaylist,        // 0x1410e7e00
    EditPlaylistHelp,        // 0x1410e7e90
    AddVoices, ChooseMusic, ClearList, Cancel,  // 0x1410e7f20, 1410e7fb0, 1410e8040, 1410e80d0
    HintDeleteShort,         // 0x1410e8af0
    ChooseLanguages2,        // 0x1410e91a0
    HintPlaylist,            // 0x1410e9470
    VoiceGoesHere,           // 0x1410e9500
    OnlyMusicHere,           // 0x1410e9590
    NoteHint,                // 0x1410e92c0
    Count
};

using LanguageStrings = std::array<std::u16string, kMostLanguages>;  // Japanese, English, Chinese

// Throws nyan::Error if this exe isn't one whose places are known, or hasn't got the text.
LanguageStrings fixedText(const ExeImage& exe, FixedText which);
// Any three strings of the exe (UTF-8, ended by a 0), as its functions put them together; 0 = an empty one. For what a task
// holds itself; ask LucaExe::knownBuild before.
LanguageStrings exeTexts(const ExeImage& exe, const std::array<uint64_t, kMostLanguages>& addresses);

// Where the exes differ: the numbers and pictures the first function of each sets at the start (Kanon.exe 0x1402f9b20 and
// AIR.exe 0x1402f8ab0 have the same ones; LUNARiA.exe 0x1402f37a0, CARTAGRA.exe 0x14035d820), and what their code does.
struct DialogRules {
    // How the box, the buttons and the choices are drawn.
    enum class Look {
        Cells,  // a frame of nine cells; the button under the cursor has a frame and a glow of its own. Kanon.exe, AIR.exe
        Glow,   // the same with one picture for all, the glow between button and frame. LUNARiA.exe
        Rows,   // a large picture cut to the box; buttons are rows of a picture. CARTAGRA.exe
        Plain,  // guess: plain frames in the game's colours (`plain`), for LOOPERS.exe and SummerPocketsRB.exe, whose archives have no
                // picture with the parts of a dialog
        Sheet,  // a picture as large as the screen shows through the box; plain buttons. HarmoniaFHD.exe
        Bands,  // a part of a picture in the box; buttons go from one colour to another. planetarian_SnowGlobe.exe
        Stretched,  // pictures of whole boxes, whose middles are stretched; buttons are lines in lines. KOUSAI_TOSHI.exe
        Glass,  // box and buttons are cells of a white picture, coloured by the exe; a choice is a strip. LITBUS_WIN32.exe
    };
    struct Ink {
        uint32_t colour = 0xff000000;
        int style = 0;  // ItemSelect::Caption::style
        uint32_t back = 0xff000000;
    };
    Look look = Look::Cells;
    int framePicture = 0xfa30, buttonPicture = 0xfa30, listPicture = 0xfa23, listMask = 0xfa24;
    uint64_t listPictureName = 0;  // where the exe has its name, instead of the number
    std::array<int, kMostLanguages> textSize{32, 32, 32};       // by language
    std::array<int, kMostLanguages> letterSpacing{1, 0, 1};
    std::array<int, kMostLanguages> lineSpacing{16, 16, 16};
    int textWidth = 1200;          // +0xdf8: lines end here
    int listWidth = 1280;          // +0xdfc: of a choice
    int choiceHeight = 74;         // +0xe00
    int choiceTextSize = 32;       // +0xe04
    int choiceStep = 95;           // +0xe08
    int reach = 22;                // +0xe0c: how far the frame stands out at the sides
    int margin = 18;               // +0xe10: above and below the text
    int marginWithButtons = 24;    // +0xe14
    int gap = 22;                  // +0xe18: between text and buttons
    int buttonWidth = 200, buttonHeight = 70;  // +0xe1c, +0xe20
    int buttonStep = 240;          // +0xe24: from one to the next
    int buttonTextSize = 30;       // +0xe2c
    Ink text, button, choice{0xffffffff, 2, 0xff000000};
    int narrow = 800, medium = 0x492;  // a box narrower than these stands out further, twice ...
    int widening = 22;                 // ... or once so far on each side
    int choiceBottom = 0x28b;      // of the choices, with the option that has them at the bottom
    int textLower = 0;             // with buttons the text begins so much lower, and the box is meant to be so much higher
    std::array<int, 8> boxPictures{};  // Look::Stretched: box and shape, of a question and of a notice, brown and then blue
    uint32_t coolText = 0;         // the text's colour in a blue box (Dialog::cool())
    bool boxesMerged = false;      // all other boxes are always drawn into a picture first (planetarian_SnowGlobe.exe 0x1401c35b0: +0xc4c0)
    bool choicesMerged = true;     // choices are always drawn into a picture first: +0xa2fc is 2 (Kanon.exe 0x1401b8ca0, AIR.exe
                                   // 0x1401bd390); 1 in CARTAGRA.exe 0x14021a0c0, LUNARiA.exe 0x1401b5bd0
    bool choiceTouch = true;       // a choice reacts 154 pixels from its ends on (Kanon.exe 0x1401b73a0, AIR.exe 0x1401bbcf0)
    bool yesNoKeys = true;         // the keys Y and N answer a question (Kanon.exe 0x1401b43ab, LUNARiA.exe 0x1401b1478, AIR.exe
                                   // 0x1401b82d7; nothing of it in CARTAGRA.exe 0x1402146d0)
    bool slideMovesMouse = true;   // the mouse goes to the button while the box comes from the side (Kanon.exe 0x1401b3c00, CARTAGRA.exe
                                   // 0x1402146d0, AIR.exe 0x1401b7b00; not in LUNARiA.exe 0x1401b0f80)
    bool framesCount = true;       // ask() listens to `frames` (Kanon.exe 0x1401b6800, CARTAGRA.exe 0x140217040, AIR.exe 0x1401ba7a0);
                                   // else it is always 12 (LUNARiA.exe 0x1401b3750)
    bool buttonsLift = false;      // with buttons the box is 8 lower and 16 less high (CARTAGRA.exe 0x1402166a5, 0x14035dd59)
    bool shadow = false;           // a soft shadow lies under the box
    struct Plain {
        uint32_t box = 0, line = 0;            // `box` 0: framePicture, stretched to the box
        uint32_t button = 0, buttonLine = 0;
        uint32_t over = 0, overLine = 0;       // the button under the cursor
        int choiceRow = 0;                     // listPicture has two rows of this height, the choice and its glow; 0: frames, too
    } plain;
    bool gapAlways = false;        // a box without buttons stands as high as if the gap were there. LITBUS_WIN32.exe 0x49bfd0
    bool fadesAsPicture = true;    // while it comes and goes it is drawn as one picture; else each part by itself
    bool hasButtonKind = true;     // false: there is no kButton, it is a kMessage
    bool firstBySnap = false;      // a question's cursor begins on "no" if the pointer doesn't jump to buttons (0x49bc60)
    uint32_t noticeShade = 0;      // what kNoticeDark has behind it instead of the menus' shade
    bool early = false;            // it moves its cursor itself, without ItemSelect's ways. LITBUS_WIN32.exe 0x49a360 (dialog_early.cpp)
};
DialogRules dialogRulesFor(LucaGame game);

class Dialog : public Task {
public:
    enum class Which { Dialog, Dialog2, Dialog3 };

    // What the box is (+0x4218).
    enum Kind : int {
        kQuestion = 0,       // yes and no: answer 1 and 2, or 0 if it was cancelled
        kQuestion1 = 1,      // the same; an answer doesn't send the box away to a side (slideX, slideY)
        kMessage = 2,        // gone with the next key or click: answer 1, or 0 after the cancel key
        kMessage3 = 3,       // becomes kMessage
        kMessageAtOnce = 4,  // the same, there without a fade
        kNotice = 5,         // nothing the player can do: whoever opened it ends it
        kNoticeAtOnce = 6,   // the same without a fade; becomes kNotice
        kNoticeDark = 7,     // the same without a fade, and with the menus' shade instead of its own
        kList = 8,           // every line of the text is a choice: answer = its number from 1 on, 0 = cancelled
        kButton = 9,         // a message with one button: answer 1, or 0
    };
    // +0x4214: what is behind the box.
    enum Shade : int { kNoShade = 0, kOwnShade = 1, kMenuShade = 2 };

    Dialog(Engine& engine, Which which);
    ~Dialog() override;

    // ---- asking

    // Opens the box, or shows another text in the one that is open. `frames`: how long it fades in and out, below 0: 12.
    // `variable`: the script's variable that gets the answer, 0 = none; the text's tags then see the script's strings and
    // values. False: the text was empty, or it is still open and goes on without a fade.
    // Kanon.exe 0x1401b3710, CARTAGRA.exe 0x1402141f0, LUNARiA.exe 0x1401b0b00, AIR.exe 0x1401b7610.
    bool ask(int kind, const LanguageStrings& text, int frames = -1, int variable = 0);
    // The same, but a plain message gets a button. Kanon.exe 0x1401b36f0.
    bool askWithButton(int kind, const LanguageStrings& text, int frames = -1, int variable = 0) {
        return ask(kind == kMessage ? kButton : kind, text, frames, variable);
    }
    // Before ask(): the shade is there at once, in this colour (Style::pageShade, 0x141640724). Kanon.exe 0x140032880.
    void shadeAtOnce(uint32_t colour);
    // After ask(), of a question: one more button behind the others. Kanon.exe 0x1401b8730, CARTAGRA.exe 0x140219b80,
    // LUNARiA.exe 0x1401b56a0, AIR.exe 0x1401bce90.
    void addButton(const LanguageStrings& caption);
    // With the exe's own texts, read once.
    const LanguageStrings& fixedText(FixedText which);

    // It is on the screen (the question every task asks in its loop).
    bool open() const { return startedWithParents(); }

    // ---- what the asking tasks look at and set

    int answer = -1;             // +0x420c: -1 none yet, 0 cancelled, else the number of the button from 1 on
    int kind = kQuestion;        // +0x4218
    int shade = kOwnShade;       // +0x4214
    uint32_t shadeColour = 0;    // +0x4238
    double openedAt = 0.0;       // +0x4228: FrameClock::counter() of the last ask()
    int firstItem = -1;          // +0x4220: where the cursor stands at first; -1 = the first one. Goes back when it closes
    int closesAfter = -1;        // +0x4230: units after which it closes by itself, below 0: never
    bool leaving = false;        // +0x423f: it has been answered
    bool fadingOut = false;      // +0x4240
    bool staysAnswered = false;  // +0x4236: it stays on the screen when it has been answered, until its end()
    bool reserved4234 = false;   // +0x4234: other tasks set it, nobody reads it (exe); LITBUS_WIN32.exe +0x11d5: the keys of the jumps move the cursor
    bool rightClickCancels = true;  // +0x4235: goes back to true when it closes
    bool fromBelow = false;      // +0x423c: a question from a menu that is pulled up: it goes away downwards, also after a yes
    bool cancelAsked = false;    // +0x423d: closes it in the next frame as the cancel key does
    bool noCancelKey = false;    // +0x423e: the cancel key does nothing
    bool languageKey = false;    // +0x4241: the key for the next language works while it is open
    bool downCancels = false;    // +0x4242: the down key cancels, too
    bool silent = false;         // +0x4243: no sounds of its own
    // KOUSAI_TOSHI.exe +0xece0 and +0xece1: its box is blue, or brown, whatever is going on. They go back when it closes.
    bool alwaysCool = false, neverCool = false;
    bool changed = true;         // +0x4244: the box has to be drawn anew
    float slideX = 0.0f;         // +0x42e8: how far the box comes from the side, and where it goes when it is cancelled
    float slideY = 0.0f;         // +0x42ec
    AskedFader<int> shadeFade;   // +0x4258
    AskedFader<int> boxFade;     // +0x42f0
    ItemSelect list;             // +0x1e60: the buttons, or the choices
    int lower = 0;               // set after ask(): so much lower than the middle. LITBUS_WIN32.exe adds it to +0x1168 and +0x1184

    // ---- wanted by others
    // Of the buttons that addButton() adds: the width of one, and from one to the next (+0xe1c, +0xe24, set by the first part of
    // Kanon.exe 0x1402f9b20; CARTAGRA.exe +0xd94, +0xd9c). Exit makes them narrower for three buttons.
    int buttonWidth = 0;
    int buttonStep = 0;

    // ---- slots
    void beforeFibers() override;      // 1: 0x1401b3ae0
    void prepareDraw() override;       // 3: 0x1401b5910, C 0x140216200, U 0x1401b2950, A 0x1401b9830
    void init() override;              // 11: 0x1401b3690
    void main() override;              // 12: 0x1401b3c00, C 0x1402146d0, U 0x1401b0f80, A 0x1401b7b00
    void onStart() override;           // 14: 0x1401b39a0
    void draw(DrawStep step) override;  // 18: 0x1401b5540
    void onEnd() override;             // 25: 0x1401b6690
    void resetFields() override;       // 26: 0x1401b6740
    void onLanguageChange() override { changed = true; }  // 68: 0x1401b3bf0

private:
    enum class Ask { Opened, Changed, Reopened };  // what ask() has found: closed; open; open with another box, or on its way out
    enum class Turn;
    struct Box {
        int x = 0, y = 0, w = 0, h = 0;
        bool operator==(const Box&) const = default;
    };

    bool setUp(Ask how, int frames);              // 0x1401b6800
    void addButtons();                            // 0x1401b6a90
    int setText(const LanguageStrings& text);     // 0x1401b73a0
    int setChoices(const LanguageStrings& text);  // its part for kList
    void prepareTexts();                          // 0x1401b8ca0
    void dropTexts();                             // 0x1401b8ff0
    void dropBox();                               // 0x1401b9210
    ItemSelect::Caption captionOf(const LanguageStrings& text, int size, const DialogRules::Ink& ink) const;

    // Parts of main().
    Turn useInput();
    int yesOrNo() const;  // the button the key Y or N asks for, -1 = none
    bool wantsToCancel();
    void cancel();
    void close(int cursorMode);
    // LITBUS_WIN32.exe, 0x49a360.
    void mainEarly();
    bool frameEarly();                 // true: it closes now
    void pointerEarly(bool& tapped);
    bool wantsToCancelEarly() const;
    bool decidesEarly();               // the keys to decide, Y and N; true: they were pressed
    void moveByKeysEarly();
    void decideEarly(int number, int frames);
    void pointAt(int item);            // the cursor goes there, with its sound
    int pointed(bool mouse) const;     // the button or choice under the finger or the mouse, -1 = none; the text is the one behind the last
    int itemCount() const { return list.pages.empty() ? 0 : list.pages.back()->count; }
    int glowEarly();
    void answered(int number);
    void resetOptions();
    bool slidesWithMouse();
    void placeList();

    Text& text() { return texts_[static_cast<int>(engine_.language)]; }
    ItemSelect::Page* lastPage() { return list.pages.empty() ? nullptr : list.pages.back().get(); }
    ItemSelect::Box choicesBox();
    // The box is drawn as one picture even when it stands still.
    void drawGlassFrame(const Box& inside, int alpha);
    void drawGlassButton(ItemSelect::Item& item, int alpha);
    void drawGlassChoice(ItemSelect::Item& item, int alpha);
    void drawCut(int radius, const Box& box, int fromX, int fromY, int alpha);
    void drawSheetFrame(const Box& box, int alpha, bool mask);
    void drawBandsFrame(const Box& box, int alpha, bool mask);
    void drawStretchedFrame(const Box& inside, int alpha, bool mask);
    void drawStretched(Image& picture, const Box& box, int alpha, const std::array<int, 6>& columns, const std::array<int, 6>& rows);
    void drawSheetButton(ItemSelect::Item& item, int alpha, int glow);
    void drawBandsButton(ItemSelect::Item& item, int alpha, int glow);
    void drawRingsButton(ItemSelect::Item& item, int alpha, int glow);
    void drawNewChoice(ItemSelect::Item& item, int alpha, int glow, bool mask);
    bool newLook() const {
        return rules_.look == DialogRules::Look::Sheet || rules_.look == DialogRules::Look::Bands || rules_.look == DialogRules::Look::Stretched;
    }
    bool cool() const;
    bool alwaysMerged() const { return kind == kList ? rules_.choicesMerged : rules_.boxesMerged; }
    Box boxNow();
    Box framed(Box box) const;  // where its frame stands

    void drawBox(int alpha);                                 // 0x1401b6420
    void drawFrame(const Box& inside, int alpha, bool mask);  // 0x1402fa320
    void drawBackground(const Box& box, int alpha);
    void drawShadow(int alpha);
    void drawButton(ItemSelect::Item& item, ItemSelect::Cursor& cursor);      // 0x1402fa3c0
    void drawChoice(ItemSelect::Item& item, ItemSelect::Cursor& cursor);      // 0x1402fa540
    void drawChoiceMask(ItemSelect::Item& item, ItemSelect::Cursor& cursor);  // 0x1402fab50
    int choiceWidth(ItemSelect::Page& page);
    void drawChoiceRow(Image& picture, int left, int y, int wide, int row, int alpha);
    void drawChoiceOfRows(const ItemSelect::Item& item, int row, int alpha);

    Engine& engine_;
    Which which_;
    DialogRules rules_;
    LanguageTexts texts_;          // +0xe40
    int margin_ = 0;               // +0xe38
    int textWidth_ = 0;            // +0xe3c
    int middleX_ = 0, middleY_ = 0;  // +0xe30, +0xe34
    int frames_ = 12;              // +0x4208
    int variable_ = 0;             // +0x4210
    int shownKind_ = kQuestion;    // +0x421c: what the texts were made for
    int listWidth_ = 0, listStep_ = 0;  // +0x4248, +0x424c
    int boxX_ = 0, boxY_ = 0;      // +0xa304, +0xa308
    Box drawn_;                    // the box in the renders; the exe has one for all three objects (0x140573f80)
    bool itemsNew_ = false;        // +0xa301: they don't know how to draw themselves yet
    bool placed_ = false;          // main()'s: the cursor has been put where it begins
    bool replacing_ = false;       // ask() closes it only to open it anew: no onEnd()
    struct Early {
        struct Area { float x = 0, y = 0, w = 0, h = 0; };
        std::array<Area, 16> areas;  // +0x1250: as they were drawn last
        int cursor = 0;              // +0x11a0
        int left = 0;                // +0x1158: frames it still flashes
        bool fingerOn = false;       // +0x11d4
        double pulse = 0.0;          // +0x11a8: when the light began to pulse
    } early_;
    RenderPicture merged_;         // +0x43b8: the box as it was drawn last, for fading as one picture
    RenderPicture contents_;       // +0x6350: the same before
    RenderPicture mask_;           // +0x82e8: its shape in white
    bool intoPicture_ = false;     // CARTAGRA.exe 0x140661ef4: what is drawn now goes into a render
    std::unique_ptr<Image> frame_, buttons_, choices_, choicesMask_;
    std::array<std::unique_ptr<Image>, 8> boxes_;  // DialogRules::boxPictures
    std::array<std::optional<LanguageStrings>, static_cast<size_t>(FixedText::Count)> fixed_;
};

}  // namespace nyan::luca

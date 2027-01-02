#pragma once

// The choice of a chapter in planetarian_SnowGlobe.exe and KOUSAI_TOSHI.exe (class task::cChapterSelect in both): the way to
// the chapter is LUNARiA.exe's, the pages are their own.

#include <array>
#include <string>

#include "nyan/luca/tasks/chapter_select.hpp"

namespace nyan::luca {

// planetarian_SnowGlobe.exe 0x140307600 to 0x140309bf0: nine rows of text on one page. There are two lists of them, a narrow one and a
// wide one for English and French; both run, and the one that isn't seen follows the other.
class ChapterSelectPlanet : public ChapterSelect {
public:
    explicit ChapterSelectPlanet(Engine& engine);

    void main() override;                      // 12, 0x1403077a0
    void beforeFibers() override;              // 1, 0x1403076f0
    void onStart() override;
    void draw(DrawStep step) override;         // 18, 0x140309870
    void frameStartSecond() override;          // 22, 0x140307600
    void onBackToTitle() override;             // 67, 0x1403099a0
    void listFiles(FileList& files) override;
    int total(int) override { return 1; }
    int unseen(int) override { return 1; }

private:
    void readChapters() override;              // 0x14001efe0
    int currentChapter() override;
    ItemSelect& currentList() override { return wideNow() ? wide_ : list_; }
    LanguageStrings questionFor(int chapter) override;
    std::string newGameScript() override { return chapters_.front().script; }
    void startNewGame(int chapter) override;

    bool wideNow() const;
    void addRows(ItemSelect& list, int itemWidth, int x);
    void drawRow(ItemSelect& list, ItemSelect::Item& item, ItemSelect::Cursor& cursor);  // 0x140309bf0
    void openList(ItemSelect& list, ItemSelect::Where& kept);
    bool inMainStory() const;                  // by the name of the scenario's script
    void followCurrent();
    void leavePage(bool slides);

    ItemSelect wide_;                          // +0x4e80; list_ is +0x21f0
    PicturePointer<Image> rowsPlate_;          // +0x7c60: behind the rows
    ItemSelect::Where keptNarrow_, keptWide_;  // +0x7d74, +0x7d88: where the cursor was when the page was closed
};

// KOUSAI_TOSHI.exe 0x14034aaa0 to 0x14034dde0: the scenes of nine chapters in three columns on up to three pages.
class ChapterSelectKousai : public ChapterSelect {
public:
    explicit ChapterSelectKousai(Engine& engine);

    void main() override;                      // 13, 0x14034ab20
    void beforeFibers() override;              // 1, 0x14034aac0
    void onStart() override;                   // 15, 0x14034aaa0
    void draw(DrawStep step) override;         // 18, 0x14034d730
    void onBackToTitle() override;             // 67, 0x14034d790
    void listFiles(FileList& files) override;
    int total(int) override { return 1; }
    int unseen(int) override { return 1; }

private:
    static constexpr int kChapters = 9;

    void readChapters() override;              // 0x14001ef10
    int currentChapter() override;
    LanguageStrings questionFor(int chapter) override;
    void fadeOut(int chapter) override;

    void openSheets();
    void addScenes();
    void addArrows();
    void drawScene(ItemSelect::Item& item, ItemSelect::Cursor& cursor);  // 0x14034d160
    void showChapter(int chapter);             // below 0: none
    void showCurrentScene();
    void leavePage(bool slides);

    PicturePointer<Image> sheet_;              // +0x3e20
    PicturePointer<Image> column_;             // +0x3f38: behind the column of the cursor
    std::array<PicturePointer<ImageRef>, kChapters> names_;  // +0x43d0: what is seen of the cursor's chapter
};

}  // namespace nyan::luca

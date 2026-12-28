#pragma once

// SummerPocketsRB.exe's page of records (class task::cRecordList), opened from the system menu and from the title's second page. Its
// code can't be read.
//   Data: its pictures (the background with the panel, a dim and a bright row, dim and bright digits) and the records' names.
//   guess: where the rows stand, ten to a page; that a record not yet won keeps its name to itself; the share of all in the page's head,
//          which an older picture of the page has there; the title's letters, as the options have theirs.

#include <array>

#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/summer_names.hpp"
#include "nyan/luca/tasks/extra_base.hpp"

namespace nyan::luca {

class Engine;

class RecordList : public ExtraBase {
public:
    explicit RecordList(Engine& engine);

    void main() override;
    void onStart() override;
    void draw(DrawStep step) override;
    void listFiles(FileList& files) override;
    int total(int) override { return SummerNames::kRecords; }
    int unseen(int) override { return SummerNames::kRecords - won_; }

    static constexpr int kRows = 10;
    // The share that is won, in whole hundredths: all of them only with the last one.
    static int percent(int won, int all) { return all > 0 ? won * 100 / all : 0; }

private:
    void openPictures();
    void addRecords();
    void drawRecord(const ItemSelect::Item& item);
    bool closeAsked();

    Engine& engine_;
    SummerNames names_;
    ImageList pictures_;
    std::array<PicturePointer<Image>, 2> rows_, digits_;  // dim, bright
    ItemSelect list_;
    GuideButtons hints_;
    bool shown_ = false;
    int won_ = 0;
};

}  // namespace nyan::luca

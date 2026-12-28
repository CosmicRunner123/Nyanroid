#pragma once

// The title of LITBUS_WIN32.exe (task::cTitleMenu, vtable 0x79fdbc, object 0xf72150): one of three looks, by how much the player
// has read. Its own class, for it shares little with the later exes' (title_menu.hpp) but its place among the tasks.

#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

class EarlyTitleMenu : public TitleMenu {
public:
    explicit EarlyTitleMenu(Engine& engine) : TitleMenu(engine) {}

    void forgetPlace() override {}
    void playMusic() override {}
    void playTrack(int, int = 0) override {}
    void keepPicture() override {}
    void retakePicture(bool) override {}

    void init() override;               // 9, 0x53b750
    void main() override;               // 10, 0x53bdc0
    void onStart() override;            // 12, 0x53bce0
    void beforeFibers() override {}
    void prepareDraw() override {}
    void draw(DrawStep) override {}
    void onEnd() override {}
    void listFiles(FileList&) override {}
    void onLanguageChange() override {}
    void onBackToTitle() override {}
    void queueFiles() override { Task::queueFiles(); }
    void requestFiles() override { Task::requestFiles(); }
    void writeSave(Bytes&) override {}
    void readSave(ByteReader&) override {}
};

}  // namespace nyan::luca

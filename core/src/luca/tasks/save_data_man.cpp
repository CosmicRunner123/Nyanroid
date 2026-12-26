#include "nyan/luca/tasks/save_data_man.hpp"

#include <algorithm>
#include <cstring>

#include "nyan/common/file_source.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/save_stream.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

// task::cSaveDataMan. tasks-saves.md has the table of its functions. What is not here:
//   TODO Kanon.exe 0x1402f8010 and 0x1402f6b50 (CARTAGRA.exe 0x14035b530, 0x1403594b0): the chapter and the text a save's
//        .info shows. Both need the text class to lay a string out and read it back; until then the pages are empty.
//   TODO Kanon.exe 0x1401e25c0: the save into place 202 when the graphics card is lost.
//   TODO Kanon.exe 0x1401e5360, 0x1401e54f0: the system data and number 255 get a picture file, one of the game's own
//        small pictures. Here they have none (a save without one counts all the same, SaveRules).
//   TODO in 0x1401e28c0: the last call, slot 9 of the object at +0xc99d0, which has not been read.

namespace nyan::luca {

namespace {

constexpr int kShade = 210;              // in Kanon.exe 0x1401e28c0: 0x1405221d4 = 0xd2
constexpr double kQuickNoticeMs = 300.0;  // Kanon.exe 0x1404a5628
constexpr double kSavingNoticeMs = 500.0;  // Kanon.exe 0x1404a5638
constexpr int kBlack = 65001;            // in Kanon.exe 0x1401e1fb0: 0xfde9

// A save's picture as the loader reads it: the bytes of its file.
class PictureFile final : public RandomAccessFile {
public:
    explicit PictureFile(Bytes data) : data_(std::move(data)) {}
    uint64_t size() const override { return data_.size(); }
    void readAt(uint64_t offset, void* dst, size_t length) const override {
        if (offset > data_.size() || length > data_.size() - offset) fail("A save's picture ends too early");
        if (length != 0) std::memcpy(dst, data_.data() + offset, length);
    }

private:
    Bytes data_;
};

}  // namespace

SaveDataManRules saveDataManRulesFor(LucaGame game) {
    switch (game) {
        case LucaGame::Kanon: return {0x1404981a0, 0x14048f370, 0x14048f330};
        // TODO CARTAGRA.exe 0x140248200, LUNARiA.exe 0x1401e0900, AIR.exe 0x1401e8d00: where the names of the system data are
        // has not been read there.
        case LucaGame::Cartagra: return {0x1405082c8, 0, 0};
        case LucaGame::Lunaria: return {0x140493ae8, 0, 0};
        case LucaGame::Air: return {0x1404905b0, 0, 0};
        // Data: the only string at this place of SummerPocketsRB.exe's plain data, and what its save's .info carries.
        case LucaGame::SummerPocketsRB: return {0x1406f3cd0, 0, 0};
        // TODO LOOPERS.exe: the title's place is not known (no save of it at hand to tell it by).
        case LucaGame::Loopers:
        case LucaGame::Unknown: break;
    }
    return {};
}

SaveDataMan::SaveDataMan(Engine& engine) : Task(*engine.tasks), engine_(engine) {
    const SaveDataManRules places = saveDataManRulesFor(engine.game);
    std::string title;
    const bool known = engine.exe && identifyExe(*engine.exe).knownBuild;
    if (known && places.title != 0) title = engine.exe->string(places.title);
    rules_ = saveRulesFor(engine.game, std::move(title));
    // Kanon.exe 0x1402b46c0: the exe's own file version, 0x1416401a8.
    if (engine.exe) version_ = engine.exe->version().fileText();
    saves_.reserve(kPlaces);
    for (int i = 0; i < kPlaces; ++i) saves_.emplace_back(i);
    contents_.resize(kPlaces);
}

SaveFile& SaveDataMan::save(int number) {
    if (number < 0 || number >= kPlaces) fail("Luca System: there is no save " + std::to_string(number));
    return saves_[static_cast<size_t>(number)];
}

// ---- the infos ------------------------------------------------------------------------------------------------------

// Kanon.exe 0x1401e4130 (0x1401e4080 is this with `now` under the lock).
bool SaveDataMan::askInfo(int number, bool now) {
    if (number < 0 || number >= kPlaces) return false;
    const SaveState state = saves_[static_cast<size_t>(number)].state();
    if (!now) {
        if (state != SaveState::Unread) return false;
        if (std::find(second_.begin(), second_.end(), number) != second_.end()) return false;
        second_.push_back(number);
        return true;
    }
    if (state != SaveState::Unread) {
        // It has been read: its picture's file is asked for (0x1400cdae0, 0x1400d16b0).
        const int id = GameFiles::kFirstSavePicture + number;
        if (!engine_.loader->pictureLoaded(id)) engine_.loader->requestPicture(id);
        return false;
    }
    if (std::find(first_.begin(), first_.end(), number) != first_.end()) return false;
    first_.push_back(number);
    return true;
}

// Kanon.exe 0x1401e4310.
void SaveDataMan::readInfo(int number) {
    SaveFile& file = save(number);
    file = SaveFile(number);  // state -1
    file.readInfo(engine_.saves(), rules_, SaveDate::now().year);
    setPictureFile(number);
}

// Kanon.exe 0x1401e4e20.
int SaveDataMan::newest(int last) { return newestSave(saves_, last); }

// Kanon.exe 0x1401e3f10, 0x1401e3fd0: the thread is put to sleep and woken. Here the queues wait.
void SaveDataMan::holdJobs() { jobsRun_ = false; }
void SaveDataMan::releaseJobs() { jobsRun_ = true; }

// The loader finds a save's picture by its number; the file is the save folder's (Kanon.exe 0x1402b6a40).
void SaveDataMan::setPictureFile(int number) {
    if (number < 0 || number >= engine_.files->rules().savePictures) return;
    Bytes picture;
    if (saves_[static_cast<size_t>(number)].state() != SaveState::Missing) picture = engine_.saves().read(savePictureName(number));
    engine_.files->setSavePicture(number, picture.empty() ? nullptr : std::make_shared<PictureFile>(std::move(picture)));
}

// One turn of Kanon.exe 0x1401e45e0 for one place: the info is read; the picture of a save that is there, valid or broken, is
// asked for.
void SaveDataMan::workOff(int number) {
    makePicture();
    SaveFile& file = saves_[static_cast<size_t>(number)];
    file.readInfo(engine_.saves(), rules_, SaveDate::now().year);  // 0x140289c30
    setPictureFile(number);
    if (file.state() == SaveState::Valid || file.state() == SaveState::Broken) {
        const int id = GameFiles::kFirstSavePicture + number;
        if (number < engine_.files->rules().savePictures && !engine_.loader->pictureLoaded(id)) engine_.loader->requestPicture(id);  // 0x1400d17b0
    }
}

// Kanon.exe 0x1401e45e0, the thread's loop: the picture is made small as soon as a frame is kept; the places wanted now come
// before the others.
// fitted: how much is done in a frame. The thread reads as fast as the disk lets it; here all that are wanted now, and four
// of the others.
void SaveDataMan::workOffQueues() {
    makePicture();
    if (!jobsRun_) return;
    while (!first_.empty()) {
        const int number = first_.front();
        first_.pop_front();
        workOff(number);
    }
    for (int i = 0; i < 4 && !second_.empty(); ++i) {
        const int number = second_.front();
        second_.pop_front();
        workOff(number);
    }
}

void SaveDataMan::beforeFibers() {
    if (initDone_) workOffQueues();
}

// ---- INIT -----------------------------------------------------------------------------------------------------------

// Kanon.exe 0x1401e1ba0. Not here: the room the renderer gets for the saves' pictures (+0x14da38 on).
void SaveDataMan::init() {
    newestFound = {newest(save_number::kQuick), newest(save_number::kLastSlot)};
    askInfo(save_number::kEmergency, true);
    askInfo(save_number::kQuick, true);
    holdJobs();
    for (int i = 1; i < kPlaces; ++i) askInfo(i, true);
    // The thread starts and reads them all; INIT waits for that.
    jobsRun_ = true;
    initDone_ = true;
    while (!first_.empty()) {
        workOffQueues();
        if (!first_.empty()) Fiber::yield();
    }
    newestFound = {newest(save_number::kQuick), newest(save_number::kLastSlot)};
}

// ---- the picture ----------------------------------------------------------------------------------------------------

// Kanon.exe 0x1401e43d0. The exe takes the frame on show (0x140273af0), or draws the steps 1 to 5 anew into a target of its
// own and takes that. Here both are the picture the main loop makes of the scene with its message window, which is those
// steps.
// guess: that the frame on show holds nothing more than these steps when the callers ask for it (SystemMenu before it opens,
// the quick save).
bool SaveDataMan::keepScreen(bool redraw) {
    if (redraw ? screenCount_ >= 1 : screenCount_ != 0) return false;
    App& app = engine_.app();
    for (;;) {
        app.captureAsked = 2;
        Fiber::yield();
        if (!app.sceneCapture.filled()) continue;
        const std::vector<uint8_t> pixels = engine_.host->readTarget(app.sceneCapture.target().id);
        const int width = app.sceneCapture.width(), height = app.sceneCapture.height();
        if (pixels.size() < static_cast<size_t>(width) * static_cast<size_t>(height) * 4) continue;
        frame_.width = width;
        frame_.height = height;
        frame_.channels = 3;
        frame_.pixels.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 3);
        for (size_t i = 0, n = static_cast<size_t>(width) * static_cast<size_t>(height); i < n; ++i) {
            frame_.pixels[i * 3] = pixels[i * 4];
            frame_.pixels[i * 3 + 1] = pixels[i * 4 + 1];
            frame_.pixels[i * 3 + 2] = pixels[i * 4 + 2];
        }
        break;
    }
    screenCount_ = 1;  // 0x140060960
    return true;
}

// In Kanon.exe 0x14031ac00, and what slot 26 does.
void SaveDataMan::forgetScreen() {
    keptForSave_ = false;
    screenCount_ = 0;
    frame_ = {};
}

// Kanon.exe 0x1401e4a50: the frame that is kept becomes the save's picture, in the size of the game's definitions
// (0x141640700, 0x141640704), and the mark says so.
void SaveDataMan::makePicture() {
    if (screenCount_ < 1) return;
    if (!frame_.empty()) picture_ = scaleThumbnail(frame_, engine_.style->thumbnailWidth, engine_.style->thumbnailHeight);  // 0x14025dbe0
    screenCount_ = -1;
}

// ---- saving ---------------------------------------------------------------------------------------------------------

std::string SaveDataMan::nameOf(uint64_t address, const char* english, size_t language) const {
    if (language == 0 && address != 0 && engine_.exe && identifyExe(*engine_.exe).knownBuild) return engine_.exe->string(address);
    return english;
}

// The content of a slot, in Kanon.exe 0x1401e32f0 (CARTAGRA.exe 0x140248200): the version where the game has one, the state,
// the undo steps, the history, and what every task adds (slot 51).
Bytes SaveDataMan::slotContent(std::array<SaveInfo::Page, SaveInfo::kLanguages>& pages) {
    Script& script = engine_.script();
    Context& main = script.context();
    // TODO 0x1402f8010(main, language) for the chapters, 0x1402f6b50(main, language) for the texts: see the top of the file.
    pages = {};
    SaveWriter out;
    const SlotFormat format = slotFormatFor(engine_.game);
    if (format.version) out.string(version_);
    // What the look back takes away is put back afterwards: 0x140b9f698, 0x1414d42a0, 0x1414db440.
    const int count = script.history.count, place = script.history.place;
    const int32_t sinceUndo = main.historySinceUndo;
    if (!script.stateReady) {
        if (main.shown.what != 0) {
            SavedState::write(engine_, main, out, SavedState::Tasks::With);
        } else {
            // Nothing of this message is on show yet: the state before it is saved, and it leaves the history.
            script.takeHistory(1);
            SavedState::write(engine_, script.toSave, out, SavedState::Tasks::With);
            // TODO 0x1402f6b50(toSave, language): the texts are made again from this state.
        }
    } else {
        SavedState::write(engine_, script.toSave, out, SavedState::Tasks::With);
    }
    script.writeUndo(out);
    script.writeHistory(out);
    script.history.count = count;
    script.history.place = place;
    main.historySinceUndo = sinceUndo;
    Bytes own;
    engine_.tasks->forEach([&](Task& task) { task.writeSave(own); });
    out.bytes(own);
    return out.data();
}

// Kanon.exe 0x1401e32f0. The exe hands the files to worker threads (0x1401e5480 a slot, 0x1401e5360 the system data,
// 0x1401e54f0 number 255) and gives its fiber's turn away until they are done; here they are written at once, so it never
// asks to be called again.
bool SaveDataMan::saveStep(int number, bool newPicture) {
    SaveStorage& storage = engine_.saves();
    if (number == save_number::kVoiceCollection) {
        // 0x14017b6d0 fills it. TODO: the voice collection's own data is another class's (0x14109e190); nothing of the six
        // games starts this mode, the file stays empty of content.
        std::array<SaveInfo::Page, SaveInfo::kLanguages> pages;
        for (size_t i = 0; i < pages.size(); ++i) pages[i].chapter = nameOf(saveDataManRulesFor(engine_.game).voiceName, "Voice Collection Data", i);
        voiceSave_.write(storage, rules_, pages, {}, {}, false);
        return false;
    }
    if (number >= 0) {
        if (number >= kPlaces) return false;
        std::array<SaveInfo::Page, SaveInfo::kLanguages> pages;
        const Bytes content = slotContent(pages);
        makePicture();
        const Bytes picture = picture_.empty() ? Bytes() : writeThumbnail(picture_);
        saves_[static_cast<size_t>(number)].write(storage, rules_, pages, content, picture, true);  // 0x140289ce0 with 1
    }

    // The system data goes with every save.
    {
        Bytes content = engine_.app().systemDataBytes();  // 0x14015aa80
        std::array<SaveInfo::Page, SaveInfo::kLanguages> pages;
        for (size_t i = 0; i < pages.size(); ++i) pages[i].chapter = nameOf(saveDataManRulesFor(engine_.game).systemName, "System Data", i);
        // The exe has read its info at the start (0x140289c30); a broken one is deleted first (0x14028baa0).
        if (systemSave_.state() == SaveState::Unread) systemSave_.readInfo(storage, rules_, SaveDate::now().year);
        if (systemSave_.state() == SaveState::Broken) systemSave_.remove(storage);
        systemSave_.write(storage, rules_, pages, content, {}, false);
        systemCopy_ = std::move(content);  // +0xc9998
    }

    if (number >= 0 && number != save_number::kEmergency) {
        // The picture's file is another now, and the info is read again.
        const int id = GameFiles::kFirstSavePicture + number;
        engine_.loader->forget(FileKind::Images, id);  // 0x1400cf290
        contents_[static_cast<size_t>(number)].clear();
        saves_[static_cast<size_t>(number)] = SaveFile(number);
        saves_[static_cast<size_t>(number)].readInfo(storage, rules_, SaveDate::now().year);  // 0x1402884e0
        setPictureFile(number);
        if (newPicture && number < engine_.files->rules().savePictures && !engine_.loader->pictureLoaded(id)) engine_.loader->requestPicture(id);
    }
    return false;
}

void SaveDataMan::startSave(int number, int mode) {
    chosen = number;
    startWithMode(mode);
}

// Kanon.exe 0x1401e1f20.
void SaveDataMan::quickSave() {
    if (engine_.script().variable(kVarNoQuickSave) == 0) {
        setMode(kQuickSave);
        chosen = save_number::kQuick;
        keptForSave_ = keepScreen(false);
        start();
        return;
    }
    Dialog& dialog = engine_.dialog();
    dialog.ask(Dialog::kButton, dialog.fixedText(FixedText::QuickSaveForbidden), -1, 0);
    dialog.shade = 2;  // 0x1410bac04
}

// Kanon.exe 0x1401e2550.
void SaveDataMan::saveVoiceCollection() {
    while (startedWithParents()) Fiber::yield();
    setMode(kVoiceCollection);
    start();
}

// Kanon.exe 0x1401e2450.
void SaveDataMan::writeSystemData(bool waitFirst) {
    if (waitFirst) Fiber::yield();
    while (saveStep(-1, true)) Fiber::yield();
}

// Kanon.exe 0x1401e4fa0.
void SaveDataMan::keepSystemData() { systemCopy_ = engine_.app().systemDataBytes(); }

// Kanon.exe 0x1401e5010: both without their first block, which is a length and that many bytes.
bool SaveDataMan::systemDataChanged() { return !SystemData::same(engine_.app().systemDataBytes(), systemCopy_); }

// Slot 12, Kanon.exe 0x1401e28c0.
void SaveDataMan::main() {
    const auto waitForPicture = [this](int number) {
        // Until the kept frame has become the picture, and the place's info is read.
        for (bool first = true;; first = false) {
            if (!first) Fiber::yield();
            makePicture();
            if (screenCount_ > 0) continue;
            if (save(number).state() == SaveState::Unread) {
                workOff(number);
                continue;
            }
            break;
        }
    };
    const auto dropPicture = [this](int number) {
        const int id = GameFiles::kFirstSavePicture + number;
        engine_.loader->forget(FileKind::Images, id);  // 0x1400cd5c0, 0x1400cf290
        // TODO 0x1402a1120: the renderer's picture of it is let go if nobody shows it. The texture store does that when the
        // file is forgotten (TextureStore, 0x1402a0be0 on); not checked that it is the same moment.
    };

    if (mode() == kSavePlace) {
        Fiber::yield();
        waitForPicture(chosen);
        dropPicture(chosen);
        releaseJobs();
        while (saveStep(chosen, true)) Fiber::yield();
        engine_.clock->countNextAsOne();  // 0x14170b100
        engine_.script().openingFade = (engine_.script().openingFade & ~0xff) | 1;  // 0x1414dffc0
    }
    if (mode() == kQuickSave) {
        holdsLoader = true;
        Fiber::yield();
        holdJobs();
        engine_.app().menuShade().put(kShade);
        Dialog& dialog = engine_.dialog();
        dialog.ask(Dialog::kNoticeDark, dialog.fixedText(FixedText::QuickSaving), -1, 0);
        quickSaveBegan_ = engine_.clock->time().milliseconds();
        // (The exe goes on yielding while the notice is in its first state, 0x1410bad10 == 1: it has no fade, that is a frame.)
        Fiber::yield();
        waitForPicture(save_number::kQuick);
        releaseJobs();
        if (engine_.loader->pictureLoaded(GameFiles::kFirstSavePicture + save_number::kQuick)) dropPicture(save_number::kQuick);
        while (saveStep(save_number::kQuick, true)) Fiber::yield();
        engine_.saveLoad().quickSaved(newest(save_number::kQuick), newest(save_number::kLastSlot), quickLoad() != 0);
        engine_.app().buildSettings(false);  // 0x1402cead0(0)
        engine_.clock->countNextAsOne();
        while (engine_.clock->time().milliseconds() - quickSaveBegan_ < kQuickNoticeMs) Fiber::yield();
        dialog.end();
        engine_.app().menuShade().fall(-1);
        holdsLoader = false;
        engine_.script().openingFade = (engine_.script().openingFade & ~0xff) | 1;
    }
    if (mode() == kVoiceCollection) {
        Dialog& dialog = engine_.dialog();
        dialog.ask(Dialog::kNoticeAtOnce, dialog.fixedText(FixedText::Saving), -1, 0);
        Fiber::yield();
        const double began = engine_.clock->time().milliseconds();
        while (saveStep(save_number::kVoiceCollection, true)) Fiber::yield();
        while (engine_.clock->time().milliseconds() - began < kSavingNoticeMs) Fiber::yield();
        dialog.end();
    }
}

// Slot 26, Kanon.exe 0x1401e32a0: a frame the quick save took itself is let go.
void SaveDataMan::resetFields() {
    if (keptForSave_) forgetScreen();
}

// ---- loading --------------------------------------------------------------------------------------------------------

// Kanon.exe 0x14028b430.
bool SaveDataMan::readContent(int number) {
    std::optional<Bytes> content = save(number).load(engine_.saves());
    if (!content) return false;
    contents_[static_cast<size_t>(number)] = std::move(*content);
    return true;
}

const Bytes& SaveDataMan::content(int number) {
    save(number);
    return contents_[static_cast<size_t>(number)];
}

void SaveDataMan::dropContent(int number) {
    save(number);
    contents_[static_cast<size_t>(number)].clear();
}

// Kanon.exe 0x14028ba00.
bool SaveDataMan::deleteSave(int number) {
    SaveFile& file = save(number);
    file.remove(engine_.saves());
    contents_[static_cast<size_t>(number)].clear();
    setPictureFile(number);
    engine_.loader->forget(FileKind::Images, GameFiles::kFirstSavePicture + number);
    return file.state() == SaveState::Missing;
}

// In Kanon.exe 0x1401cc290.
void SaveDataMan::setBroken(int number) { save(number).markBroken(); }

// Kanon.exe 0x1401e1fb0 (CARTAGRA.exe 0x140246de0 reads the version first).
bool SaveDataMan::load(int number) {
    Bytes& content = contents_.at(static_cast<size_t>(number));
    if (content.empty()) return false;
    Script& script = engine_.script();
    SoundPlayer& sound = *engine_.sound;
    if (sound.music().busy()) sound.music().fadeOut(16);  // 0x140f443c4, 0x140155a30
    engine_.messageWin().end();
    script.rewindRequest = 0;  // 0x1414dffd0. TODO 0x1414dffd4 = 0, its step: the field is not in Script.
    if (script.startedWithParents()) engine_.tasks->backToTitle();  // 0x14015eea0
    engine_.tasks->endAll();                                         // 0x14015e670
    TitleMenu& title = engine_.titleMenu();
    title.step = 0;
    title.end();
    title.chosen = &script;
    for (int i = 0; i < SoundPlayer::kEffects; ++i) sound.effect(i).stop(0);  // 0x1401558a0
    engine_.clock->time().sleep(16);
    script.forgetWaysBack();

    SaveReader in(content);
    const SlotFormat format = slotFormatFor(engine_.game);
    if (format.version) in.string();
    SavedState::read(engine_, script.context(), in, SavedState::Read::Full, true);  // 0x140186480(ctx, view, 1, 1)
    script.readUndo(in);
    script.readHistory(in);
    {
        ByteReader rest(in.rest());
        engine_.tasks->forEach([&](Task& task) { task.readSave(rest); });  // slot 52
    }
    content.clear();

    // TODO 0x140633c9c = 3, the loader's count of resets: not in Loader.
    engine_.loader->finish();  // 0x1400d50a0, in a loop that gives no frame away
    Screen& screen = engine_.screen();
    for (int group = 0; group < 8; ++group) screen.initPicture(group, -1);  // 0x1401f0770
    for (int i = 0; i < 32; ++i) {
        Layer& layer = screen.layer(i);
        const uint8_t stop = layer.asked.stop;
        if (layer.anythingAsked()) layer.clearAsked();
        layer.asked.stop = stop;
        layer.asked.init = true;
        layer.asked.x = layer.asked.y = kUnset;
    }
    screen.showPicture(kBlack, 0);     // 0x1401edcf0
    script.startAt(-1, 0, false);      // 0x1401f7410(script, -1, 0, 1)
    engine_.messageWin().start();
    script.marks.autoMode = 0;         // 0x140583b08
    script.noteInput();                // 0x140f396a0
    return true;
}

}  // namespace nyan::luca

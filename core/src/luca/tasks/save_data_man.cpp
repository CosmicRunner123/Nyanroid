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
#include "nyan/luca/save_text.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

// task::cSaveDataMan. tasks-saves.md has the table of its functions. Not here: MAIN's last call (0x1401e28c0), which lets the
// render target at +0xc99d0 go that the frame is made small in (cRender's slot 9, 0x140288100); the port has none.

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
    const auto here = [](uint64_t place) { return ExeImage::kHere | place; };
    switch (game) {
        // The titles of the three games' saves: HarmoniaFHD.exe 0x1402d6660, planetarian_SnowGlobe.exe 0x1402fc970 (one for all
        // languages), KOUSAI_TOSHI.exe 0x140333710; the names in 0x1401dcdb0, 0x1401f01f0, 0x14021d450.
        case LucaGame::Harmonia:
            return {here(0x14047f9c8), here(0x1404784a0), here(0x140478460), here(0x140478450), here(0x140478440)};
        case LucaGame::SnowGlobe:
            return {here(0x1404a4c28), here(0x14049b818), here(0x14049b7d8), here(0x14049b7c8), here(0x14049b7b8)};
        case LucaGame::Kanon: return {0x1404981a0, 0x14048f370, 0x14048f330, 0x14048f320, 0x14048f310};
        // The names in CARTAGRA.exe 0x140248200, LUNARiA.exe 0x1401e0900, AIR.exe 0x1401e8d00; the pictures in 0x14024ab90,
        // 0x1401e2870 and 0x1401e2a00, 0x1401eb610 and 0x1401eb7a0.
        case LucaGame::KousaiToshi: return {here(0x140504900), here(0x1404fb760), 0, here(0x1404fb740), 0};
        case LucaGame::Cartagra: return {0x1405082c8, 0x1404ff2f0, 0, 0x1404ff308, 0, true};
        case LucaGame::Lunaria: return {0x140493ae8, 0x14048c3d0, 0x14048c390, 0x14048c380, 0x14048c370};
        case LucaGame::Air: return {0x1404905b0, 0x1404876f0, 0x1404876b0, 0x1404876a0, 0x140487690};
        // Data: the only string at this place of SummerPocketsRB.exe's plain data, and what its save's .info carries.
        case LucaGame::SummerPocketsRB: return {0x1406f3cd0};
        // TODO LOOPERS.exe: the title's place is not known (no save of it at hand to tell it by).
        case LucaGame::Loopers: break;
        // LITBUS_WIN32.exe 0x4b06c0; the pictures: 0x4b0e60, 0x4b0dd0. The title of the saves (0xf5e4c4):
        // GAMENAME of system.cnf, else the exe's own; one with another title is broken (0x4f1ef0).
        // (On other machines than a PC it tells of the system data, too, and takes half a second for it: 0x4afc20, 0x4afda0.)
        case LucaGame::LittleBusters: return {0x79ac20, 0x7963a4, 0x796370, 0x7963cc, 0x7963bc, false, true};
        case LucaGame::Unknown: break;
    }
    return {};
}

SaveDataMan::SaveDataMan(Engine& engine) : Task(*engine.tasks), engine_(engine) {
    const SaveDataManRules places = saveDataManRulesFor(engine.game);
    std::string title;
    const bool known = engine.exe && identifyExe(*engine.exe).knownBuild;
    noQuickSaveInEndings_ = places.noQuickSaveInEndings;
    keepsOpeningFade_ = places.keepsOpeningFade;
    if (known && places.title != 0) title = engine.exe->string(places.title);
    if (!engine.cnf.gameName.empty()) title = engine.cnf.gameName;
    rules_ = saveRulesFor(engine.game, std::move(title));
    // Kanon.exe 0x1402b46c0: the exe's own file version, 0x1416401a8.
    if (engine.exe) version_ = engine.exe->version().fileText();
    lastSlot_ = saveLoadRulesFor(engine.game).places;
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
    file.forget();  // state -1
    file.readInfo(engine_.saves(), rules_, SaveDate::now().year);
    setPictureFile(number);
}

void SaveDataMan::setComment(int number, std::u16string_view comment) { save(number).setComment(engine_.saves(), rules_, comment); }

// Kanon.exe 0x1401e4e20.
int SaveDataMan::newest(int last) { return newestSave(saves_, last); }

// Kanon.exe 0x1401e3f10, 0x1401e3fd0: the thread is put to sleep and woken. Here the queues wait.
void SaveDataMan::holdJobs() { jobsRun_ = false; }
void SaveDataMan::releaseJobs() { jobsRun_ = true; }

// The loader finds a save's picture by its number; the file is the save folder's (Kanon.exe 0x1402b6a40).
void SaveDataMan::setPictureFile(int number) {
    if (number < 0 || number >= engine_.files->rules().savePictures) return;
    Bytes picture;
    if (saves_[static_cast<size_t>(number)].state() != SaveState::Missing) picture = engine_.saves().read(savePictureName(number, rules_.check));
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
    newestFound = {newest(quick()), newest(lastSlot_)};
    askInfo(emergency(), true);
    askInfo(quick(), true);
    holdJobs();
    for (int i = 1; i < kPlaces; ++i) askInfo(i, true);
    // The thread starts and reads them all; INIT waits for that.
    jobsRun_ = true;
    initDone_ = true;
    while (!first_.empty()) {
        workOffQueues();
        if (!first_.empty()) Fiber::yield();
    }
    newestFound = {newest(quick()), newest(lastSlot_)};
}

// ---- the picture ----------------------------------------------------------------------------------------------------

// Kanon.exe 0x1401e43d0, CARTAGRA.exe around 0x1402d78d0: the picture on the back buffer (0x140273af0), or the scene with its
// text drawn anew, in the middle of the frame, and that taken. For a window on a screen of another scale the exe takes the
// target it has drawn that frame into: the same picture.
bool SaveDataMan::keepScreen(bool redraw) {
    if (redraw ? screenCount_ >= 1 : screenCount_ != 0) return false;
    screenLanguage_ = engine_.language;
    const int width = engine_.width, height = engine_.height;
    uint32_t from = 0;  // the back buffer
    RenderPicture scene(engine_);
    if (redraw) {
        const bool still = std::exchange(engine_.images->framesStandStill, false);  // 0x1414ccf2c
        scene.resize(width, height);
        scene.begin();
        for (DrawStep step = DrawStep::Scene; step <= DrawStep::Message; step = static_cast<DrawStep>(static_cast<int>(step) + 1)) engine_.tasks->draw(step);
        scene.end();
        engine_.images->framesStandStill = still;
        engine_.host->run(engine_.canvas->takePasses());
        from = scene.target().id;
    }
    std::vector<uint8_t> pixels = engine_.host->readTarget(from);
    const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
    pixels.resize(count * 4);  // black before the first frame; the exe asks again for good
    frame_.width = width;
    frame_.height = height;
    frame_.channels = 3;
    frame_.pixels.resize(count * 3);
    for (size_t i = 0; i < count; ++i) std::copy_n(&pixels[i * 4], 3, &frame_.pixels[i * 3]);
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

// The bytes of one of the game's own pictures as the PARTS archive has them (it is no PNG); none if it isn't there, as in the
// games at hand: then the save gets no picture's file. In Kanon.exe 0x1401e5360, 0x1401e54f0.
Bytes SaveDataMan::gamePicture(uint64_t name) const {
    if (name == 0 || !engine_.exe || !identifyExe(*engine_.exe).knownBuild) return {};
    const std::optional<int> id = engine_.files->find(FileKind::Images, engine_.exe->string(name));
    if (!id || !engine_.files->has(FileKind::Images, *id)) return {};
    return engine_.files->read(FileKind::Images, *id);
}

// Kanon.exe 0x1402f6b50, see save_text.hpp. The box for a task's lines is made for every text there; here only if it is used.
std::string SaveDataMan::sceneText(Context& context, int language) {
    SaveTextSources sources;
    sources.choiceItems = [&](std::array<std::u16string, 16>& items, const std::u16string& text) {
        return splitChoice(items, text, [&](std::u16string_view e) { return context.evaluate(e); }, true);  // 0x140216f80, at 0x1402f6dfa with 1: only what could be chosen
    };
    sources.taskLines = [&](int32_t number, int l) {
        Task* const task = number > 0 ? engine_.tasks->byScriptNumber(number) : nullptr;
        if (task == nullptr) return std::vector<SaveTextLine>();
        Text box(engine_);
        box.create(0x43d, 10, engine_.style->keptLines * 10);
        box.justify = 0;         // +0x28c
        box.nameBeside = false;  // +0x293
        box.trimTail = false;    // +0x25f
        task->writeLog(box, context, l);
        std::vector<SaveTextLine> lines = saveTextLines(box);
        box.unlink();
        return lines;
    };
    sources.laidOut = [&](const std::vector<SaveTextPiece>& pieces, int l) {
        Text box(engine_);
        box.create(0x3e0, 10, engine_.style->keptLines * 10);
        box.justify = 0;         // LITBUS_WIN32.exe 0x514e30: +0x1d8, +0x1de, +0x1b3
        box.nameBeside = false;
        box.trimTail = false;
        box.language = l;
        for (const SaveTextPiece& piece : pieces) box.setText(piece.text, piece.mode);
        std::vector<SaveTextLine> lines = saveTextLines(box);
        box.unlink();
        return lines;
    };
    return utf16ToUtf8(savedSceneText(saveTextRulesFor(engine_.game), context, language, static_cast<int>(engine_.language), sources));
}

// Kanon.exe 0x1402f8010: as wide as the texts of the save page, and in their size.
std::string SaveDataMan::chapter(Context& context, int language) {
    Text box(engine_);
    const SaveTextRules rules = saveTextRulesFor(engine_.game);
    if (rules.early) {
        box.create(0x340, 1, engine_.style->keptLines, 1);  // LITBUS_WIN32.exe 0x515050: in the messages' size
    } else {
        box.create(saveLoadRulesFor(engine_.game).textWidth, 1, engine_.style->keptLines, 1);
        box.size = box.baseSize = engine_.saveLoad().textSizeForSave();
    }
    std::string text = utf16ToUtf8(savedChapter(rules, context, language, box));
    box.unlink();
    return text;
}

// The content of a slot, in Kanon.exe 0x1401e32f0 (CARTAGRA.exe 0x140248200): the version where the game has one, the state,
// the undo steps, the history, and what every task adds (slot 51).
Bytes SaveDataMan::slotContent(std::array<SaveInfo::Page, SaveInfo::kLanguages>& pages) {
    Script& script = engine_.script();
    Context& main = script.context();
    pages = {};
    for (size_t i = 0; i < pages.size(); ++i) {
        pages[i].chapter = chapter(main, static_cast<int>(i));
        pages[i].text = sceneText(main, static_cast<int>(i));
    }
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
            // The texts are that state's; the chapters stay.
            for (size_t i = 0; i < pages.size(); ++i) pages[i].text = sceneText(script.toSave, static_cast<int>(i));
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
        // 0x14017b6d0 fills it with the voice collection's data (0x14109e190). That task, cVoiceCollection, is registered by none of
        // the four exes, and only it starts this mode: the file stays empty of content.
        std::array<SaveInfo::Page, SaveInfo::kLanguages> pages;
        for (size_t i = 0; i < pages.size(); ++i) pages[i].chapter = nameOf(saveDataManRulesFor(engine_.game).voiceName, "Voice Collection Data", i);
        voiceSave_.write(storage, rules_, pages, {}, gamePicture(saveDataManRulesFor(engine_.game).voicePicture), false);  // 0x1401e54f0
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
        if (systemSave_.state() == SaveState::Broken) systemSave_.remove(storage, rules_);
        systemSave_.write(storage, rules_, pages, content, gamePicture(saveDataManRulesFor(engine_.game).systemPicture), false);  // 0x1401e5360
        systemCopy_ = std::move(content);  // +0xc9998
    }

    if (number >= 0 && number != emergency()) {
        // The picture's file is another now, and the info is read again.
        const int id = GameFiles::kFirstSavePicture + number;
        engine_.loader->forget(FileKind::Images, id);  // 0x1400cf290
        contents_[static_cast<size_t>(number)].clear();
        saves_[static_cast<size_t>(number)].forget();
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

// Kanon.exe 0x1401e1f20; CARTAGRA.exe 0x140246cc0. (Its third argument, for a quick save after a question, is never 1: the message
// window's +0xd70 stays 0.)
void SaveDataMan::quickSave(bool tells) {
    const Task* const endings = noQuickSaveInEndings_ ? engine_.findTask("task::EndingList") : nullptr;  // 0x140fa8770
    // LITBUS_WIN32.exe 0x4af890 asks the variable that stands for "no saving at all" there.
    const EngineVar refusing = engine_.game == LucaGame::LittleBusters ? EngineVar{26004} : kVarNoQuickSave;
    if (!(endings && endings->startedWithParents()) && engine_.script().variable(refusing) == 0) {
        setMode(kQuickSave);
        chosen = quick();
        keptForSave_ = keepScreen(false);
        start();
        return;
    }
    if (!tells) return;
    Dialog& dialog = engine_.dialog();
    dialog.ask(Dialog::kButton, dialog.fixedText(FixedText::QuickSaveForbidden), -1, 0);
    dialog.shade = 2;  // 0x1410bac04
}

// Kanon.exe 0x1401e25c0.
void SaveDataMan::emergencySave() {
    picture_ = {};
    picture_.width = engine_.style->thumbnailWidth;
    picture_.height = engine_.style->thumbnailHeight;
    picture_.pixels.assign(static_cast<size_t>(picture_.width) * static_cast<size_t>(picture_.height) * 3, 0);  // 0x14025c480
    frame_ = {};
    while (saveStep(emergency(), false)) Fiber::yield();
    engine_.app().buildSettings(false);  // 0x1402cead0(0)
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

// Kanon.exe 0x140289c30 and 0x14028b430 on 0x141220f80, as cApp's slots 11 and 12 call them.
std::optional<Bytes> SaveDataMan::readSystemSave() {
    systemSave_.readInfo(engine_.saves(), rules_, SaveDate::now().year);
    return systemSave_.load(engine_.saves(), rules_);
}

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
        engine_.textures->forget(id);  // 0x1400cd5c0, 0x1400cf290; 0x1402a1120: what the store still has of it goes, too
    };

    if (mode() == kSavePlace) {
        Fiber::yield();
        waitForPicture(chosen);
        dropPicture(chosen);
        releaseJobs();
        while (saveStep(chosen, true)) Fiber::yield();
        engine_.clock->countNextAsOne();  // 0x14170b100
        if (!keepsOpeningFade_) engine_.script().openingFade = (engine_.script().openingFade & ~0xff) | 1;  // 0x1414dffc0
    }
    if (mode() == kQuickSave) {
        holdsLoader = true;
        Fiber::yield();
        holdJobs();
        engine_.app().menuShade().put(kShade);
        Dialog& dialog = engine_.dialog();
        dialog.alwaysCool = true;  // KOUSAI_TOSHI.exe 0x14021cb00; no other game has a second look
        dialog.ask(Dialog::kNoticeDark, dialog.fixedText(FixedText::QuickSaving), -1, 0);
        quickSaveBegan_ = engine_.clock->time().milliseconds();
        // (The exe goes on yielding while the notice is in its first state, 0x1410bad10 == 1: it has no fade, that is a frame.)
        Fiber::yield();
        waitForPicture(quick());
        releaseJobs();
        if (engine_.loader->pictureLoaded(GameFiles::kFirstSavePicture + quick())) dropPicture(quick());
        while (saveStep(quick(), true)) Fiber::yield();
        engine_.saveLoad().quickSaved(newest(quick()), newest(lastSlot_), quickLoad() != 0);
        engine_.app().buildSettings(false);  // 0x1402cead0(0)
        engine_.clock->countNextAsOne();
        while (engine_.clock->time().milliseconds() - quickSaveBegan_ < kQuickNoticeMs) Fiber::yield();
        dialog.end();
        engine_.app().menuShade().fall(-1);
        holdsLoader = false;
        if (!keepsOpeningFade_) engine_.script().openingFade = (engine_.script().openingFade & ~0xff) | 1;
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
void SaveDataMan::onStart() {
    takesInput = true;
    tasks().findActive();
}

void SaveDataMan::resetFields() {
    if (keptForSave_) forgetScreen();
}

// ---- loading --------------------------------------------------------------------------------------------------------

// Kanon.exe 0x14028b430.
bool SaveDataMan::readContent(int number) {
    std::optional<Bytes> content = save(number).load(engine_.saves(), rules_);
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
    file.remove(engine_.saves(), rules_);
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
    script.rewindRequest = 0;           // 0x1414dffd0
    script.readsHistoryAhead = false;  // 0x1414dffd4
    const bool early = engine_.game == LucaGame::LittleBusters;  // LITBUS_WIN32.exe 0x4af940
    if (early || script.startedWithParents()) engine_.tasks->backToTitle();  // 0x14015eea0
    engine_.tasks->endAll();                                         // 0x14015e670
    TitleMenu& title = engine_.titleMenu();
    title.step = 0;
    title.end();
    title.chosen = &script;
    for (int i = 0; i < (early ? 16 : SoundPlayer::kEffects); ++i) sound.effect(i).stop(0);  // 0x1401558a0
    if (!early) engine_.clock->time().sleep(16);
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

    // 0x140633c9c = 3: the queues are emptied and the caches as well (0x1400d1f10; here only what is waiting), then a loop until
    // the thread is idle (0x1400d50a0) that gives no frame away.
    engine_.loader->cancel();
    engine_.loader->finish();
    Screen& screen = engine_.screen();
    for (int group = 0; group < (early ? 5 : 8); ++group) screen.initPicture(group, -1);  // 0x1401f0770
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

#include "nyan/luca/tasks/wall_paper_popup.hpp"

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/params.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

WallPaperPopupRules wallPaperPopupRulesFor(LucaGame game) {
    switch (game) {
        case LucaGame::Harmonia: return {ExeImage::kHere | 0x140479230};     // in 0x14020a450
        case LucaGame::Kanon: return {0x140490120};     // in 0x140211740
        case LucaGame::KousaiToshi: return {ExeImage::kHere | 0x1404fc830};  // in 0x14024e4d0
        case LucaGame::Cartagra: return {0x1405000f0};  // in 0x140276960
        case LucaGame::Lunaria: return {0x14048d1a0};   // in 0x14020dff0
        case LucaGame::SnowGlobe: return {ExeImage::kHere | 0x14049c8a8};    // in 0x14021e650
        case LucaGame::Air: return {0x1404884c0};       // in 0x1402165d0
        default: return {};  // LOOPERS.exe and SummerPocketsRB.exe have the class (Data: its name); not checked in either
    }
}

WallPaperPopup::WallPaperPopup(Engine& engine)
    : Task(*engine.tasks), engine_(engine), rules_(wallPaperPopupRulesFor(engine.game)), list_(engine) {
    if (!engine.exe || !identifyExe(*engine.exe).knownBuild) rules_.notice = 0;
}

// (With App's debug switch 0x140583b04 the exe takes every slot for seen.)
std::vector<bool> WallPaperPopup::seenNow() {
    const CgGallery& gallery = engine_.galleryTable();
    const SystemData& data = engine_.systemData();
    const auto seen = [&](int picture) {
        return data.pictureSeen(static_cast<int>(engine_.files->value(FileKind::Images, image_value::kCgNumber, picture)));
    };
    std::vector<bool> out;
    const int page = gallery.countedPages;
    if (page >= static_cast<int>(gallery.pages.size())) return out;
    const int slots = static_cast<int>(gallery.pages[static_cast<size_t>(page)].slots.size());
    for (int slot = 0; slot < slots; ++slot) {
        // A slot with several pictures gives the first one that has been seen (0x14001f020 with -1).
        const int picture = galleryPicture(gallery, page, slot, -1, seen);
        out.push_back(picture >= 0 && seen(picture));
    }
    return out;
}

void WallPaperPopup::look() { seen_ = seenNow(); }

void WallPaperPopup::init() { look(); }

void WallPaperPopup::startFromScript(ScriptVm& /*script*/) {
    if (engine_.motion.replay < 1 && !engine_.motion.quiet) {
        fromScript_ = true;
        start();
    }
}

void WallPaperPopup::start() {
    const std::vector<bool> now = seenNow();
    for (size_t slot = 0; slot < now.size(); ++slot) {
        // Only one that is seen now and wasn't. (The exe has room for the bytes up to the object's end and asks for no count.)
        if (!now[slot] || (slot < seen_.size() && seen_[slot])) continue;
        Task::start();
        engine_.script().context().notAtEnd = false;
        return;
    }
}

void WallPaperPopup::main() {
    Script& script = engine_.script();
    script.marks.windowBusy = 1;
    Dialog& dialog = engine_.dialog();
    // The exe gives the Japanese text alone; the box shows it in every language.
    if (rules_.notice == 0) fail("Luca System: the notice of a new wallpaper can't be read from this build of the exe");
    dialog.ask(Dialog::kButton, exeTexts(*engine_.exe, {rules_.notice, 0, 0}));
    while (dialog.open()) Fiber::yield();
    if (script.startedWithParents() && fromScript_) script.goOn();
    look();
}

void WallPaperPopup::draw(DrawStep step) {
    if (step == DrawStep::Scene) list_.draw();
}

void WallPaperPopup::resetFields() {
    engine_.dialog().end();
    engine_.script().marks.windowBusy = 0;
    fromScript_ = false;
}

}  // namespace nyan::luca

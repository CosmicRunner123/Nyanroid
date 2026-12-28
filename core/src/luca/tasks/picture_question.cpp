#include "nyan/luca/tasks/picture_question.hpp"

#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {
constexpr int kFrames = 20;
}

// 1: the script leaves the first days out.
PictureQuestion::Rules PictureQuestion::prologue() {
    return {.question = 25214, .answers = {{{{25226, 0, 192, 96, 720, 477, 1}, {25227, 0, 192, 96, 1008, 477, 0}}, {}, {}}}, .variable = 15, .unasked = 0};
}

// The number of the chapter's variant: how old she is goes with what she calls the player.
PictureQuestion::Rules PictureQuestion::umi() {
    const auto row = [](int picture, int width, std::array<int, 4> cuts) {
        std::vector<Answer> all;
        for (size_t i = 0; i < 3; ++i) all.push_back({picture, cuts[i], cuts[i + 1] - cuts[i], 96, (1920 - width) / 2 + cuts[i], 687, static_cast<int>(i)});
        return all;
    };
    return {.question = 25223, .answers = {row(25232, 924, {0, 263, 579, 924}), row(25233, 924, {0, 365, 635, 924}), row(25234, 645, {0, 214, 483, 645})}, .variable = 6003, .unasked = 0};
}

PictureQuestion::PictureQuestion(Engine& engine, Rules rules)
    : Task(*engine.tasks), engine_(engine), rules_(std::move(rules)), list_(engine), cells_(engine), items_(engine) {
    rule(TaskRule::Selection) = true;
    rule(TaskRule::NoSaving) = true;
    rule(TaskRule::NoLanguageChange) = true;
}

const std::vector<PictureQuestion::Answer>& PictureQuestion::answers() const {
    const auto& own = rules_.answers[static_cast<size_t>(engine_.language)];
    return own.empty() ? rules_.answers[0] : own;
}

void PictureQuestion::listFiles(FileList& files) {
    files.add(FileKind::Images, rules_.question);
    for (const Answer& answer : answers()) files.add(FileKind::Images, answer.picture);
}

void PictureQuestion::startFromScript(ScriptVm&) {
    if (!engine_.script().runsQuietly()) start();
}

void PictureQuestion::scriptCommand(ScriptVm& walker) { walker.write(rules_.variable, rules_.unasked); }

void PictureQuestion::onStart() {
    Script& script = engine_.script();
    takesInput = true;
    engine_.tasks->findActive();
    script.stopSkipping();
    script.context().running = script.context().notAtEnd = false;
}

void PictureQuestion::main() {
    PicturePointer<Image> question;
    if (Image* const image = list_.open(rules_.question)) {
        question = list_.track(*image);
        question->show();
    }
    items_.clearPages();
    ItemSelect::Page& page = items_.addPage();
    std::vector<PicturePointer<Image>> pictures;
    for (const Answer& answer : answers()) {
        Image* const image = cells_.open(answer.picture);
        if (image) {
            image->show();
            pictures.push_back(cells_.track(*image));
        }
        const auto cell = [&](int row) {
            return ItemCut{static_cast<int16_t>(answer.cellX), static_cast<int16_t>(row * answer.height), static_cast<int16_t>(answer.width), static_cast<int16_t>(answer.height)};
        };
        page.add(answer.x, answer.y, image, cell(0), image, cell(1)).choice.value = answer.value;
    }
    items_.hoverOnly = 1;
    alpha_.put(255);
    alpha_.rise(kFrames);
    items_.enter();
    items_.start();
    while (items_.decided == ItemSelect::kNothing || items_.running || items_.inCallback) Fiber::yield();

    engine_.script().setVariable(rules_.variable, items_.chosen.value);
    if (question) question->fadeOut(kFrames);
    alpha_.fall(kFrames);
    while (alpha_.moving(engine_)) Fiber::yield();
    if (engine_.script().startedWithParents()) engine_.script().goOn();
}

void PictureQuestion::draw(DrawStep step) {
    if (step != DrawStep::SceneTop) return;
    list_.draw();
    const int alpha = alpha_.now(engine_);
    for (const auto& page : items_.pages)
        for (ItemSelect::Item& item : page->items) item.alpha.put(alpha);  // (draw() with less than 255 changes them for good)
    items_.draw(255);
}

}  // namespace nyan::luca

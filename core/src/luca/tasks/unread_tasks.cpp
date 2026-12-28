// See unread_tasks.hpp: nothing here is from the code of the two exes.
#include "nyan/luca/tasks/unread_tasks.hpp"

#include <algorithm>

#include "nyan/luca/script_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/select_win.hpp"

namespace nyan::luca {

namespace {

// Data: the numbers the map's script asks for behind each of its 27 days, but for 31 and 33 (the table tennis and the battle of
// creatures, games of their own in code that can't be read, which come back to the map) and 99 (once more).
constexpr int8_t kPlaces[PlaceChoice::kDays][12] = {
    {0, 2, 4, 6, 7, 14, 32, -1},
    {0, 1, 3, 4, 8, 13, 14, -1},
    {0, 1, 2, 6, 7, 14, -1},
    {0, 3, 8, 13, 14, 32, -1},
    {0, 2, 6, 7, 14, 15, 32, -1},
    {0, 1, 3, 8, 13, 14, 15, -1},
    {0, 6, 7, 13, 14, 32, -1},
    {0, 1, 3, 8, 13, 14, 15, -1},
    {6, 14, 15, -1},
    {0, 1, 7, 8, 13, 14, 15, 32, -1},
    {0, 2, 6, 14, 15, 16, 32, -1},
    {1, 13, 14, 15, -1},
    {2, 6, 7, 8, 14, 15, 32, -1},
    {0, 1, 3, 13, 14, 15, 16, -1},
    {6, 7, 8, 14, 15, 32, -1},
    {1, 3, 13, 14, 15, 16, 32, -1},
    {2, 6, 7, 8, 14, 15, 32, -1},
    {1, 3, 13, 14, 15, 32, -1},
    {2, 6, 14, 15, -1},
    {13, 14, 15, -1},
    {4, 12, 15, 16, 17, -1},
    {13, 14, 15, 16, 17, -1},
    {13, 14, 15, 16, 17, 18, 19, 20, 21, -1},
    {13, 14, 15, 16, 17, -1},
    {13, 14, 15, -1},
    {13, 14, 15, -1},
    {0, 1, 2, 3, 5, 6, 7, 8, -1},
};

// Data: the map's round pictures show who is met, in the order of the numbers; the names are among the exe's texts, by language.
struct Who {
    int8_t place;
    std::array<uint64_t, 3> name;
};
constexpr Who kWho[] = {
    {0, {0x1406fa918, 0x1406fa950, 0x1406fa940}}, {1, {0x1406fa970, 0x1406fa960, 0x1406fa990}},
    {2, {0x1406fa980, 0x1406fa9b0, 0x1406fa9a0}}, {3, {0x1406fa9d0, 0x1406fa9c0, 0x1406fa9f8}},
    {4, {0x1406faa58, 0x1406faa48, 0x1406faa78}}, {5, {0x1406faab8, 0x1406faaa8, 0x1406faab8}},
    {6, {0x1406faad8, 0x1406faac8, 0x1406faaf8}}, {7, {0x1406fa9e8, 0x1406faa18, 0x1406fa9e8}},
    {8, {0x1406faa08, 0x1406faa38, 0x1406faa28}}, {9, {0x1406fab38, 0x1406fab28, 0x1406fab58}},
    {12, {0x1406faae8, 0x1406fab18, 0x1406fab08}}, {32, {0x1406faa68, 0x1406faa98, 0x1406faa88}},
};

constexpr int kFade = 60;

}  // namespace

// ---- a task that isn't known ----------------------------------------------------------------------------------------------

UnreadTask::UnreadTask(Engine& engine, std::string name) : Task(*engine.tasks), engine_(engine), name_(std::move(name)) {}

// What the scripts wait for (Data: the commands behind the TASK). The sweets are asked for again until 300 are spent; the matches
// go on for as long as the variable has one of some numbers, of which 0 is none, so an old one must not stay in it.
std::optional<UnreadTask::Answer> UnreadTask::answerOf(std::string_view name) {
    if (name == "task::DagashiSelect") return Answer{10013, 300};
    if (name == "task::TableTennis" || name == "task::ShimakingFight" || name == "task::ShimakingSelectDeck") return Answer{10010, 0};
    // Whether to play the table tennis: no, as long as there is none.
    if (name == "task::GraphicDialog") return Answer{6001, 1};
    return std::nullopt;
}

void UnreadTask::startFromScript(ScriptVm&) {
    if (const auto answer = answerOf(name_)) engine_.script().setVariable(answer->variable, answer->value);
    if (logged_) return;
    logged_ = true;
    engine_.log("Luca System: the task " + name_ + " is not known (its code can't be read); the story goes on without it");
}

void UnreadTask::scriptCommand(ScriptVm& walker) {
    if (const auto answer = answerOf(name_)) walker.write(answer->variable, answer->value);
}

// ---- the credits ------------------------------------------------------------------------------------------------------------

RollingCredits::RollingCredits(Engine& engine, Rules rules)
    : Task(*engine.tasks), engine_(engine), rules_(std::move(rules)) {
    rule(TaskRule::Selection) = true;  // as LUNARiA.exe's credits
    rule(TaskRule::NoSkipping) = true;
    rule(TaskRule::NoLanguageChange) = true;
}

const std::vector<int>& RollingCredits::files() const {
    const std::vector<int>& own = rules_.pictures[static_cast<size_t>(engine_.language)];
    return own.empty() ? rules_.pictures[0] : own;
}

void RollingCredits::startFromScript(ScriptVm&) {
    if (!engine_.script().runsQuietly()) start();
}

void RollingCredits::listFiles(FileList& wanted) {
    for (const int id : files()) wanted.add(FileKind::Images, id);
}

void RollingCredits::onStart() {
    Script& script = engine_.script();
    engine_.sound->voice(0).stop(0);
    takesInput = true;
    engine_.tasks->findActive();
    script.marks.windowBusy = 1;
    script.marks.filmRuns = true;
    script.stopSkipping();
    script.marks.skipAsked = false;
    shown_ = slept_ = false;
    alpha_ = 0;
    script.context().notAtEnd = false;
}

bool RollingCredits::endAsked() {
    if (!hasFocus()) return false;
    const Input& input = *engine_.input;
    if (input.keys.isPressed(bits(Key::Cancel, Key::X))) return true;
    return slept_ || (engine_.options->skipAll == 1 && (input.keys.isPressed(bit(Key::Decide)) || input.pointers.tapped(0)));
}

void RollingCredits::main() {
    pages_.clear();
    list_ = std::make_unique<ImageList>(engine_);
    all_ = 0;
    for (const int id : files()) {
        Image* const page = list_->open(id);
        if (!page) continue;
        page->setPlace((width - page->canvasWidth()) / 2, height + all_);
        page->show();
        all_ += page->canvasHeight() + rules_.gap;
        pages_.push_back(list_->track(*page));
    }
    shown_ = true;
    SoundChannel& music = engine_.sound->music();
    if (rules_.music != 0) {
        while (music.busy()) {
            music.stop(0);
            Fiber::yield();
        }
        SoundChannel::Request request;
        request.id = rules_.music;
        request.volume = 1.0f;
        music.play(request);
    }
    const double startedAt = engine_.clock->now();
    const auto fade = [&](int from, int to) {
        const double at = engine_.clock->now();
        for (;;) {
            const double part = std::clamp((engine_.clock->now() - at) * 60.0 / 1000.0 / kFade, 0.0, 1.0);
            alpha_ = from + static_cast<int>((to - from) * part);
            if (part >= 1.0) return;
            Fiber::yield();
        }
    };
    fade(0, 255);
    for (;;) {
        const float y = top(engine_.clock->now() - startedAt, rules_.pixelsPerSecond, height);
        float at = y;
        for (const auto& page : pages_) {
            if (!page) continue;
            page->place[0].y.put(at);
            at += static_cast<float>(page->canvasHeight() + rules_.gap);
        }
        if (at < 0.0f || endAsked()) break;
        Fiber::yield();
    }
    if (rules_.music != 0) music.stop(kFade);
    // The black stays until the script's next picture lies under it: here it goes when the script goes on.
    pages_.clear();
    list_.reset();
    Script& script = engine_.script();
    script.marks.windowBusy = 0;
    script.marks.filmRuns = false;
    if (script.startedWithParents()) script.goOn();
    fade(255, 0);
    shown_ = false;
}

void RollingCredits::draw(DrawStep step) {
    if (step != DrawStep::SceneTop || !shown_ || alpha_ == 0) return;
    engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), static_cast<uint32_t>(alpha_) << 24,
                                   kModeNormal);
    if (list_) list_->draw();
}

// ---- the map ----------------------------------------------------------------------------------------------------------------

PlaceChoice::PlaceChoice(Engine& engine) : Task(*engine.tasks), engine_(engine) {
    // What comes next depends on the place: every walk ahead ends here (without it they go round the days for ever).
    commandsInOrder = stopsLooks = true;
}

std::span<const int8_t> PlaceChoice::placesOf(int day) {
    if (day < 0 || day >= kDays) return {};
    const int8_t* const first = kPlaces[day];
    return {first, static_cast<size_t>(std::find(first, first + std::size(kPlaces[day]), int8_t{-1}) - first)};
}

std::u16string PlaceChoice::pieces(std::span<const int8_t> places, const std::vector<std::u16string>& names) {
    std::u16string text;
    int piece = 0;
    for (size_t i = 0; i < places.size(); ++i) {
        for (; piece < places[i]; ++piece) text += u"$d";
        text += names[i];
    }
    return text;
}

// The operands (Data): the variable for the answer, a number that is always the same, the day. The rest isn't known.
void PlaceChoice::startFromScript(ScriptVm& vm) {
    Context* const context = vm.asContext();
    if (!context) return;
    Context& c = *context;
    Script& s = engine_.script();
    if (s.jumping()) {  // as a choice (ScriptCommands::select)
        s.jumpState = 2;
        c.repeat();
        return;
    }
    const int variable = c.operands().i16();
    c.operands().i16();
    const int day = c.operands().i16();
    const std::span<const int8_t> places = placesOf(day);
    if (places.empty()) return;
    std::array<std::u16string, 3> texts;
    for (size_t l = 0; l < texts.size(); ++l) {
        std::vector<std::u16string> names;
        for (const int8_t place : places) {
            const auto who = std::find_if(std::begin(kWho), std::end(kWho), [&](const Who& one) { return one.place == place; });
            // A "!" and "?" stand on the pictures of the others: what happens there is the script's.
            names.push_back(who != std::end(kWho) ? utf8ToUtf16(engine_.exe->string(who->name[l])) : u"\uff1f " + utf8ToUtf16(std::to_string(place - 12)));
        }
        texts[l] = pieces(places, names);
    }
    engine_.log("Luca System: the map of day " + std::to_string(day) + " is a plain choice (its task can't be read)");
    c.choice.number = -1;
    s.marks.goOnAnswer = 0;
    c.shown.what = ShownBlock::kChoice;
    c.marks = {};
    c.makersLine = 0;
    engine_.messageWin().close(0, false);
    engine_.selectWin().setup(variable, -1, 0, texts);
    engine_.selectWin().select(places[0]);
    c.running = c.notAtEnd = false;
}

}  // namespace nyan::luca

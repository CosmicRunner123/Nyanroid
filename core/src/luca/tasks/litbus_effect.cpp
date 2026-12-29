// What the scene effects of LITBUS_WIN32.exe have in common: tasks/litbus_effect.hpp.

#include "nyan/luca/tasks/litbus_effect.hpp"

#include "early_scene.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/early_message_look.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/moji_parts.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

LitbusEffect::LitbusEffect(Engine& engine) : Task(*engine.tasks), engine_(engine) {}

bool LitbusEffect::rebuild() {
    end();
    return false;
}

Script& LitbusEffect::script() const { return engine_.script(); }
bool LitbusEffect::hurried() const { return script().mayShorten(); }
bool LitbusEffect::jumping() const { return script().jumping(); }
bool LitbusEffect::focused() const { return script().hasFocus(); }
bool LitbusEffect::english() const { return engine_.language == Language::English; }
int64_t LitbusEffect::clock() const { return static_cast<int64_t>(engine_.motion.time); }
int LitbusEffect::frameStep() const { return static_cast<int>(engine_.motion.step); }
int64_t LitbusEffect::milliseconds() const { return static_cast<int64_t>(engine_.motion.now); }

void LitbusEffect::goOn() { script().goOn(); }
void LitbusEffect::hold() { script().context().notAtEnd = false; }
void LitbusEffect::holdFrom(ScriptVm& vm) {
    vm.running = false;
    hold();
}
void LitbusEffect::letRun() { script().context().notAtEnd = true; }
void LitbusEffect::waits() { script().waiting = 1; }

void LitbusEffect::clearHurry() {
    script().setRunMode(RunMarks::kNone);
    script().marks.emptyTexts = 0;
    script().tellOthers();  // the exe's fades ask themselves, at every step: 0x437d52
}

void LitbusEffect::clearMarks() { script().stopSkipping(); }

void LitbusEffect::wholeKey() {
    if (engine_.input->keys.isPressed(Action::NextWholeMessage)) script().setRunMode(RunMarks::kNextWhole);
}

void LitbusEffect::wholeKeyFocused() {
    if (focused()) wholeKey();
}

void LitbusEffect::wholeAndLanguageKeys() {
    if (!focused()) return;
    wholeKey();
    languageKey();
}

void LitbusEffect::lettersKeys() {
    if (!focused()) return;
    moji::takeGoOn(engine_);
    languageKey();
}

void LitbusEffect::languageKeyFocused() {
    if (focused()) languageKey();
}

void LitbusEffect::languageKey() { engine_.languageIndicator().nextLanguage(); }

bool LitbusEffect::tapped() const { return engine_.input->pointers.tapped(0); }

bool LitbusEffect::goOnPressed() const { return engine_.input->keys.isPressed(Action::GoOn) || tapped(); }

bool LitbusEffect::goesBack() {
    if (!script().rewindBegins()) return false;
    script().goBack(false);
    end();
    return true;
}

void LitbusEffect::filesOfWalk(Context& walker, FileList& list) { filesAhead(walker.operands(), list); }

void LitbusEffect::scriptCommand(ScriptVm& walker) {
    FileList list;
    filesOfWalk(*walker.asContext(), list);
    list.complete(*engine_.loader);
    for (const FileList::Entry& each : list.entries()) engine_.loader->queue(each.kind, each.id);
}

bool LitbusEffect::askForFiles(ScriptVm& vm) {
    if (!files.requestOnly(*engine_.loader)) {
        files.clear(*engine_.loader);
        vm.repeat();
        letRun();  // both bytes at once: 0x100
        return false;
    }
    files.complete(*engine_.loader);
    files.request(*engine_.loader);
    files.wait(*engine_.loader);
    return true;
}

void LitbusEffect::startAgain() {
    if (startedWithParents()) end();
    start();
}

// ---- in the task's own fiber

void LitbusEffect::pass() {
    if (waitedOnce) Fiber::yield();
    waitedOnce = true;
}

bool LitbusEffect::stillMoves(const Image& image) {
    if (image.stateNow() == -1 || !image.visible) return false;
    if (image.alpha.state == Fader<int>::Rising && image.alpha.delay != 0.0f) return false;  // it waits: not there yet
    if (image.alpha.edgeLength != 0.0f) return true;
    if (image.move[0].kind < 20 && (image.move[0].frames > 0 || !image.move[0].keys.empty())) return true;
    return image.cells.loop == 0 && image.cells.first != image.cells.last;
}

bool LitbusEffect::stillMoves(const ImageList& list) {
    for (const std::unique_ptr<DrawNode>& node : list.nodes())
        if (node->image() && stillMoves(*node->image())) return true;
    return false;
}

bool LitbusEffect::cellsRun(const Image& image) {
    return image.stateNow() != -1 && image.visible && image.cells.loop == 0 && image.cells.first != image.cells.last;
}

void LitbusEffect::waitWhileMoving(const ImageList& list, bool orHurried) {
    while (stillMoves(list) && !(orHurried && hurried())) Fiber::yield();
}

void LitbusEffect::waitWhileFading(const Image& image, bool orHurried) {
    while (image.fades() && !(orHurried && hurried())) Fiber::yield();
}

bool LitbusEffect::isThere(const Image& image) {
    return image.stateNow() != -1 && image.visible && !(image.alpha.state == Fader<int>::Rising && image.alpha.delay != 0.0f);
}

bool LitbusEffect::slides(const Image& image) {
    return image.stateNow() != -1 && image.visible && image.move[0].kind < 20 && (image.move[0].frames > 0 || !image.move[0].keys.empty());
}

bool LitbusEffect::zooms(const Image& image) { return image.scale.frames != 0.0f || image.scale.quake != 0.0f; }

bool LitbusEffect::changesInAnyWay(const Image& image) {
    const auto shakes = [](const Shake& each) { return each.state == Shake::Timed || each.dying; };  // 0x462710
    const auto arches = [](const Arc& each) { return each.frames != 0 || each.forEver; };            // 0x45ff40
    return image.fades() || slides(image) ||
           (image.stateNow() != -1 && image.visible &&
            (arches(image.arc[0]) || arches(image.arc[1]) || shakes(image.shake[0]) || shakes(image.shake[1]) || zooms(image)));
}

bool LitbusEffect::screenChanges() const { return engine_.screen().opening(); }

void LitbusEffect::waitFrames(int frames) {
    const int64_t until = clock() + frames;
    while (clock() < until && !hurried()) Fiber::yield();
}

void LitbusEffect::waitUntilChanged() {
    while (engine_.screen().transition.running) Fiber::yield();
}

// ---- pictures

Image& LitbusEffect::open(ImageList& list, int id) {
    Image* image = list.open(id);
    if (!image) fail("Luca System: a picture of a scene's effect is missing");  // the exe would crash
    return *image;
}

void LitbusEffect::showAs(Image& image, int frames, int kind, int strips) { image.showEarly(frames, kind, strips); }

void LitbusEffect::followSkipping(ImageList& list) {
    list.followsSkipping = 1;
    for (const std::unique_ptr<DrawNode>& node : list.nodes())
        if (node->image()) node->image()->followsSkipping = true;
}

void LitbusEffect::fadeOutAll(ImageList& list, int frames) {
    for (const std::unique_ptr<DrawNode>& node : list.nodes())
        if (node->image()) node->image()->fadeOut(frames);
}

void LitbusEffect::slideX(Image& image, int x, int frames) {
    if (x == Image::kMiddle) x = (engine_.width - image.placedWidth()) / 2;
    image.moveSlotTo(0, static_cast<float>(x), image.place[0].y.value(), frames, 0);
}

void LitbusEffect::slideY(Image& image, int y, int frames) {
    if (y == Image::kMiddle) y = (engine_.height - image.placedHeight()) / 2;
    image.moveSlotTo(0, image.place[0].x.value(), static_cast<float>(y), frames, 0);
}

void LitbusEffect::slideYBy(Image& image, int by, int frames) {
    slideY(image, static_cast<int>(static_cast<float>(by) + image.place[0].y.value()), frames);
}

void LitbusEffect::slideYTo(Image& image, float y, int frames) {
    image.moveSlotTo(0, image.place[0].x.value(), y, frames, 0);
}

void LitbusEffect::useSceneLayers(ImageList& list) { list.shareLayersOf(engine_.screen().list()); }

void LitbusEffect::turnTo(Image& image, float degrees, int x, int y) {
    image.turn[2].set(degrees, static_cast<float>(x), static_cast<float>(y), 0);
}

void LitbusEffect::turnOver(Image& image, float degrees, int x, int y, int frames, int easing, int startDelay) {
    Turn& turn = image.turn[2];
    turn.stopSwing();
    turn.nowAngle = turn.angle;
    turn.to = degrees;
    turn.toCentreX = static_cast<float>(x);
    turn.toCentreY = static_cast<float>(y);
    turn.elapsed = 0.0f;
    turn.frames = static_cast<float>(frames);
    turn.easing = easing;
    turn.delay = startDelay;
    turn.keep = false;
}

void LitbusEffect::zoomAt(Zoom& zoom, float sx, float sy, float x, float y) {
    Zoom fresh;
    fresh.rumble = zoom.rumble;
    fresh.centreMode = zoom.centreMode;
    fresh.easing = zoom.easing;
    fresh.delay = zoom.delay;
    fresh.from = fresh.to = fresh.now = {sx, sy, x, y};
    fresh.used = true;
    zoom = fresh;
}

void LitbusEffect::zoomOver(Zoom& zoom, float sx, float sy, float x, float y, int frames, int easing, int startDelay) {
    zoom.set(engine_.motion, engine_.motionRules, sx, sy, x, y, frames, startDelay, easing, false, 0);
}

void LitbusEffect::take(Image& image, int id) {
    while (!image.open(id)) Fiber::yield();
}

// 0 would give nothing but zeros.
uint32_t LitbusEffect::seedNow() const { return static_cast<uint32_t>(static_cast<int64_t>(engine_.clock->time().milliseconds() * 10000.0)) | 1; }

void LitbusEffect::stepsItself(Fader<int>& fader) {
    prepareDrawCalls.push_back([this, &fader] { fader.stepOwn(engine_.motion, engine_.motionRules); });
    closeCalls.push_back([&fader] { fader.reset(); });  // 0x438540, 0x499500, 0x436130
}
void LitbusEffect::stepsItself(Fader<float>& fader) {
    prepareDrawCalls.push_back([this, &fader] { fader.stepOwn(engine_.motion, engine_.motionRules); });
    closeCalls.push_back([&fader] { fader.reset(); });  // 0x438540, 0x499500, 0x436130
}

int LitbusEffect::valueOf(Fader<int>& fader) const {
    fader.look(engine_.motion, engine_.motionRules);
    return fader.value();
}

int LitbusEffect::stateOf(Fader<int>& fader) const {
    fader.look(engine_.motion, engine_.motionRules);
    return fader.state;
}

// 0x4625f0: a value on its way to another counts, too.
template <typename T>
bool LitbusEffect::changes(Fader<T>& fader) const {
    fader.look(engine_.motion, engine_.motionRules);
    return fader.state == Fader<T>::Rising || fader.state == Fader<T>::Falling || (fader.state == Fader<T>::Holding && fader.length != 0);
}
template bool LitbusEffect::changes(Fader<int>&) const;
template bool LitbusEffect::changes(Fader<float>&) const;

void LitbusEffect::plate(uint32_t rgb, int alpha) const {
    if (alpha <= 0) return;
    engine_.canvas->fillRectAtTask(0, 0, static_cast<float>(engine_.width), static_cast<float>(engine_.height),
                                   (rgb & 0xffffff) | static_cast<uint32_t>(alpha) << 24, kModeNormal);
}

// ---- sound and scene

void LitbusEffect::playSound(int id) {
    ScriptSounds::Effect effect;
    effect.id = id;
    engine_.scriptSounds().playEffect(effect);
}

void LitbusEffect::playSystemSound(int id) { engine_.sound->playSystem(id); }

void LitbusEffect::recordPicture(int layer, int number, int picture, int x, int y) {
    ScriptCommands::EarlyScene(script().commands(), script().context()).load(layer, number, picture, 0, 0, x, y);
}

void LitbusEffect::recordOnly(int picture) { script().context().records.picture(0, 0).picture = static_cast<uint16_t>(picture); }

void LitbusEffect::clearRecords(int layer, int number) {
    ScriptCommands::EarlyScene(script().commands(), script().context()).init(layer, number);
}

void LitbusEffect::drawRecords(int frames, int kind) {
    script().commands().draw(script().context(), frames, 0, kind, -1, -1, -1, false);
}

int32_t LitbusEffect::variable(int number) const { return script().variable(number); }
void LitbusEffect::setVariable(int number, int32_t value) { script().setVariable(number, value); }

int LitbusEffect::windowTop() const { return engine_.height - 200; }  // 0x546a73

int LitbusEffect::messageY() const {
    const auto* look = dynamic_cast<const EarlyMessageLook*>(&engine_.messageWin().look());
    return look ? look->windowY : windowTop();
}

// ---- those with states

void LitbusStateEffect::startFromScript(ScriptVm& script) { startWithMode(script.asContext()->operands().i16()); }

void LitbusStateEffect::writeState(Bytes& out) { out.push_back(startedWithParents() ? static_cast<uint8_t>(state_ + 1) : 0); }

void LitbusStateEffect::readState(ByteReader& in) { saved_ = in.remaining() > 0 ? in.u8() : 0; }

bool LitbusStateEffect::rebuild() {
    if (saved_ != 0) startWithMode(saved_ - 1);
    else if (startedWithParents()) end();
    return false;
}

}  // namespace nyan::luca

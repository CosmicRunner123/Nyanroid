#include "nyan/luca/context.hpp"

#include <algorithm>

#include "nyan/common/error.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/style.hpp"

namespace nyan::luca {

ContextRules contextRulesFor(LucaGame game, const Style& style) {
    ContextRules r;
    r.records = recordFormFor(game);
    const auto word = [&](size_t at) {
        uint32_t v = 0;
        for (size_t i = 0; i < 4; ++i) v |= static_cast<uint32_t>(style.sepiaRest[at + i]) << (8 * i);
        return v;
    };
    r.sepia = {style.sepia, word(0), word(4)};
    // Summer Pockets like Cartagra: the same generation of the engine (guess; not checked in SummerPocketsRB.exe).
    // KOUSAI_TOSHI.exe 0x1401bf520, 0x1401bfdb0, 0x1401c1c60; planetarian_SnowGlobe.exe 0x1401894a0, 0x140189d50, 0x14018b750.
    if (game == LucaGame::Cartagra || game == LucaGame::SummerPocketsRB || game == LucaGame::KousaiToshi || game == LucaGame::SnowGlobe) {
        r.typingSpeedUnset = true;
        r.resetsTaskValues = true;
    }
    if (game == LucaGame::LittleBusters) r.sceneWords = 28014, r.sceneWordCount = 4;
    return r;
}

Context::Context(ScriptMachine& machine, const ContextRules& rules, bool main)
    : ScriptVm(machine, main), records(rules.records), rules_(rules) {
    reset();
}

Context::Context(const Context& other)
    : ScriptVm(other), ContextFields(other), records(other.records), rules_(other.rules_) {
    afterCopy();
}

Context& Context::operator=(const Context& other) {
    if (this == &other) return *this;
    ScriptVm::operator=(other);
    ContextFields::operator=(other);
    records = other.records;
    rules_ = other.rules_;
    afterCopy();
    return *this;
}

void Context::copyLight(const Context& other) {
    if (this == &other) return;
    ScriptVm::operator=(other);
    ContextFields::operator=(other);
    afterCopy();
}

Context Context::light(const Context& other) {
    Context out(other.machine(), other.rules_);
    out.copyLight(other);
    return out;
}

void Context::afterCopy() {
    if (rules_.typingSpeedUnset) variables.write(kVarTypingSpeed, -1);
}

void Context::reset() {
    // The exes keep the text number before the last one; it is only looked at after the next text.
    const int32_t before = lastTextNumber;
    ScriptVm::reset();
    lastTextNumber = before;

    windowOnShow = false;
    blockWaited = false;
    volumeSet = 0;
    logTextNumber = -1;
    stateVersion.clear();

    // Kept: when WAIT_TIME and COUNTER_WAIT began, the picture's frames and the open skip scope.
    waits.frames = 0.0;
    waits.skipSwitch = 0;
    waits.effectFrames = 0.0;
    waits.effectChannel = 0;
    waits.countMode = 0;
    waits.time = 0;
    waits.timeMode = -1;
    waits.untilEffectsEnd = false;
    waits.pictureFlag = false;

    sounds = {};

    // The numbers of the texts and the page's first text stay.
    shown.what = ShownBlock::kNothing;
    emptyTexts();
    shown.index = shown.windowFrom = 0;
    shown.jumpedTo = -1;
    shown.textsRead = 0;
    voice = voiceLine = 0;

    // The chosen item stays: going back selects it again.
    const int32_t item = choice.item;
    choice = {};
    choice.item = item;
    voicesToPass = 0;
    taskNumber = otherTaskNumber = 0;

    records.reset();
    historySinceUndo = 0;
    undoPending = 0;
    placeUnsure = drawnSinceText = recordsOnly = false;
    sepia = rules_.sepia;

    if (rules_.typingSpeedUnset) variables.write(kVarTypingSpeed, -1);
    if (rules_.resetsTaskValues && isMain() && !taskValues.empty()) {
        std::fill(taskValues.begin(), taskValues.end(), 0);
        host().taskValuesReset(*this);
    }
}

ShownText Context::readTexts() {
    ShownText out;
    const int languages = std::min<int>(machine().dialect().languages, static_cast<int>(out.text.size()));
    for (int i = 0; i < languages; ++i) {
        const ScriptText text = operands().text();
        if (!operands().present()) continue;
        out.text[static_cast<size_t>(i)] = text.str();
        if (i > 0) continue;
        out.script = script();
        const ByteSpan all = instruction().operands;
        const size_t length = operands().lastOffset();
        if (machine().dialect().plainTexts) {
            out.offset = static_cast<int32_t>(all.data() - script()->data().data()) + static_cast<int32_t>(length);
            continue;
        }
        const bool empty = all[length] == 0 && all[length + 1] == 0;
        out.offset = static_cast<int32_t>(all.data() - script()->data().data()) + static_cast<int32_t>(length) + (empty ? 0 : 2);
    }
    return out;
}

MessageMarks Context::marksBehind(const ShownText& text) const {
    const uint8_t byte = markByteBehind(text);
    return OperandReader(ByteSpan(&byte, 1), machine().dialect()).messageMarks();
}

int Context::firstOfRun() const {
    int from = shown.windowFrom;
    for (int k = std::min(shown.index, ShownBlock::kTexts) - 1; k >= 0; --k) {
        const ShownText& text = shown.texts[static_cast<size_t>(k)];
        if (!text.given()) continue;
        // The exe looks for the marks behind the text of the script's last language. An empty one's place is its length,
        // and the word in front of that (the zero at another text's end) taken for the length gives a zero as the marks.
        const int languages = std::clamp<int>(machine().dialect().languages, 1, static_cast<int>(text.text.size()));
        // (Without lengths, LITBUS_WIN32.exe 0x4977c0, an empty text has its marks like any other.)
        if (!machine().dialect().plainTexts && text.text[static_cast<size_t>(languages - 1)].empty()) break;
        const MessageMarks marks = marksBehind(text);
        if (marks.wait || !marks.cont) break;
        from = k;
    }
    return from;
}

uint8_t Context::markByteBehind(const ShownText& text) const {
    const ScriptFile* const from = text.script ? text.script.get() : script().get();
    if (!text.given() || !from) return 0;
    const Bytes& data = from->data();
    const auto word = [&](size_t at) -> int32_t {
        if (at + 2 > data.size()) fail("a text's place lies outside of its script");
        return static_cast<int16_t>(data[at] | data[at + 1] << 8);
    };
    // As long as a text is with its length and the zero at its end.
    const auto past = [&](size_t at) {
        const int32_t count = word(at);
        if (count == 0) return at + 2;
        return at + 2 + (count > 0 ? static_cast<size_t>(count) * 2 + 2 : static_cast<size_t>(-count) + 1);
    };
    size_t at = static_cast<size_t>(text.offset);
    if (machine().dialect().plainTexts) {  // no lengths: up to the zero behind each
        for (int i = 0; i < std::max(1, machine().dialect().languages); ++i) {
            while (word(at) != 0) at += 2;
            at += 2;
        }
        return at < data.size() ? data[at] : uint8_t{0};
    }
    // The place is the text itself or, when it begins with a zero, its length.
    if (word(at) != 0) {
        if (at < 2) fail("a text's place lies outside of its script");
        at -= 2;
    }
    for (int i = 0; i < std::max(1, machine().dialect().languages); ++i) at = past(at);
    // The exe looks at one byte only, wherever it is.
    return at < data.size() ? data[at] : uint8_t{0};
}

void Context::emptyTexts() {
    for (ShownText& t : shown.texts) t = {};
}

void Context::endBlock() {
    emptyTexts();
    shown.what = ShownBlock::kNothing;
    shown.index = shown.windowFrom = 0;
    shown.jumpedTo = -1;
    voice = 0;
    blockWaited = false;
    variables.write(kVarVoiceLeast, -1);
    for (int i = 0; i < rules_.sceneWordCount; ++i) variables.write(rules_.sceneWords + i, 0);
    ++endedBlocks;
}

int32_t Context::nextTextNumber() const {
    if (!notAtEnd || !script()) return -1;
    const int32_t at = next < 0 ? position : next;
    if (at >= script()->size()) return -1;
    const ScriptInstruction i = script()->at(at);
    return i.hasTextNumber() ? static_cast<int32_t>(i.textNumber) : -1;
}

void Context::holdFor(int32_t frames, bool withPicture) {
    running = false;
    waits.skipSwitch = 0;
    if (frames == -1) {
        notAtEnd = false;
    } else if (withPicture) {
        waits.pictureFrames = frames + waits.frames;
        waits.frames = 0.0;
    } else {
        waits.frames = frames;
    }
}

int32_t& Context::taskValue(size_t place) {
    if (place >= taskValues.size()) taskValues.resize(place + 1, 0);
    return taskValues[place];
}

}  // namespace nyan::luca

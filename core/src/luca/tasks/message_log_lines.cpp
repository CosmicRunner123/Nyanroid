#include "nyan/luca/tasks/message_log.hpp"

// The message log's text (Kanon.exe 0x1400387b0 to 0x14003e520): see message_log.hpp. Addresses are Kanon.exe's unless
// another exe is named.
//
// The exes index the lines of the text here by their place in the store (lines + n * 0xd8) as often as by their number
// from the oldest (ringStart + n, wrapped). Both are kept as they are: rawLine() is the first, Text::line() and
// lineUser() the second. They are the same line as long as the log holds fewer lines than its store (3000).

#include <algorithm>
#include <cmath>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"

namespace nyan::luca {

namespace {

// TextLine::user[0], see message_log.hpp.
constexpr int kChosenMark = -2;  // the choice the player made
constexpr int kBoxMark = -1;     // a line in a box of its own

// ShownBlock::what of a text that stands in a box of its own. Nothing in context.hpp names it.
constexpr int32_t kBoxedText = 102;

constexpr char16_t kLowLine = 0xff3f;  // Kanon.exe 0x1404846c8: an empty line

char16_t lower(char16_t c) { return c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c + 0x20) : c; }

// The text goes on with `word` here; A to Z count as a to z, on both sides (written out in 0x14003a740 for every word).
bool goesOnWith(std::u16string_view text, size_t at, std::u16string_view word) {
    if (at > text.size() || text.size() - at < word.size()) return false;
    for (size_t i = 0; i < word.size(); ++i) {
        if (lower(text[at + i]) != lower(word[i])) return false;
    }
    return true;
}

// The exe's pattern 0x1404846a0, "$S\\(.*\\)" + U+FF3F + "$S\\(\\)", looked for at `at` only: a blank in a size of its
// own, which the scripts put in front of a paragraph. Returns where it ends, 0 = it isn't there. The exe hands it to its
// regex functions (0x1400b40a0 for UTF-16, 0x1400bb7f0 for UTF-8); this gave the same end as 0x1400b40a0 for 200000 random
// strings: the shortest match, a "." takes line ends too, letters in either case.
size_t sizedBlankEnd(std::u16string_view text, size_t at) {
    static constexpr std::u16string_view kOpen = u"$s(";
    static constexpr std::u16string_view kClose = u")\uff3f$s()";
    if (!goesOnWith(text, at, kOpen)) return 0;
    for (size_t i = at + kOpen.size(); i < text.size(); ++i) {
        if (goesOnWith(text, i, kClose)) return i + kClose.size();
    }
    return 0;
}

// One line end at `at`: the first of "\r\n", "\n\r", "$d", "\r", "\n" (0x1404846b4, b8, bc). Moves `at` behind it.
bool passLineEnd(std::u16string_view text, size_t& at, const MessageLogLinesRules& rules) {
    // CARTAGRA.exe 0x1400445c0 tries "$n" right behind "$d" in both places (after the sized blank and after spaces); no
    // other word begins as it does, so its place in the order makes no difference.
    if (rules.newLineTagEndsLine && goesOnWith(text, at, u"$n")) {
        at += 2;
        return true;
    }
    for (const std::u16string_view word : {std::u16string_view(u"\r\n"), std::u16string_view(u"\n\r"), std::u16string_view(u"$d"),
                                           std::u16string_view(u"\r"), std::u16string_view(u"\n")}) {
        if (goesOnWith(text, at, word)) {
            at += word.size();
            return true;
        }
    }
    return false;
}

// Where an entry's text begins once its empty lines are dropped (in 0x14003a740, 0x14003a9f0 to 0x14003c740): a line that
// holds nothing but the sized blank, or nothing but spaces (U+3000 and U+0020), goes with its line end. A sized blank or
// spaces that no line end follows stay.
size_t pastBlankLines(std::u16string_view text, const MessageLogLinesRules& rules) {
    size_t at = 0;
    while (at < text.size()) {
        const size_t start = at;
        if (const size_t end = sizedBlankEnd(text, at); end != 0) {
            size_t behind = end > at ? end : at;
            if (passLineEnd(text, behind, rules)) {
                at = behind;
                continue;
            }
        }
        size_t behind = start;
        for (bool more = true; more;) {
            while (goesOnWith(text, behind, u"\u3000")) ++behind;
            more = goesOnWith(text, behind, u" ");
            if (more) ++behind;
        }
        if (!passLineEnd(text, behind, rules)) break;
        at = behind;
    }
    return at;
}

// Written out by the exe wherever a fader is set at once. CARTAGRA.exe also forgets a fall that waits (its +0x54 and +0x58,
// 0x140042490 and others), as with every fader it sets.
template <typename T>
void putAt(Fader<T>& fader, T value, const MotionRules& rules) {
    fader.put(value);
    if (rules.newFadesDropKeep) fader.forgetFall();
}

}  // namespace

MessageLogLinesRules messageLogLinesRulesFor(LucaGame game) {
    MessageLogLinesRules rules;
    switch (game) {
        case LucaGame::KousaiToshi:  // KOUSAI_TOSHI.exe 0x1400704d0, 0x14006f1f0
            rules.newLineTagEndsLine = true;
            rules.lastLineWithoutGlyphsGoes = true;
            rules.taskChoiceAsksUndo = true;
            break;
        case LucaGame::Cartagra:
            rules.newLineTagEndsLine = true;
            rules.lastLineWithoutGlyphsGoes = true;
            rules.returnLooksAtMouse = true;
            rules.taskChoiceAsksUndo = true;
            break;
        case LucaGame::Lunaria:
        case LucaGame::SnowGlobe:  // planetarian_SnowGlobe.exe 0x14003b550, 0x14003c5f0
        case LucaGame::Air:
            rules.returnLooksAtMouse = true;
            break;
        case LucaGame::Harmonia: rules.undoMarkAlone = rules.soundingMarkAlone = true; break;
        case LucaGame::Kanon:
            break;
        case LucaGame::Loopers:
            // guess: as LUNARiA.exe, the oldest; LOOPERS.exe has another class for its log. Not checked in LOOPERS.exe,
            // whose code can't be read.
            rules.returnLooksAtMouse = true;
            break;
        case LucaGame::SummerPocketsRB:
        case LucaGame::LittleBusters:  // not asked: its log is EarlyMessageLog
        case LucaGame::Unknown:
            // guess: as Kanon.exe, the nearest in time. Not checked in SummerPocketsRB.exe, whose code can't be read.
            break;
    }
    return rules;
}

// A line by its place in the store. The exe reads whatever stands there; beyond the store this gives an empty line.
const TextLine& MessageLog::rawLine(int place) const {
    static const TextLine none;
    const std::vector<TextLine>& lines = text_.ring();
    return place >= 0 && static_cast<size_t>(place) < lines.size() ? lines[static_cast<size_t>(place)] : none;
}

const TextLine& MessageLog::numberedLine(int number) const {
    int place = text_.ringStart + number;
    if (place >= text_.maxLines) place -= text_.maxLines;
    return rawLine(place);
}

// The scroll fader's value, after its step of this frame if nobody has stepped it yet (0x14003e730, and written out in
// many places).
float MessageLog::scrollNow() {
    text_.scroll.look(engine_.motion, engine_.motionRules);
    return text_.scroll.value();
}

void MessageLog::putScroll(float line) { putAt(text_.scroll, line, engine_.motionRules); }

// The last line of the entry that `line` belongs to: the one in front of the next entry's first line (TextLine::rubyFull,
// +0x1d, which buildLines() sets on each entry's first line). Written out in 0x1400387b0 and 0x140039150.
int MessageLog::entryEnd(int line) const {
    while (line < text_.lineCount && !rawLine(line + 1).rubyFull) ++line;
    return line;
}

// Slot 68, Kanon.exe 0x1400387b0 (CARTAGRA.exe 0x140042490, LUNARiA.exe 0x140039c80): the language of the texts has
// changed. The whole text is laid out anew, and scrolled so that the chosen entry, if it was on show, or else the entry at
// the top stands where it stood.
void MessageLog::onLanguageChange() {
    const float top = scrollNow();
    const float chosen = chosenLine_;
    const int oldSpacing = text_.lineSpacing;
    const int oldSize = text_.baseSize;
    const int chosenEntry = text_.lineUser(static_cast<int>(chosen), 1);

    // The last line that begins on the screen.
    int last = static_cast<int>(scrollTo_);
    {
        float y = static_cast<float>(text_.lineTop(last));
        if (last + 1 < text_.lineCount) {
            const float bottom = static_cast<float>(text_.y + text_.height);
            int line = last;
            do {
                const TextLine& l = rawLine(line);
                last = line;
                if (bottom <= (static_cast<float>(text_.lineHeight(l)) + y) - 1.0f) break;
                last = line + 1;
                y = y + static_cast<float>(text_.lineHeight(l) + text_.lineSpacing);
                line = last;
            } while (line + 1 < text_.lineCount);
        }
    }

    // What is to stay in place: the chosen entry (topEntry -1) or the entry at the top.
    int topEntry = -1;
    bool chooseTop = false;
    if (!(0.0f <= chosenLine_ && static_cast<float>(static_cast<int>(scrollTo_)) <= chosenLine_ &&
          chosenLine_ <= static_cast<float>(last))) {
        int line = static_cast<int>(scrollNow());
        topEntry = rawLine(0).user[1];
        for (; line > 0; --line) {
            if (rawLine(line).rubyFull) {
                topEntry = rawLine(line).user[1];
                break;
            }
        }
        chooseTop = true;
    }

    text_.clear();
    // (0x140162720 gives the text its store again, which our clear() keeps.)
    buildLines();

    if (topEntry < 0) {
        for (int i = 0; i < text_.lineCount; ++i) {
            if (chosenEntry == rawLine(i).user[1]) {
                chosenLine_ = static_cast<float>(i);
                break;
            }
        }
        // As many lines above it as before, counted in the old line height.
        putScroll(chosenLine_ - (static_cast<float>(oldSpacing + oldSize) * (chosen - top)) /
                                    static_cast<float>(text_.baseSize + text_.lineSpacing));
    } else {
        for (int i = 0; i < text_.lineCount; ++i) {
            if (topEntry == rawLine(i).user[1]) {
                putScroll(static_cast<float>(i));
                break;
            }
        }
    }
    if (scrollNow() < 0.0f) putScroll(0.0f);
    if (static_cast<float>(bottomLine_) < scrollNow()) putScroll(static_cast<float>(bottomLine_));
    scrollTo_ = scrollNow();
    if (chooseTop) chosenLine_ = scrollNow();

    // The last line that stands on the screen whole, with the room an entry has above it.
    int lastWhole = static_cast<int>(scrollTo_);
    {
        float y = 0.0f;
        if (!text_.ring().empty())
            y = static_cast<float>(static_cast<int>(static_cast<float>(numberedLine(lastWhole).y + text_.y) - text_.scrollPixels()));
        if (lastWhole + 1 < text_.lineCount) {
            const float bottom = static_cast<float>(text_.y + text_.height);
            const float halfGap = static_cast<float>(here(gap_) / 2);
            int next = lastWhole + 1;
            do {
                const TextLine& l = rawLine(lastWhole);
                if (bottom <= static_cast<float>(text_.lineHeight(l)) + y + static_cast<float>(here(above_)) + halfGap) break;
                ++lastWhole;
                ++next;
                y = y + static_cast<float>(text_.lineHeight(l) + text_.lineSpacing);
            } while (next < text_.lineCount);
        }
    }

    // The chosen entry ends below that: the text scrolls up until it is there.
    const int chosenEnd = entryEnd(static_cast<int>(chosenLine_));
    if (lastWhole < chosenEnd) {
        const float at = scrollNow();
        int line = static_cast<int>(at);
        float whole = 0.0f;
        if (std::modf(at, &whole) != 0.0f) ++line;
        const int to = line - lastWhole + chosenEnd;
        text_.scroll.glide(static_cast<float>(to <= bottomLine_ ? to : bottomLine_), 0, 0);
    }

    // The first two pointers have done their work (0x1402a6970, written out).
    engine_.input->pointers.use(0);
    engine_.input->pointers.use(1);

    // The line whose voice sounds has another number now.
    if (playing_ >= 0) {
        for (int i = 0; i < text_.lineCount; ++i) {
            if (kFirstVoice - text_.lineUser(i, 0) == nextPlaying_) {
                playingLine_ = static_cast<float>(i);
                break;
            }
        }
    }
}

// ---- laying out the history -----------------------------------------------------------------------------------------

// The sizes an entry's text has. Written out in 0x14003a740 for each kind of entry.
void MessageLog::lookForEntries() {
    entry_.baseSize = here(textSize_);
    entry_.size = here(textSize_);
    entry_.baseSpacing = here(textSpacing_);
    entry_.lineSpacing = here(lineSpacing_);
}

void MessageLog::markHead(TextLine& line) {
    line.rubyFull = true;
    line.above = static_cast<int8_t>(here(gap_));
    line.height = static_cast<int16_t>(line.height + static_cast<int16_t>(here(gap_)));
}

void MessageLog::frameLine(TextLine& line) {
    line.style = (line.styleColour >> 24) != 0 ? Text::kWideOutline : Text::kPlain;
    line.styleColour = boxColour2_;
    line.ownShadow = -1;
}

// The exe's lists hold 0x10000 voices; it doesn't look whether one more fits.
void MessageLog::addVoice(int16_t gap, int32_t voice) {
    const size_t at = static_cast<size_t>(voiceCount_);
    if (voiceCount_ < 0 || at >= voices_.size()) fail("Luca System: the message log has more voices than its list holds");
    if (at < voiceGaps_.size()) voiceGaps_[at] = gap;
    voices_[at] = voice;
    ++voiceCount_;
}

// The items of a SELECT's text, those with a false condition too (the last argument at Kanon.exe 0x14003af28 is 0).
bool MessageLog::choiceTexts(std::array<std::u16string, 16>& items, const std::u16string& text, Context& entry) {
    return splitChoice(items, text, [&](std::u16string_view e) { return entry.evaluate(e); }, false) != 0;
}

// A MESSAGE or a LOG_BEGIN (ShownBlock::what 1 or 2). In 0x14003a740, 0x14003a9a0 to 0x14003cb90. Returns the first of its
// lines in `entry_`, -1 if it leaves none.
int MessageLog::layOutMessage(Context& entry, int number, bool newest, int& glyphsBefore) {
    const size_t lang = static_cast<size_t>(language());  // (the exe takes [0x140514d64] as it is)
    const int firstNew = entry_.lineCount;
    lookForEntries();
    entry_.baseColour = titleColour_;
    entry_.fullScreen = false;
    entry_.noCentreTag = false;
    entry_.newLine = 0;
    // In Japanese and Chinese. planetarian_SnowGlobe.exe 0x14003c5f0: in Japanese and its third language, Simplified Chinese.
    const int spoken = static_cast<int>(engine_.language);
    entry_.wrappedAlign = spoken == 0 || spoken == (engine_.game == LucaGame::SnowGlobe ? 3 : 2) ? 3 : 0;

    ShownBlock& shown = entry.shown;
    const auto textOf = [&](int k) -> const std::u16string& {
        static const std::u16string none;
        return k >= 0 && k < ShownBlock::kTexts ? shown.texts[static_cast<size_t>(k)].text[lang] : none;
    };

    // A block whose texts stay in the window: the entry begins where the block does, with the texts that went on from one
    // to the next (mark "cont" without "wait").
    int from = 0;
    if (entry.read(kVarNoHistory) != 0) {
        from = entry.firstOfRun();
        if (from < 0) return -1;
    }
    if (textOf(from).empty()) return -1;

    std::u16string_view first = textOf(from);
    if (skipsBlankLines_) first.remove_prefix(pastBlankLines(first, messageLogLinesRulesFor(engine_.game)));
    const char16_t lead = first.empty() ? u'\0' : lower(first[0]);

    // One past the last text of the entry.
    int upTo;
    if (newest) {
        upTo = shown.index + 1;
    } else {
        upTo = from;
        for (int k = from; k < ShownBlock::kTexts; ++k) {
            if (shown.index < k && shown.texts[static_cast<size_t>(k)].text[0].empty()) break;
            ++upTo;
        }
    }
    if (upTo > ShownBlock::kTexts) upTo = ShownBlock::kTexts;

    // Its voices: each text's own (the word in front of its length in the script), or the message's.
    int voiceOf = 0;
    if (0 < entry.voice) {
        voiceOf = voiceCount_;
        int16_t gap = static_cast<int16_t>(entry.read(kVarVoiceLeast));
        if (gap < 0) gap = static_cast<int16_t>(engine_.style->voiceGap);
        for (int k = from; k < upTo; ++k) {
            const ShownText& text = shown.texts[static_cast<size_t>(k)];
            if (text.text[0].empty() || text.offset < 4 || !entry.script()) continue;
            const Bytes& data = entry.script()->data();
            const size_t at = static_cast<size_t>(text.offset) - 4;
            if (at + 2 > data.size()) continue;
            const uint16_t voice = static_cast<uint16_t>(data[at] | data[at + 1] << 8);
            if (static_cast<int16_t>(voice) != 0) addVoice(gap, voice);
        }
        if (voiceOf == voiceCount_) addVoice(gap, entry.voice);
        addVoice(gap, 0);
    }

    int firstLine = firstNew;
    if (lead == u'@' || 0 < voiceOf) {
        // Words somebody says.
        if (0 < voiceOf) {
            // (The exe also sets the byte cText +0x2df of `entry_`, 0x14003cb04; nothing reads it.)
            entry_.noCentreTag = true;
        }
        for (int k = from; k < upTo; ++k) {
            if (k == from) {
                entry_.lineIndent = entry_.indent;
                entry_.setText(first, 0);
            } else {
                entry_.setText(textOf(k), -1);
            }
        }
        entry_.newLine = 0;
        // Three lines at least, unless the message has the mark "log" or stays in the window.
        const int missing = (firstNew - entry_.lineCount) + 3;
        if (!entry.marks.log && entry.read(kVarNoHistory) == 0) {
            for (int i = 0; i < missing; ++i) entry_.setText(std::u16string_view(&kLowLine, 1), 0);
        }
        entry_.wrapped = false;
        for (int i = firstNew; i < entry_.lineCount; ++i) entry_.lines_[static_cast<size_t>(i)].user[0] = kFirstVoice - voiceOf;
    } else {
        // What stood in the window before is laid out first, so that the entry's own lines break as they did there; those
        // lines are not taken over.
        if (entry.read(kVarNoHistory) != 0 && from != 0) {
            for (int k = 0; k < from; ++k) entry_.setText(textOf(k), -1);
            entry_.newLine = 1;
            glyphsBefore = entry_.glyphTotal;
            firstLine = entry_.lineCount;
        }
        for (int k = from; k < upTo; ++k) {
            shown.pageFrom = k;
            entry_.setText(k == from ? first : std::u16string_view(textOf(k)), -1);
        }
        if (entry_.wrapped && entry_.lineCount > 0) {
            // A last line that is empty because the one before it was full.
            const TextLine& last = entry_.lines_[static_cast<size_t>(entry_.lineCount - 1)];
            if ((messageLogLinesRulesFor(engine_.game).lastLineWithoutGlyphsGoes && last.glyphs == 0) ||
                (last.forcedWidth == 0 && last.width == 0)) {
                --entry_.lineCount;
            }
        }
        entry_.wrapped = false;
        if (titlesOnly_ && entry.read(kVarNoHistory) == 0) {
            const int missing = (firstLine - entry_.lineCount) + 3;
            for (int i = 0; i < missing; ++i) entry_.setText(std::u16string_view(&kLowLine, 1), 0);
        }
    }

    const size_t lines = entry_.lines_.size();
    if (static_cast<size_t>(firstLine) < lines) markHead(entry_.lines_[static_cast<size_t>(firstLine)]);
    // Ruby above the first line of the words (the second line, if the first is the speaker's name).
    const size_t words = static_cast<size_t>(firstLine + (lead == u'@' ? 1 : 0));
    if (words < lines) entry_.lines_[words].rubyHalf = 1;
    const int32_t canReturn =
        entry.marks.undo || (!messageLogLinesRulesFor(engine_.game).undoMarkAlone && entry.read(kVarRunsBehindDialogs) != 0) ? 1 : 0;
    for (int i = firstLine; i < entry_.lineCount; ++i) {
        TextLine& line = entry_.lines_[static_cast<size_t>(i)];
        line.user[1] = number;
        line.user[2] = canReturn;
    }
    return firstLine;
}

// A text of kind 102: one text in a box. In 0x14003a740, 0x14003cb9a to 0x14003cbcb.
int MessageLog::layOutTitle(Context& entry, int number) {
    const int first = entry_.lineCount;
    lookForEntries();
    entry_.baseColour = boxColour_;
    entry_.setText(entry.shown.texts[0].text[static_cast<size_t>(language())], 0);
    TextLine& line = entry_.lines_[static_cast<size_t>(first)];
    line.rubyFull = true;
    frameLine(line);
    line.above = static_cast<int8_t>(here(gap_));
    line.height = static_cast<int16_t>(line.height + static_cast<int16_t>(here(gap_)));
    line.user[0] = kBoxMark;
    line.user[1] = number;
    line.user[2] = 1;
    return first;
}

// A choice made by a task (ShownBlock::kChoiceOfTask): the task writes its lines itself (slot 81). In 0x14003a740,
// 0x14003cbd0 to 0x14003cd5c. Returns -1 if it leaves no lines to take.
int MessageLog::layOutTaskLines(Context& entry, int number) {
    const int count = static_cast<int>(engine_.tasks->scriptTasks().size());
    if (!(0 < entry.taskNumber && entry.taskNumber <= count)) return -1;
    const int first = entry_.lineCount;
    entry_.noCentreTag = false;
    lookForEntries();
    const int other = entry.otherTaskNumber;
    Task* const task = engine_.tasks->byScriptNumber(other == 0 || count < other ? entry.taskNumber : other);
    if (task != nullptr) task->writeLog(entry_, entry, static_cast<int>(engine_.language));

    entry_.lines_[static_cast<size_t>(first)].rubyFull = true;
    int lastVoice = 0;
    for (int i = first; i < entry_.lineCount; ++i) {
        TextLine& line = entry_.lines_[static_cast<size_t>(i)];
        const int32_t voice = line.user[0];
        if (voice != 0 && voice != lastVoice) {
            // (No gap is written for these two places of the list.)
            const int at = voiceCount_;
            addVoice(at >= 0 && static_cast<size_t>(at) < voiceGaps_.size() ? voiceGaps_[static_cast<size_t>(at)] : int16_t{0}, voice);
            lastVoice = voice;
            line.user[0] = kFirstVoice - at;
            const int end = voiceCount_;
            addVoice(end >= 0 && static_cast<size_t>(end) < voiceGaps_.size() ? voiceGaps_[static_cast<size_t>(end)] : int16_t{0}, 0);
        }
        if (line.rubyFull) {
            line.above = static_cast<int8_t>(here(gap_));
            line.height = static_cast<int16_t>(line.height + static_cast<int16_t>(here(gap_)));
        }
        line.user[1] = number;
        line.user[2] = !messageLogLinesRulesFor(engine_.game).taskChoiceAsksUndo || entry.marks.undo ? 1 : 0;
    }
    if (lastVoice == 0) entry_.lines_[static_cast<size_t>(first)].user[0] = kBoxMark;
    return first;
}

// The item the player chose of a SELECT (a state of the history holds ShownBlock::kChoice; its item counts). In
// 0x14003a740, 0x14003ce3c to 0x14003cd62.
int MessageLog::layOutChoice(Context& entry, int number, int item) {
    const int first = entry_.lineCount;
    lookForEntries();
    entry_.baseColour = boxColour_;
    std::array<std::u16string, 16> items;
    if (!choiceTexts(items, entry.shown.texts[0].text[static_cast<size_t>(language())], entry)) return first;
    if (item < 0 || item > 15) return first;  // (the exe takes whatever stands there)
    entry_.setText(items[static_cast<size_t>(item)], 0);
    TextLine& line = entry_.lines_[static_cast<size_t>(first)];
    frameLine(line);
    markHead(line);
    line.user[0] = kChosenMark;
    for (int i = first; i < entry_.lineCount; ++i) entry_.lines_[static_cast<size_t>(i)].user[1] = number;
    return first;
}

// The lines of `entry_` from `first` on go in front of the text's lines: the store is filled from its end. In 0x14003a740,
// 0x14003cd62 to 0x14003d05d. The exe lets `entry_` write its characters into the text's own store (0x1401628e0); here they
// are copied over, and the lines that are not taken over leave no characters there.
void MessageLog::takeEntryLines(int first, int glyphsBefore) {
    const int count = entry_.lineCount - first > 0 ? entry_.lineCount - first : 0;
    // (The exe doesn't look whether they fit; its store holds 3000 lines.)
    if (text_.lineCount + count > text_.maxLines) fail("Luca System: the message log has more lines than its text holds");

    text_.lineCount += count;
    const int slot = text_.maxLines - text_.lineCount;
    text_.slot = slot;
    for (int i = 0; i < count; ++i) {
        const size_t from = static_cast<size_t>(first + i);
        const size_t to = static_cast<size_t>(slot + i);
        TextLine line = entry_.lines_[from];
        if (line.placed) {
            const size_t glyphs = static_cast<size_t>(line.glyphs > 0 ? line.glyphs : 0);
            size_t& next = text_.TextLayout::next_;
            if (text_.pool_.size() < next + glyphs) text_.pool_.resize(next + glyphs + 0x400);
            for (size_t g = 0; g < glyphs; ++g) text_.pool_[next + g] = entry_.pool_[line.first + g];
            line.first = next;
            next += glyphs;
            if (next >= static_cast<size_t>(text_.capacity_)) next = 0;
        }
        text_.lines_[to] = line;
        text_.startX[to] = entry_.startX[from];
        text_.nameCount[to] = entry_.nameCount[from];
    }
    text_.widest = entry_.widest;
    text_.glyphTotal += entry_.glyphTotal - glyphsBefore;
    text_.ringStart = text_.slot;
    chosenLine_ = -1.0f;

    // Until the page is full the lines get their places at once, so that it can be shown.
    if (lines_ != Lines::PageReady) {
        int y = 0;
        for (int i = 0; i < text_.lineCount; ++i) {
            TextLine& line = text_.lines_[static_cast<size_t>(text_.ringStart + i)];
            line.y = y;
            y += text_.lineHeight(line) + text_.lineSpacing;
        }
        if (text_.height <= y) lines_ = Lines::PageReady;
    }
    setBottomLine();
}

// The text is scrolled to its end. Written out twice in 0x14003a740.
void MessageLog::setBottomLine() {
    const int bottom = text_.firstLineToFit(here(gap_) / 2 + here(above_));
    text_.bar.firstLine = bottom;
    bottomLine_ = bottom;
    scrollTo_ = static_cast<float>(bottom);
    text_.scroll.glide(static_cast<float>(bottom), 0, 0);
}

void MessageLog::placeLines(int from) {
    int y = 0;
    for (int i = from; i < text_.lineCount; ++i) {
        TextLine& line = text_.lines_[static_cast<size_t>(text_.ringStart + i)];
        line.y = y;
        y += text_.lineHeight(line) + text_.lineSpacing;
    }
}

// Kanon.exe 0x14003a740 (CARTAGRA.exe 0x1400445c0, LUNARiA.exe 0x14003bcd0, AIR.exe 0x14003ade0). From the newest entry of
// the history to the oldest: the entry's state is read into `context_`, its text is laid out in `entry_` with the look of
// its kind, and its lines go in front of the lines the text has. `lines_` is PageReady as soon as they fill the box.
void MessageLog::buildLines() {
    text_.width = text_.indent + here(lineWidth_);
    text_.lineSpacing = here(lineSpacing_);
    text_.closeKeep = here(closeKeep_);
    text_.commaKeep = here(commaKeep_);
    lines_ = Lines::Building;

    Script& script = engine_.script();
    context_ = std::make_unique<Context>(script.context());  // 0x14003de70
    contextOf_ = -1;
    contextPart_ = 0;
    voiceCount_ = 1;
    const int newest = script.history.count;  // [0x140b9f698]
    text_.slot = text_.maxLines;
    // (The exe also sets the text's +0x22c to 0; nothing reads it.)

    int glyphsBefore = 0;
    for (int at = newest; at >= 0; --at) {
        if (at != contextOf_) {
            if (!script.readHistoryEntry(*context_, at)) continue;
            contextOf_ = at;
        }
        Context& entry = *context_;
        if (entry.position < 0) continue;

        // The entry's text is laid out as the main text is, with the main text's marks and widths.
        entry_.values = context_.get();  // 0x14003a931. (The byte +0x2df that is cleared here is not in text_layout.hpp.)
        entry_.widest = text_.widest;
        entry_.rubyOverhang = text_.rubyOverhang;
        entry_.language = static_cast<int>(engine_.language);
        entry_.width = here(lineWidth_) + entry_.indent;
        entry_.afterMark = text_.afterMark;

        int32_t what = entry.shown.what;
        if (&entry != &script.context() && what == ShownBlock::kChoice) what = ~entry.choice.item;
        const int number = newest - at;
        int first = 0;
        bool take = true;
        if (what == ShownBlock::kMessage || what == ShownBlock::kLogLine) {
            first = layOutMessage(entry, number, at == newest, glyphsBefore);
            // (The exe leaves what was laid out in `entry_` then, until the next entry is cleared away.)
            if (first < 0) continue;
        } else if (what == kBoxedText) {
            first = layOutTitle(entry, number);
        } else if (what == ShownBlock::kChoiceOfTask) {
            first = layOutTaskLines(entry, number);
            if (first < 0) first = 0, take = entry_.lineCount != 0;
        } else if (what < 0) {
            first = layOutChoice(entry, number, ~what);
        }

        if (take && entry_.lineCount != 0) {
            takeEntryLines(first, glyphsBefore);
            glyphsBefore = 0;
        }
        entry_.clear();
        if (at == 0) break;
        builderPause();  // here the exe leaves its critical section (message_log.cpp: the builder gives the frame back)
    }

    // The store is full from its end: the oldest line becomes line 0 (the exe moves the pointer to its lines).
    std::rotate(text_.lines_.begin(), text_.lines_.begin() + text_.ringStart, text_.lines_.end());
    text_.slot = 0;
    text_.ringStart = 0;
    linesReady_ = text_.lineCount;
    placeLines(0);
    setBottomLine();
    chosenLine_ = -1.0f;

    // The chosen entry is the last one that stands on the screen whole.
    int line = static_cast<int>(scrollTo_);
    {
        float whole = 0.0f;
        const float part = std::modf(scrollTo_, &whole);
        const int spacing = text_.lineSpacing;
        float y = -part * static_cast<float>(text_.lineHeight(rawLine(line)) + spacing);
        const float bottom = static_cast<float>(text_.height);
        // (The exe doesn't stop at the last line: with a text that ends above the box's bottom it goes on into whatever
        // follows its store, and comes back from there to the nearest first line of an entry.)
        while (line + 1 < text_.lineCount && (static_cast<float>(text_.lineHeight(rawLine(line))) + y) - 1.0f < bottom) {
            y = y + static_cast<float>(text_.lineHeight(rawLine(line)) + spacing);
            ++line;
        }
    }
    while (line > 0 && !rawLine(line).rubyFull) --line;
    chosenLine_ = static_cast<float>(line);

    entry_.values = nullptr;
    context_.reset();  // 0x140180ca0
}

// Kanon.exe 0x140039110.
void MessageLog::drawHidden() {
    const bool before = pageOpen_;
    pageOpen_ = true;
    pageDrawnHidden_ = true;
    drawPage();
    pageOpen_ = before;
}

// Kanon.exe 0x140039150 (CARTAGRA.exe 0x140042e90): asked while the text may still be scrolling, so it is answered for
// the place it scrolls to.
bool MessageLog::chosenIsSeen() {
    // The first line that doesn't stand on the screen whole. (Here the exe leaves the line spacing out.)
    int below = static_cast<int>(scrollTo_);
    {
        float y = static_cast<float>(text_.lineTop(below));
        const float bottom = static_cast<float>(text_.y + text_.height);
        if ((static_cast<float>(text_.lineHeight(rawLine(below))) + y) - 1.0f < bottom) {
            do {
                y = y + static_cast<float>(text_.lineHeight(rawLine(below)));
                ++below;
                if (text_.lineCount <= below) break;
            } while ((static_cast<float>(text_.lineHeight(rawLine(below))) + y) - 1.0f < bottom);
        }
    }

    int top = static_cast<int>(scrollNow());
    text_.scroll.look(engine_.motion, engine_.motionRules);
    if (text_.scroll.busy()) top = static_cast<int>(text_.scroll.to);
    const int chosenEnd = entryEnd(static_cast<int>(chosenLine_));

    const Fader<float> kept = text_.scroll;  // 0x14003da70
    text_.scroll.put(static_cast<float>(top));
    const int chosenTop = text_.lineTop(static_cast<int>(chosenLine_));
    const bool seen = (chosenTop <= text_.y + text_.height && 0.0f <= chosenLine_ && top <= chosenEnd &&
                       chosenLine_ <= static_cast<float>(below)) ||
                      outside_;
    text_.scroll = kept;
    return seen;
}

// Kanon.exe 0x140039470 (CARTAGRA.exe 0x1400431e0): the hint for the voice is grey unless the chosen entry is on the screen
// and has one, the hint for going back unless it is on the screen and can be gone back to; then both rows are drawn where
// the page stands.
void MessageLog::drawHints() {
    if (!text_.hasText()) return;
    const int voice = text_.lineUser(static_cast<int>(chosenLine_), 0);
    const bool seen = chosenIsSeen();

    const GuideButtons::State play = !seen || kFirstVoice - voice < 1 ? GuideButtons::kGrey : GuideButtons::kUsable;
    hints_.setState(0, play);
    hints2_.setState(0, play);

    // An entry of the history the game can go back to, or a choice the player made. (chosenCanBeReturnedTo() doesn't ask
    // for the entry's number.)
    bool back = seen && hasHistory_ != 0;
    if (back) {
        const int line = static_cast<int>(chosenLine_);
        back = (text_.lineUser(line, 1) != 0 && text_.lineUser(line, 2) != 0) || text_.lineUser(line, 0) == kChosenMark;
    }
    hints_.setState(1, back ? GuideButtons::kUsable : GuideButtons::kGrey);
    hints2_.setState(1, back ? GuideButtons::kUsable : GuideButtons::kGrey);

    const float y = static_cast<float>(((pageY_ - guide_.bottomMargin) - guide_.lineHeight) + height);
    putAt(hints_.place.y, y, engine_.motionRules);
    putAt(hints2_.place.y, y, engine_.motionRules);
    hints_.draw(0xff);
    hints2_.draw(0xff);
}

// Where a line stands on the screen now. Written out in 0x140039750 (0x14016fff0 is the same with a check).
int MessageLog::topOf(const Text& text, const TextLine& line) {
    return static_cast<int>(static_cast<float>(line.y + text.y) - text.scrollPixels());
}

// Kanon.exe 0x140039750 (CARTAGRA.exe 0x1400434e0), the text's onScroll: called before the lines are drawn, with the line at
// the top and the box's height. For each line on show it finds the entry the line belongs to and draws the entry's box
// (0x14034fa20) once, at its first line or at the first line on show; an entry with voices gets its speaker's mark, whose
// place is kept in `marks_`; and the chosen entry gets its frame (0x14034fe60), once.
void MessageLog::drawBehindLines(Text& text, int scroll, int height) {
    if (marked_) return drawMarkedLines(text, scroll, height);
    constexpr float kPi = 3.1415927f;  // 0x1404a54c0, a float's pi as a double

    Input& input = *engine_.input;
    const bool mouse = input.device == Device::Mouse;
    const float bottomEdge = static_cast<float>(Task::height - topHeight_);
    outside_ = false;
    const bool mouseOnLines =
        mouse && !(input.mouse.x < static_cast<float>(touchX_) || static_cast<float>(touchWidth_ + touchX_) <= input.mouse.x ||
                   input.pointers[0].position.y < static_cast<float>(text_.y) ||
                   static_cast<float>(text_.height + text_.y) <= input.pointers[0].position.y ||
                   bottomEdge <= input.pointers[0].position.y);

    int alpha = 0xff;
    markCount_ = 0;
    marks_ = {};
    if (flashing_ == 0) {
        // The chosen entry's frame pulses once a second, unless the mouse is on the lines.
        const double since = engine_.clock->counter() - chosenAt_;
        if (0.0 <= since && !mouseOnLines)
            alpha = 0x80 - static_cast<int>(std::cos((since * static_cast<double>(kPi)) / 30.0) * -127.0);
    } else {
        alpha = static_cast<int>(static_cast<float>(flashing_ & 4) * 0.25f * 127.0f + 128.0f);
    }

    const auto place = [&text](int number) {
        int at = text.ringStart + number;
        while (text.maxLines <= at) at -= text.maxLines;
        return at;
    };
    const bool noLines = text.ring().empty();
    const std::vector<TextLine>& lines = text.ring();
    const auto raw = [&lines](int at) -> const TextLine& {
        static const TextLine none;
        return at >= 0 && static_cast<size_t>(at) < lines.size() ? lines[static_cast<size_t>(at)] : none;
    };

    float y = static_cast<float>(noLines ? 0 : topOf(text, raw(place(scroll))));
    bool first = true;
    bool chosenDrawn = false;
    int number = scroll;
    int at = place(scroll);
    while (y < static_cast<float>(text.y + height)) {
        const int count = text.lineCount;
        if (number == count) return;

        // The entry's first line.
        int entryFirst = at;
        for (int k = at; k > 0; --k) {
            if (raw(k).rubyFull) break;
            --entryFirst;
        }

        // Its height, the left end of its text, and whether it is the one that sounds or the chosen one.
        const int spacing = text.lineSpacing;
        const int lineY = static_cast<int>(y);
        int entryHeight = 0;
        int textLeft = 0;
        bool sounds = false;
        int chosenKind = 0;  // 1 without voices, 2 with
        for (int k = entryFirst;;) {
            const TextLine& l = raw(k);
            entryHeight += text.lineHeight(l) + spacing;
            if (const TextGlyph* glyphs = text.glyphs(l)) {
                // The first character that is no ruby. (The exe looks for it without an end.)
                int g = 0;
                while (g < l.glyphs && glyphs[g].ruby != 0) ++g;
                if (g < l.glyphs && glyphs[g].x < textLeft) textLeft = glyphs[g].x;
                if (static_cast<float>(k) == playingLine_) sounds = true;
                if (static_cast<float>(k) == chosenLine_) chosenKind = (l.user[0] < kFirstVoice ? 1 : 0) + 1;
            }
            ++k;
            if (!(k - text.ringStart < count && !raw(k).rubyFull)) break;
        }

        const int above = here(above_);
        const int gap = here(gap_);
        const TextLine& line = raw(at);
        const int voice = line.user[0];
        const int read = line.user[2];
        const bool begins = first || line.rubyFull;
        int boxHeight = (entryHeight - spacing) + above * 2;
        int boxY = lineY;
        const int boxX = text.x - above;
        const int boxWidth = text.width + above * 2;

        if (voice <= kFirstVoice) {
            if (begins) {
                boxHeight -= gap;
                const TextLine& head = raw(entryFirst);
                int wrapped = entryFirst;
                if (text.maxLines <= wrapped) wrapped -= text.maxLines;
                int top = noLines ? 0 : topOf(text, raw(wrapped));
                boxY = (gap - above) + top;
                int kind = 0;
                if (voice == kFirstVoice) {
                    kind = 1;
                } else {
                    // Ruby in the first line: the mark stands lower by its height.
                    if (head.rubyFull && !text.nameBeside && head.glyphs > 0) {
                        if (const TextGlyph* glyphs = text.glyphs(head)) {
                            for (int g = 0; g < head.glyphs; ++g) {
                                if (glyphs[g].ruby != 0) {
                                    top += engine_.style->rubySize;
                                    break;
                                }
                            }
                        }
                    }
                    const bool voiceGoesOn = engine_.sound->voice(0).busy() ||  // [0x140f45004]
                                             (playing_ + 1 >= 0 && static_cast<size_t>(playing_ + 1) < voices_.size() &&
                                              voices_[static_cast<size_t>(playing_ + 1)] != 0);
                    kind = sounds && voiceGoesOn ? 3 : 2;
                }
                const int markY = gap + top;
                drawEntryBox(boxX, boxY, boxWidth, boxHeight, kind, read);

                // The lit mark: of the chosen entry; with the mouse above the hints only while it is on a mark.
                bool lit = chosenKind != 0;
                if (mouse && input.mouse.y < bottomEdge && !(chosenKind != 0 && mouseOn_ == 1)) lit = false;
                if (kind == 3) {
                    speaker2_[1].setPlace(text.x, markY);
                    speaker_[1].setPlace(text.x, markY);
                    if (!messageLogLinesRulesFor(engine_.game).soundingMarkAlone) (lit ? speaker_[1] : speaker2_[1]).draw(0);
                    (lit ? speaker2_[1] : speaker_[1]).draw(0xff);
                    addMark(speaker_[1]);
                } else if (kind == 2) {
                    speaker2_[0].setPlace(text.x, markY);
                    speaker_[0].setPlace(text.x, markY);
                    (lit ? speaker2_[0] : speaker_[0]).drawRect();
                    addMark(speaker_[0]);
                }
            }
        } else if (voice == kChosenMark) {
            if (begins) {
                boxHeight -= gap;
                boxY = (gap - above) + text.lineTop(entryFirst - text.ringStart);
            }
            drawEntryBox(boxX, boxY, boxWidth, boxHeight, 4, read);
        } else {
            int wrapped = entryFirst;
            if (text.maxLines <= wrapped) wrapped -= text.maxLines;
            const int top = noLines ? 0 : topOf(text, raw(wrapped));
            boxY = (top - above) + 1;
            if (begins) {
                boxY += gap;
                boxHeight -= gap;
                drawEntryBox(boxX, boxY, boxWidth, boxHeight, 0, read);
            }
        }

        if (chosenKind != 0 && !chosenDrawn) {
            if (!hasFocus()) alpha = 0xff;
            chosenBoxes_ = {};
            findChosenHistory(scroll);
            const bool canReturn = chosenCanBeReturnedTo();
            drawChosenBox(boxX, boxY, boxWidth, boxHeight, textLeft, lineY, 0, alpha, canReturn);
            outside_ = true;
            chosenDrawn = true;
        }

        y = y + static_cast<float>(text.lineHeight(raw(at)) + text.lineSpacing);
        ++number;
        first = false;
        at = place(number);
    }
}

// In 0x140039750: the number in the history of the chosen entry, if it is on show.
void MessageLog::findChosenHistory(int scroll) {
    hasHistory_ = 0;

    // The last line that stands on the screen whole (as chosenIsSeen(), which ends one line further).
    int last = static_cast<int>(scrollTo_);
    {
        float lineTop = static_cast<float>(text_.ring().empty() ? 0 : topOf(text_, numberedLine(last)));
        const float bottom = static_cast<float>(text_.height + text_.y);
        if ((static_cast<float>(text_.lineHeight(rawLine(last))) + lineTop) - 1.0f < bottom) {
            const int all = text_.lineCount;
            do {
                lineTop = lineTop + static_cast<float>(text_.lineHeight(rawLine(last)));
                ++last;
                if (all <= last) {
                    last = text_.lineCount - 1;
                    break;
                }
            } while ((static_cast<float>(text_.lineHeight(rawLine(last))) + lineTop) - 1.0f < bottom);
        }
    }
    const int chosen = static_cast<int>(chosenLine_);
    const int chosenEnd = entryEnd(chosen);
    const int chosenTop = text_.ring().empty() ? 0 : topOf(text_, numberedLine(chosen));
    if (chosenTop <= text_.y + text_.height && 0.0f <= chosenLine_ && scroll <= chosenEnd &&
        chosenLine_ <= static_cast<float>(last))
        hasHistory_ = text_.lineUser(chosen, 1);
}

// A speaker's mark as a place the pointer can be on (written out twice in 0x140039750). The exe has room for 32.
void MessageLog::addMark(const Image& mark) { addMark(marks_, markCount_, mark); }

void MessageLog::addMark(std::array<TouchAreas::Box, 32>& places, int& count, const Image& mark) {
    if (count < 0 || static_cast<size_t>(count) >= places.size()) return;
    TouchAreas::Box& box = places[static_cast<size_t>(count)];
    box.x = mark.left();
    box.y = mark.top();
    box.width = static_cast<float>(static_cast<int>(mark.width));
    box.height = static_cast<float>(static_cast<int>(mark.height));
    ++count;
}

// Slot 26, Kanon.exe 0x14003a620.
void MessageLog::resetFields() {
    voiceGaps_ = {};
    builderAsked_ = 0;
}

// Slot 25, Kanon.exe 0x14003a660.
void MessageLog::onEnd() {
    if (holdsFrames_) engine_.images->framesStandStill = false;
    // The page's fader is switched off, unless it is rising with a delay still to wait. (The exe's condition, as it stands.)
    if (!(pageFade_.state == Fader<int>::Rising && pageFade_.delay != 0.0f) && pageFade_.state != Fader<int>::Off) pageFade_.switchOff();
    linesReady_ = 0;
    at386c_ = 0;
    at3874_ = 0;
    voices_ = {};  // 0x1402a73a0 gives back the store at +0x3a28 they stand in
    closing_ = 0;
    // (The exe links the fader to the running task here if it never was: ours need no link.)
    putAt(closeSlide_, 0, engine_.motionRules);
    pageOpen_ = false;
}

// Kanon.exe 0x14003d3b0 (CARTAGRA.exe 0x140047560): all 32 places are asked, also those that hold no mark now.
bool MessageLog::pointerOnMark() const { return pointerOn(marks_); }

bool MessageLog::pointerOn(const std::array<TouchAreas::Box, 32>& places) const {
    const Point pointer = engine_.input->pointers[0].position;
    // KOUSAI_TOSHI.exe 0x140073470, 0x1400735b0: not above the page's text or at the hints' height.
    if (marked_ && !(static_cast<float>(topInset_) <= pointer.y && pointer.y < static_cast<float>(height - topHeight_))) return false;
    const FiberTask* const task = engine_.tasks->current();
    for (const TouchAreas::Box& mark : places) {
        float left = mark.x - 0.0f;
        float top = mark.y - 0.0f;
        if (task != nullptr) {
            left = left + task->x();
            top = top + task->y();
        }
        if (left <= pointer.x && pointer.x < mark.width + 0.0f + left && top <= pointer.y && pointer.y < mark.height + 0.0f + top)
            return true;
    }
    return false;
}

// Kanon.exe 0x14003d4c0 (the other three exes have it written into their 0x140039750): the history can be gone back
// in, and the chosen line is one the game can go back to (user[2]) or a choice the player made.
bool MessageLog::chosenCanBeReturnedTo() {
    if (hasHistory_ == 0) return false;
    const int line = static_cast<int>(chosenLine_);
    if (text_.lineUser(line, 2) == 0 && text_.lineUser(line, 0) != kChosenMark) return false;
    if (!messageLogLinesRulesFor(engine_.game).returnLooksAtMouse) return true;

    // AIR.exe 0x140039c70 (CARTAGRA.exe 0x1400434e0 and LUNARiA.exe 0x14003ac10 have the same test with their own
    // places), written into the function: with the mouse, not while it is outside the
    // picture, on the scroll bar (area 1, unless the mouse stands at -1, -1) or at the hints' height; all the same while
    // the going back is under way, a dialog runs or the chosen frame flickers.
    const Input& input = *engine_.input;
    if (input.device != Device::Mouse) return true;
    const Point mouse{input.mouse.x, input.mouse.y};
    const bool away = !input.mouse.inside || ((mouse.x != -1.0f || mouse.y != -1.0f) && areas_.at(mouse) == 1) ||
                      static_cast<float>(((pageY_ - (guide_.lineHeight * 3) / 2) + height) - engine_.style->guide.bottomMargin) <= mouse.y;
    if (!away) return true;
    return !(builderAsked_ == 0 && !engine_.dialog().startedWithParents() && flashing_ == 0);
}

}  // namespace nyan::luca

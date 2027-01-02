// The message window, the text on show (task::cMessageWin, Kanon.exe 0x1401dc400 to 0x1401de1d0): the texts are taken away or
// start anew, the typing ends, a page goes on, and the look ahead for what follows the message. tasks/message_win.hpp has the
// class, private/docs/luca-trace/tasks-message-3.md the table of these functions.
//
// Addresses without a name are Kanon.exe's.

#include "nyan/luca/tasks/message_win.hpp"

#include "nyan/luca/engine.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/picture_effects.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/message_look.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr int op(Op o) { return static_cast<int>(o); }

// The exe reads its tables by language with "below 3, else 0".
size_t tableLanguage(const Engine& engine) {
    const int language = static_cast<int>(engine.language);
    return language >= 0 && language < int(kMostLanguages) ? static_cast<size_t>(language) : 0;
}

// The ten pictures of the faces' group (0x1413c0710, Screen +0x80f70 + 80 * 0x1de0) are emptied and not asked to begin anew:
// 0x140110610 and +0xf59 = 0 for each.
void emptyFaces(Engine& engine) {
    Screen& screen = engine.screen();
    for (int i = 0; i < 10; ++i) {
        Image& face = screen.picture(screen.facesGroup(), i);
        face.init();
        face.asked.init = false;
    }
}

// The exe's comparison of a name with a word of its own: letters A to Z count as small ones (written out in 0x1401dd4e0).
bool sameWord(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        const auto low = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 0x20) : c; };
        if (low(a[i]) != low(b[i])) return false;
    }
    return true;
}

}  // namespace

// Kanon.exe 0x1401dc520 (CARTAGRA.exe 0x140240a50, LUNARiA.exe, AIR.exe the same): the typing ends, the three texts are
// emptied, the faces go if they came with the texts, and the block's copies of its texts are forgotten.
void MessageWin::takeTextsAway() {
    for (TextReveal& reveal : reveals) {
        reveal.finish(true);  // 0x14024a7a0
        reveal.forget();
    }
    for (int language = 0; language < languageCount(engine_.game); ++language) texts[language].clear();  // 0x140162c90
    if (facesGo && !engine_.style->closeKeepsFaces) emptyFaces(engine_);
    facesGo = false;
    letters = 0;
    for (ShownText& text : blockTexts) text = ShownText{};
    linesTogether = false;
    linesWhole = false;
    showsRestLater = false;
    // The scroll stands at 0: +0x30 = 2, +0x34, +0x3c, +0x40, +0x68, +0x6c, +0x80, +0x84 = 0. CARTAGRA.exe also forgets a fall
    // that waits (+0x54 = -1, +0x58 = 0), as its faders do with every value that is put.
    pageScroll.put(0.0f);
    if (engine_.motionRules.newFadesDropKeep) pageScroll.forgetFall();
    firstLine = 0;
    ranWhenBegun = false;
    index = 0;
}

// Kanon.exe 0x1401dc400 (CARTAGRA.exe 0x140240920, LUNARiA.exe 0x1401d9a30, AIR.exe 0x1401e1760: the same): the texts and the
// lines with the name are gone; the faces too, unless a state is being put back or they stay by the game's style.
void MessageWin::textsOff() {
    takeTextsAway();
    for (size_t l = 0; l < static_cast<size_t>(languageCount(engine_.game)); ++l) {
        TextLine& name = names[l];
        TextLayout::resetLine(name);  // 0x140175b10, written out
        // The exe's own gives the line the height of the first language's text while the program runs (0x140572b68 > 0).
        name.height = static_cast<int16_t>(engine_.style->textSize[0]);
    }
    const Script& script = engine_.script();
    if (!script.restoring && !script.fromSave && !engine_.style->closeKeepsFaces) emptyFaces(engine_);
    // (What follows was set by takeTextsAway() already; the exe writes it again but for +0x24f4b.)
    pageScroll.put(0.0f);
    if (engine_.motionRules.newFadesDropKeep) pageScroll.forgetFall();
    firstLine = 0;
    index = 0;
}

// Kanon.exe 0x1401dc870 (CARTAGRA.exe 0x140240de0): the typing ends and the text of one language is emptied; with the first
// language everything else of takeTextsAway() follows, but for the block's index and "skipping ran when it began".
void MessageWin::resetLines(int language) {
    for (TextReveal& reveal : reveals) {
        reveal.finish(true);
        reveal.forget();
    }
    texts[language].clear();
    if (language != 0) return;
    if (facesGo && !engine_.style->closeKeepsFaces) emptyFaces(engine_);
    facesGo = false;
    letters = 0;
    for (ShownText& text : blockTexts) text = ShownText{};
    linesTogether = false;
    linesWhole = false;
    showsRestLater = false;
    pageScroll.put(0.0f);
    if (engine_.motionRules.newFadesDropKeep) pageScroll.forgetFall();
    firstLine = 0;
}

// Kanon.exe 0x1401dcc50 (CARTAGRA.exe 0x1402411f0): 0x14024a7a0 written out for each of the three.
bool MessageWin::showAll(bool shown) {
    bool any = false;
    for (TextReveal& reveal : reveals) any |= reveal.finish(shown);
    return any;
}

// Kanon.exe 0x1401dcda0 (CARTAGRA.exe 0x140241340): the player goes on. Text over the screen is there whole; in the window
// the page is shown whole, and if it waited at its end the text moves up by one line and the next line is typed.
bool MessageWin::endPageWait() {
    if (pageMode != 0) return showAll(true);
    bool any = false;
    for (TextReveal& reveal : reveals) any |= reveal.showAll();  // 0x14024a9c0
    if (!any || !reveals[0].waiting()) return any;

    // The height of the first line below the page (0x14017b0f0 on its record), 0 if the text has none.
    const size_t language = tableLanguage(engine_);
    const Text& text = texts[static_cast<int>(engine_.language)];
    const int below = linesPerPage[language] + firstLine;
    const int height = text.slot >= 0 && below < text.lineCount && !text.ring().empty() ? text.lineHeight(text.line(below)) : 0;
    const int spacing = engine_.style->lineSpacing[language];  // 0x141640454
    pageScroll.look(engine_.motion, engine_.motionRules);
    pageScroll.glide(pageScroll.value() + static_cast<float>(spacing + height), 1);  // slot 8
    pageScroll.finish();                                                             // 0x14003d890
    reveals[0].nextLine();                                                           // 0x14024a8b0
    showAll(true);
    return any;
}

// Kanon.exe 0x1401dcfe0, CARTAGRA.exe 0x140241570, LUNARiA.exe 0x1401da5f0, AIR.exe 0x1401e2380: the ten faces take what the script
// asked for. If a new picture is among them, all ten are set up anew and shown at once, under the mask at the screen's left edge.
void MessageWin::takeFaces() {
    Screen& screen = engine_.screen();
    TaskList& tasks = *engine_.tasks;
    FiberTask* const before = tasks.current();
    tasks.setCurrent(this);  // 0x140633c58: whole and own pixels below are the window's

    bool any = false;
    for (int i = 0; i < 10; ++i) {
        const int asked = screen.picture(screen.facesGroup(), i).asked.picture;
        if (asked <= 0) continue;
        facePicture = asked;
        any = true;
    }
    if (!any) {
        for (int i = 0; i < 10; ++i) {
            Image& face = screen.picture(screen.facesGroup(), i);
            if (face.stateNow() != -1) face.apply();
        }
    } else {
        // CARTAGRA.exe asks the main context's record of the first face: 0x1416502b8 +0x3b54, bit 8.
        const bool scriptsMask = rules_.faceMaskByScript && engine_.script().context().records.picture(screen.facesGroup(), 0).maskKind;
        for (int i = 0; i < 10; ++i) {
            Image& face = screen.picture(screen.facesGroup(), i);
            face.load();  // slot 8. (The picture's name is looked up then, 0x1400cf050, and not used.)
            if (rules_.facesArePlaced) face.setPlace3(rules_.faceX, rules_.faceY != 0.0f ? rules_.faceY : static_cast<float>(height));
            face.saturation2 = 0x80;
            if (scriptsMask) {
                face.mask = &screen.picture(screen.facesGroup() - 1, 0);  // the group of the masks; the index stays the one MASK gave
                face.maskItems = screen.maskPictures[0].data();
                face.maskRender = nullptr;
                face.maskKind = static_cast<int16_t>(MaskKind::Item);
            } else {
                face.mask = nullptr;
                face.maskRender = &look().faceMask;
                face.maskIndex = 0;
                face.maskKind = static_cast<int16_t>(MaskKind::Below);
            }
            face.maskIsTask = false;  // (Kanon.exe has no such mark)
            if (rules_.facesInScenarioLayer) {
                // CARTAGRA.exe gives them the layers of the scenario itself: the exe counts none for them (+0x1066 = 0), so LAYER
                // can't move them away.
                face.layers = &screen.layer(0);
                face.layerIndex = 9;
                if (face.stateNow() == -1) face.homeLayer = 9;
                face.layerCount = 0;
            } else if (face.layers && face.layerCount > 9) {
                face.layerIndex = 9;
            }
        }
        for (int i = 0; i < 10; ++i) {
            Image& face = screen.picture(screen.facesGroup(), i);
            if (face.stateNow() == -1) continue;
            face.ObjectLink::unlink();  // 0x14014a940: the window draws them, no list
            if (face.layerIndex >= 0 && face.layerIndex < 32) {
                if (const uint8_t sepia = screen.layer(face.layerIndex).sepia; sepia != 0) face.sepia = sepia;
            }
            face.show();  // written out
        }
    }
    facesTaken = true;
    tasks.setCurrent(before);
}

// Kanon.exe 0x1401dd3e0: the script is started from the window, and until it runs nothing may be saved (0x140507e0c = 0).
void MessageWin::forgetRead() {
    startsScript = true;
    runMarks().mayBeSaved = 0;
}

// Kanon.exe 0x1401dd4e0, CARTAGRA.exe 0x140241ad0, LUNARiA.exe 0x1401daad0, AIR.exe 0x1401e2890. A look ahead from the main
// context: what comes behind a message that doesn't wait and goes on ("cont"). Commands that show nothing to wait for are passed;
// CLOSE_WINDOW ends it with `closes`; anything else that counts ends it with goesOn = false. A MESSAGE with a text (other than
// one space) ends it too; an empty one is the block's closing message if it has "finish", is passed if it has "cont", and else
// tells whether the sign "go on" is due.
MessageWin::Following MessageWin::following(const MessageMarks* start) {
    Following out;
    out.typing = false;
    for (const TextReveal& reveal : reveals) out.typing |= reveal.running();  // +0 != 0 and +0x28 != 0
    out.onlyEnd = false;
    out.goesOn = true;
    out.closes = false;

    Script& script = engine_.script();
    const MessageMarks& from = start ? *start : marks;  // CARTAGRA.exe's third argument; the others have the window's only
    bool skipScope = script.context().waits.skipScope;        // 0x1414d4258
    out.waitComes = from.wait || from.finish;
    if (from.finish) {
        out.onlyEnd = out.before = true;
        return out;
    }
    if (from.wait || !from.cont) return out;

    Context& look = script.look;
    look = script.context();  // 0x140180a50
    for (;;) {
        const int fetched = look.fetch();  // 0x1401816c0
        int command = look.command();
        bool isMessage = false;
        if (fetched == op(Op::END)) {
            if (command != op(Op::MESSAGE)) return out;
            isMessage = true;
        } else if (command == op(Op::MESSAGE)) {
            isMessage = true;
        } else if (command < 0) {
            return out;
        }
        if (!isMessage) {
            if (look.runOwn()) continue;  // 0x14018b810
            command = look.command();
            if (command == op(Op::VOICE) || command == op(Op::DRAW) || command == op(Op::MESSAGE_WAIT) ||
                command == op(Op::MESSAGE_AR_SET) || command == op(Op::SE) || command == op(Op::BGM) ||
                command == op(Op::FFSTOP) || command == op(Op::WAIT_COUNT)) {
                continue;
            }
            if (command == op(Op::SKIP_SCOPE_BEGIN)) {
                skipScope = true;
                continue;
            }
            if (command == op(Op::SKIP_SCOPE_END)) {
                skipScope = false;
                continue;
            }
            if (skipScope) continue;  // (The exes also pass the number after their last command, which no script has.)
            if (command == op(Op::CLOSE_WINDOW) && from.cont) {
                out.goesOn = false;
                out.closes = true;
                return out;
            }
            if (!out.goesOn || command != op(Op::MESSAGE_CLEAR)) {
                // INIT to SKIP_SCOPE_END but WAIT: the pictures' commands.
                if (command >= op(Op::INIT) && command <= op(Op::SKIP_SCOPE_END) && command != op(Op::WAIT)) continue;
                if (command == op(Op::TASK)) {
                    // A task without the mark +0xdc8 is passed, unless it is the one that takes everything away.
                    const Task* task = script.askedTask(look);  // 0x1401ae4e0
                    if (task && !task->overMessages && !sameWord(task->name(), "task::AllOut")) continue;
                }
            }
            out.goesOn = false;
            return out;
        }

        // A MESSAGE: its number, the texts, the marks.
        look.operands().u16();
        const ShownText text = look.readTexts();              // 0x1401af550 for each language
        const MessageMarks next = look.operands().messageMarks();  // 0x1401b03b0
        out.last = next;  // CARTAGRA.exe out[5..9], AIR.exe out[4..8]
        const std::u16string& shown = text.text[static_cast<size_t>(engine_.language)];
        // One wide or one narrow space counts as no text (the exe's strings 0x1404846c0 and 0x1404846c4).
        if (!shown.empty() && shown != u"\u3000" && shown != u" ") {
            out.goesOn = false;
            return out;
        }
        if (next.wait || next.finish) out.waitComes = true;
        if (next.finish) {
            out.onlyEnd = out.before = true;
            // CARTAGRA.exe, AIR.exe: without "wait" the closing message doesn't go on by itself.
            if (rules_.endNeedsWait && !next.wait) out.goesOn = false;
            return out;
        }
        if (next.cont) continue;
        if (!out.goesOn || next.wait) {
            if (out.onlyEnd) out.goesOn = false;
            return out;
        }
        out.goesOn = false;
    }
}

}  // namespace nyan::luca

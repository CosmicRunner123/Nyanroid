#include <cstdio>
#include "nyan/render/game_session.hpp"

#include "nyan/cs2/fes_ahead.hpp"

#include <algorithm>

#include "nyan/common/phase_times.hpp"
#include "nyan/cs2/fes_runtime.hpp"
#include "nyan/cs2/font_select.hpp"

namespace nyan::render {

using KeyMap = cs2::KeyMap;

GameSession::GameSession(std::unique_ptr<GameFolder> folder, audio::Mixer* mixer, Options options)
    : game_(std::make_unique<cs2::Game>(std::move(folder), mixer)) {
    PhaseTimes::startPart("game");
    const auto& cfg = game_->config();
    int fontFace = 0;
    game_->setFontDirectories(options.fontDirectories);
    Bytes font = game_->loadFont(&fontFace);
    // A face the player has not added: Windows' font mapper would give another Shift-JIS face. The
    // engine's own default is ＭＳ ゴシック (Happiness 2 cs2.exe 0x5b1aa0, the face until one is given),
    // so that one when it is among the font folders.
    if (font.empty()) {
        font = game_->loadFont(&fontFace, "ＭＳ ゴシック");
    }
    if (font.empty()) {
        // Else the platform's font (Android's own): in a CJK collection, its Japanese face (CatSystem2
        // games expect Japanese system fonts such as MS Gothic).
        font = options.takeFallbackFont();
        fontFace = 0;
        for (int f = 0; f < cs2::fontFaceCount(font); ++f) {
            if (!cs2::fontRenderable(font, f)) continue;
            bool jp = false;
            for (const auto& n : cs2::fontFaceNames(font, f)) jp |= n.find(" JP") != std::string::npos;
            if (jp) {
                fontFace = f;
                break;
            }
        }
    }
    PhaseTimes::startPart("font");
    StageRenderer::Options ro;
    ro.virtualWidth = cfg.width;
    ro.virtualHeight = cfg.height;
    ro.windowColor = cfg.windowColor;
    ro.textAround = cfg.textAround;
    ro.textRightDown = cfg.textRightDown;
    ro.textureBudgetBytes = options.textureBudgetBytes;
    ro.theme = &game_->windowTheme();
    ro.fontFace = fontFace;
    ro.userFontImage = game_->userFontImage();
    ro.fontLoader = [this](const std::string& name, int32_t weight, int& face, bool& fakeBold) {
        return game_->loadFont(&face, name, weight, &fakeBold);
    };
    ro.userFontGlyphs = game_->userFontGlyphs();
    const auto& lay = game_->player().layout();
    // A plane vram.xml leaves out starts at base and position 0 (ScenePlayer::plane).
    ro.planeOffset = lay.planes.empty() ? std::pair{lay.planePosX - lay.planeBaseX, lay.planePosY - lay.planeBaseY} : std::pair{0, 0};
    for (const auto& [i, d] : lay.planes) {
        ro.planeOffsets[i] = {d.posX - d.baseX, d.posY - d.baseY};
        ro.planeVram[i] = {d.vramX, d.vramY, d.width, d.height};
    }
    ro.imageShift = lay.imageShift;
    // Cyanotype's cs2.exe (2.6.1.90) shrinks by blocks (0x58d700), as the 2.6.1.76 to 2.6.1.92 exes
    // here (Nekopara, Hatsumira, LSG, Amakano 2, Yukikoi, Happiness 2: the same code); grisaia.exe
    // (2.6.1.70) by spans (0x53d810), as the 2.6.1.72 to 2.6.1.74 ones (Labyrinth, Eden, Himawari,
    // Amakano 1, Amakano+, Amakano Second Season+). REBELLIONS.exe shrinks by the same spans (0x566d10
    // -> 0x541810 -> 0x541740: the box 0x555be0 under a quarter, else the bilinear 0x5564a0 with
    // 0x53d270's 15-bit steps and weights), and so does the 2011 Japanese Fruit's Grisaia.exe
    // (2.6.1.23: 0x4ed470 -> the box 0x4ee0b0, else 0x4eda30 with 0x4ee4d0). Ikinari's packed exe
    // (2.6.1.30) can't be read: its version lies between those two.
    ro.blockShrink = game_->engineVersion() >= 0x000200060001004Cull;
    // The next exe that can be read, REBELLIONS.exe (2.6.1.63), pulls back; where in between it
    // started is not known (Ikinari's 2.6.1.30 is taken as the later ones).
    ro.noBreakPullBack = game_->engineVersion() != 0 && game_->engineVersion() <= 0x0002000600010017ull;
    ro.resizeAfterBlur = game_->resizesAfterBlur();
    // Save thumbnails: "@save:<slot>:<version>".
    ro.externalTexture = [this](const std::string& name, int& w, int& h, Bytes& rgba) {
        if (!name.starts_with("@save:")) return false;
        const cs2::SaveFile* f = game_->saves().get(std::atoi(name.c_str() + 6));
        if (!f || f->thumbnail.empty()) return false;
        w = f->thumbWidth;
        h = f->thumbHeight;
        rgba = f->thumbnail;
        return true;
    };
    renderer_ = std::make_unique<StageRenderer>(game_->assets(), std::move(font), ro);
    PhaseTimes::startPart("renderer");
    game_->setBankCapture([this](const cs2::StageImage& img) { return renderer_->captureImage(img, game_->player().frame()); });
    game_->setTextMeasure([this](const cs2::FesQuad& q) { return renderer_->textWipeLength(q); });
    game_->setTextLines([this](const cs2::FesQuad& q) { return renderer_->textLineCount(q); });
    game_->setTextArea([this](const cs2::FesQuad& q) { return renderer_->textDrawArea(q); });
    game_->setSaveDirectory(options.saveDirectory);
    PhaseTimes::startPart("saves");
    game_->player().setLoadAhead(true);
    game_->boot();
    PhaseTimes::startPart("boot");
    display_.start(clockNow());
}

void GameSession::systemRequest(int32_t n) {
    settle();
    game_->dropMenusAhead();
    auto log = [&](const std::string& m) {
        if (game_->player().log) game_->player().log(m);
    };
    // `send 0xffff0003 0 <n>` from the message window: the engine's story commands, as the keys'.
    // At a choice screen sscript's choice state acts on 0, 3, 15, 17 and 19-23 alone and passes the
    // rest on (Nekopara 0x0e2dcf..0x0e2e4a, Cyanotype 0x0f5a57, Amakano 2 0x0f4b0e, Fruit 0x0a58bb),
    // where no screen takes them: Skip, Auto, the voice, the extra buttons and the `_FORCE` labels
    // (1000-1005) do nothing there.
    if (game_->choiceScreenOpen() && n != 0 && n != 3 && n != 15 && n != 17 && (n < 19 || n > 23)) {
        log("system request " + std::to_string(n) + ": not at a choice");
        return;
    }
    switch (n) {
    case 3: storyAction(KeyMap::HideWindow); break;
    case 15: storyAction(KeyMap::MessageLog); break;
    case 18:
    case 29: game_->replayVoice(); break;  // replay voice (29: newer engines' "CV" button)
    case 13: skipping_ = !skipping_; break;
    case 14: autoRequest(); break;
    case 16: storyAction(KeyMap::NextOption); break;
    case 17: storyAction(KeyMap::PrevOption); break;
    case 21: storyAction(KeyMap::QuickSave); break;
    case 22: storyAction(KeyMap::QuickLoad); break;
    case 23:
        // The window's settings button and the settings key: sscript's config request (its own
        // state, apart from save and load) opens the game's config script (Love's Sweet Garnish's
        // Game Settings; Fruit's Menu).
        skipping_ = jumping_ = false;
        captureThumbnail();
        game_->openMenu("config");  // through sscript's fade (state 19)
        break;
    case 19:
    case 20:
        // Save / Load buttons.
        skipping_ = jumping_ = false;
        captureThumbnail();
        game_->openSaveMenu(n == 20);  // through sscript's fade (state 7)
        break;
    case 100:
    case 101:
    case 102:
    case 103:
        // The window's extra buttons (meswnd.xml <btn><exN>): Amakano 2's Amakano Graph.
        skipping_ = jumping_ = false;
        if (!game_->openExtraButton(n - 100)) log("extra button " + std::to_string(n - 100) + ": no script");
        break;
    // The window script's `_SYS_*_FORCE` labels: the same actions, asked for regardless of the
    // buttons' state.
    case 1000: systemRequest(19); break;
    case 1001: systemRequest(20); break;
    case 1002: systemRequest(21); break;
    case 1003: systemRequest(22); break;
    case 1004: systemRequest(23); break;
    case 1005: systemRequest(15); break;
    default: log("system request " + std::to_string(n) + " not supported yet"); break;
    }
}

void GameSession::autoRequest() {
    // sscript's Auto request (14; Yukikoi 0x0ed7c5): starts auto; while it runs, with adv.xml
    // etc/automag on it speeds auto up (Game::stepAutoLevel), else it stops auto.
    if (!auto_) {
        auto_ = true;
    } else if (game_->autoMagEnabled()) {
        game_->stepAutoLevel(true);
    } else {
        auto_ = false;
        game_->autoStoppedByRequest();
    }
}

void GameSession::screenModes() {
    using K = cs2::ScenePlayer::ScreenKind;
    auto& p = game_->player();
    if (const K k = p.takeScreenOpened(); k != K::None) {
        // The keywords put sscript in another main state (Yukikoi: `fes` / `fesjs` 0x078bfb /
        // 0x078d67 -> state 14, `fex` 0x07d533 -> 20 for `sel`, else 21), which ends Skip to Next
        // Option. State 14 has two ways in: step 0 for `fes` / `fesjs` (Yukikoi 0x0d53fa, Nekopara
        // 0x0cc32a, Fruit 0x09685f, Amakano 2 0x0d5645) leaves skip mode and auto as they are, so
        // they go on after the screen; step 1, which turns both off (0x0d5a8b, Nekopara 0x0cc9bb),
        // is only the keyword `fess`' (Nekopara 0x07b7e0), which no game's scenes use. `fex` keeps
        // both (skip m[0x84454] at 0x07d77c, auto m[0x2ba38] at 0x0dfb44) and turns them off.
        jumping_ = false;
        if (k != K::Fes) {
            fexSkip_ = skipping_;
            fexAuto_ = auto_;
            fexAutoLevel_ = game_->autoLevel();
            skipping_ = false;
            if (auto_) {
                game_->autoStoppedByRequest();  // no MES_SETMAG: the window hears MES_PUSH 0 0
                auto_ = false;
            }
        }
    }
    if (const K k = p.takeScreenClosed(); k == K::FexSel || k == K::Fex) {
        // The returns (`fex sel` 0x0dfdb8, other `fex` 0x0e0423): auto as it was, after `fex sel`
        // only with contauto on (else off, level 1); skip as it was only with contskip on and the
        // text read (0x0ae251) or fullskip (config fields 24, 52, 32; Nekopara's setconf 0x77d770
        // names them).
        if (fexAuto_ && (k == K::Fex || game_->conf("contauto", 1))) {
            game_->resumeAuto(fexAutoLevel_);
            auto_ = true;
        }
        skipping_ = fexSkip_ && game_->conf("contskip", 0) && (game_->conf("fullskip", 0) || game_->messageRead());
        fexSkip_ = fexAuto_ = false;
    }
}

void GameSession::step() {
    PhaseTimes::Scope timed(PhaseTimes::Step);
    using State = cs2::ScenePlayer::State;
    auto& p = game_->player();
    if (owed_ && wholeNeeded()) settle();
    for (const auto& s : game_->windowScript().takeSends()) {
        if (s.code == 0xffff0003) systemRequest(s.b);
    }
    // A screen the scene runs (Amakano 2's map) asks for the same things: its
    // Save / Load / System buttons are `_SYS_SAVE_FORCE` etc. (`send 0xffff0003 0 1000`).
    if (auto* ov = p.overlay()) {
        for (const auto& s : ov->takeSends()) {
            if (s.code == 0xffff0003) {
                systemRequest(s.b);
            } else if (s.code == 0x503) {
                // `_SYS_FEXSEL_CAPTURE` (Amakano sscript 0x0f3c4b): the whole screen as it is now, the
                // screen itself included (native 113), for the save that follows.
                thumbnailHeld_ = false;
                captureThumbnail();
                thumbnailHeld_ = true;
            }
        }
    }
    if (std::exchange(focusLost_, false)) {
        // The focus lost (windowActive): sscript's update stops skip mode, then auto whatever
        // autoleft says, each showing the window again (Nekopara 0x010c82, Cyanotype 0x011031).
        // Skip to Next Option (its state 2) goes on.
        if (skipping_) skipping_ = windowHidden_ = false;
        if (auto_) auto_ = windowHidden_ = false;
    }
    bool menuOpen = game_->systemScreen() != nullptr || game_->menuFading() || game_->choiceScreenOpen();
    p.setDrama(auto_ && game_->conf("dorama", 0) != 0);
    p.setMotionCut(game_->conf("motcut", 0) != 0);
    if (game_->loading()) skipping_ = jumping_ = auto_ = false;  // sscript: a load ends skip and auto
    if (game_->touchMode()) skipping_ = jumping_ = false;      // touch mode leaves the story mode
    stepJump();
    if (p.takeJumpStop()) jumping_ = false;  // a new scene: Skip to Next Option stops
    if (p.takeSkipStop()) skipping_ = false;  // `skipstop`
    if (p.takeAutoStop()) auto_ = false;      // `autostop`
    p.setJumping(jumping_);
    // The held Force Skip key and skip mode skip only where sscript's skip test lets them
    // (forceSkipOn, skipModeOn).
    const bool forceSkip = forceSkipOn();
    game_->setModes(skipping_ || jumping_, auto_, skipModeOn() || forceSkip || jumping_, forceSkip_ || frontForceSkip_);
    // Skip mode passes only text read before, unless "skip unread" (fullskip) is on; Skip to Next
    // Option always stops at unread text (sscript 0x091e99 checks the read flag alone). Skip mode
    // stops so whether the skip test counts it or not (Nekopara 0x01255b).
    if ((skipping_ || jumping_) && p.state() == State::Input && !game_->messageRead() &&
        (jumping_ || !game_->conf("fullskip", 0))) {
        skipping_ = jumping_ = false;
    }
    // Nor while a load or a return fades (sscript's state 7), its step yet to run.
    bool fast = (skipModeOn() || forceSkip || jumping_) && !menuOpen && !game_->loading();
    p.setSkipping(fast);  // the engine's skip flag: classic motions end at once
    // The skip test alone: a line this frame may turn it off (the scene's `auto on`, `keyskip off`;
    // ScenePlayer::skipsNow).
    p.setSkipTested(fast && !jumping_ && !frontForceSkip_);
    // The window hears skip mode (also where the skip test holds it back: its rule tests skip mode
    // itself, Nekopara 0x0a762f) and the player's auto, but no mode for the held Force Skip key:
    // sscript never sends MES_MODE or MES_PUSH for it (none of its asks for the key does: Nekopara
    // 0x005cac getexvar, 0x0154b4..0x015588 the skip test, 0x0a8f30 the window's rule, 0x0cd4f6;
    // Fruit 0x0113df..0x011484, 0x07fe09, 0x0976fb). The window's rule turns every command off while
    // the key is held (Availability::forceKeyHeld).
    game_->windowScript().setMode(skipping_ || jumping_ ? 2 : auto_ ? 1 : 0);
    {
        // Skip and Skip-to-next-choice only pass text read before, unless "skip unread" is on.
        bool readOk = game_->messageRead() || game_->conf("fullskip", 0) != 0;
        cs2::WindowScript::Availability a;
        // sscript (Amakano 0x0ad387 / 0x0ad5fa, Fruit 0x0802d7): skip needs read text or "skip
        // unread"; Next Option needs read text.
        a.skip = readOk || skipping_;
        a.next = game_->messageRead();
        a.jumping = jumping_ || jumpPhase_ != JumpPhase::None;
        a.choice = p.state() == State::Choice;
        a.replay = game_->replaying();
        a.prev = game_->hasLastChoice();
        a.voice = game_->currentHasVoice();
        a.quickLoad = game_->hasQuickSave();
        a.buttons = game_->player().systemButtons();
        a.keySkipOff = p.keySkip() == 0;
        a.frameOff = p.frameoffHidden();
        a.sceneAuto = p.sceneAuto();
        // The key itself, counted or not (the front end's own force skip is no key), while the
        // window's FORCESKIP flag is on (the rule's `land m[0x61170]`, Nekopara 0x0a8f41).
        a.forceKeyHeld = forceSkip_ && !menuOpen && game_->forceSkipEnabled();
        game_->windowScript().setAvailability(a);
    }
    {
        // `layout scrolltype 1`: the window reveals by a wipe, timed by the renderer.
        const auto tl = game_->windowScript().textLayout();
        p.setWipe(tl.scrollType == 1 && tl.wipeWidth > 0);
        cs2::ScenePlayer::EmoteSettings es{game_->conf("m2 motion", 1) != 0, game_->conf("m2 eff_dif", 1) != 0,
                                           game_->conf("m2 eff_blink", 1) != 0, game_->conf("m2 eff_lip", 1) != 0};
        es.iner = game_->conf("m2 eff_iner", 1) != 0;
        es.inerLevel = game_->confGroup("m2 iner_lv ");
        es.inerEnable = game_->confGroup("m2 iner_enable ");
        p.setEmoteSettings(es);
        p.setContVoice(game_->conf("contvoice", 1) != 0);
        // Only a wipe the renderer drew for this message ends it (a glyph-by-glyph window never
        // does: the scene player times it).
        if (p.wipe() && renderer_->wipeDone(p.stage().window.wipeStart)) p.finishWipe();
    }
    {
        // The window string's `layout frame` as its script last set it (MES_SCROLLSPD keeps it at
        // the window's speed; -1 means messpd, grisaia.exe 0x5cb7b0), else the window's speed.
        const auto layout = game_->windowScript().textLayout();
        const int32_t lf = layout.frame;
        const int32_t speed = lf >= 0 ? lf : lf == -1 ? game_->conf("messpd", 4) : game_->messageFrame();
        p.setTextTiming(speed, game_->strFrameTenths(), fast);
        p.setTextMag(layout.mag);  // `str mag`: 20 in Grisaia's windows while auto runs sped up
    }
    if (fast) p.setWipe(false);  // skipping shows text at once
    // A click since the last step (or a pick), and auto when it is due, move the story on here,
    // before the tick: in sscript the click's request (code 2, Nekopara 0x0dbd9c) and the auto
    // deadline (0x0865e7) only set the advance flag m[0x8000009c], which the input wait reads in the
    // tick that then runs the next lines, their name line's MES_SETNAME included, before the frame
    // is drawn. Running a click at once and auto after the tick (as before) drew a frame or two of
    // the new message under the last speaker.
    if (choicePending_ >= 0) {
        settle();
        const auto index = static_cast<size_t>(std::exchange(choicePending_, -1));
        if (p.state() == State::Choice) p.choose(index);
    } else if (std::exchange(advancePending_, false)) {
        settle();
        if (p.state() != State::Choice) p.advance();
    } else if (auto_ && !menuOpen && !game_->touchMode() && (p.state() == State::Input || p.state() == State::WaitKey) &&
               game_->autoDue()) {
        settle();
        p.advance();
    }
    markInputTargets();
    const bool missing = std::exchange(owed_, false);  // (from here on the stage is another frame's)
    drawn_.reset();
    passed_ = false;
    game_->tick();
    if (missing && p.stage().transition.id != renderer_->shownTransition()) {
        ++missedStarts_;
        if (p.log) p.log("smooth motion: a transition starts from an earlier frame, at frame " + std::to_string(p.framesRun()));
    }
    screenModes();
    // A pick on the game's own choice screen goes the same way as a click on our choice buttons.
    if (int32_t c = game_->takeChoice(); c >= 0 && p.state() == State::Choice) choose(static_cast<size_t>(c));
    State st = p.state();
    if (fast) {
        // Skip to Next Option runs many lines per frame; skip modes one per skip_speed interval.
        int bursts = jumping_ ? 40 : 1;
        if (!jumping_ && skipWait_ > 0) {
            --skipWait_;
            bursts = 0;
        } else if (!jumping_) {
            skipWait_ = game_->skipInterval();
        }
        for (int i = 0; i < bursts; ++i) {
            st = p.state();
            // A screen the scene runs plays at its own pace (sscript's skip runs in its story mode,
            // state 1, only); a held Force Skip it hears itself (FesInstance::tick).
            if (st == State::Choice || st == State::Ended || st == State::Fes) break;
            if (st == State::Input && !game_->messageRead() && (jumping_ || (!game_->conf("fullskip", 0) && !forceSkipOn()))) {
                skipping_ = jumping_ = false;  // unread text: reading resumes here
                break;
            }
            // The skip test asked again: the lines just run may have turned it off (`auto on`,
            // `keyskip off`), skip mode staying on.
            if (!jumping_ && !skipModeOn() && !forceSkipOn()) break;
            p.advance();
            if (i + 1 < bursts) {
                markInputTargets();
                game_->tick();
                screenModes();
            }
        }
        st = p.state();
    }
    // Our own choice buttons stay hidden while the game's screen has the choice, in the step in which
    // it gave its pick (the story leaves the choice at the next step), and in a step whose skip burst
    // ran into a choice whose screen the next tick opens (set before the burst, they showed for that
    // one frame).
    renderer_->setChoicesHidden(game_->choiceScreenOpen() || choicePending_ >= 0 || game_->choiceScreenDue());
    if (jumping_ && (st == State::Choice || st == State::Ended || !game_->sceneRunning() ||
                     (st == State::Fes && p.fexScreen()))) {
        jumping_ = false;
        if (p.log) p.log(std::string("next option: stopped (") + cs2::toString(st) + ") in " + p.sceneName() + " at frame " + std::to_string(p.framesRun()));
    }
    if (game_->takeAutosaveRequest()) {
        captureThumbnail();
        game_->autosave();
    }
    // A movie that couldn't start has already let the story go on; one playing holds it in Movie.
    if (!game_->flow() && p.state() == State::Ended) game_->startNewGame();  // no flow script: loop the story
    if (game_->takeConfigShowsWindow()) windowHidden_ = false;
    // A scene's `baseimg`: a plane's pictures (ScenePlayer::takeBaseImageRequest).
    if (const auto r = p.takeBaseImageRequest()) {
        std::vector<cs2::FesQuad> base;
        if (r->plane >= 0 && renderer_->captureBase(r->stage, r->plane, r->frame)) {
            cs2::FesQuad q;
            q.texture = StageRenderer::kBaseTexture;
            const float W = static_cast<float>(game_->config().width), H = static_cast<float>(game_->config().height);
            const float xs[4] = {0, W, W, 0}, ys[4] = {0, 0, H, H};
            for (int n = 0; n < 4; ++n) q.x[n] = xs[n], q.y[n] = ys[n];
            q.v0 = 1, q.v1 = 0;  // a framebuffer's rows, bottom up
            q.layer = 1000;      // the base plane's depth (cs2.exe 0x5f3c80)
            base.push_back(std::move(q));
        }
        game_->baseImage(std::move(base));
    }
    // A message going up shows the window, hidden or not (sscript's display step: MES_SHOW 1 unless
    // `frameoff` keeps it away, Nekopara 0x085d47, Fruit 0x063e61): auto may have read on behind it.
    if (const auto& w = p.stage().window; w.wipeStart != textStart_) {
        textStart_ = w.wipeStart;
        if (!w.text.empty()) windowHidden_ = false;
    }
    // Skip's bursts ran lines after the tick: the window hears them now, and the renderer takes the
    // window's state (speaker, colours) as the frame will show it.
    game_->syncWindowEvents();
    syncRenderer();
    // Presses held for the hover (mouseButton) go in now, after this step's update saw it, with the
    // moves that came after them in their order.
    for (const HeldButton& h : std::exchange(heldButtons_, {})) {
        if (h.move) applyPointer(h.x, h.y);
        else deliverButton(h.button, h.down, h.x, h.y);
    }
    pointerMoved_ = false;
}

void GameSession::syncRenderer() {
    auto& p = game_->player();
    // The message window steps aside while the backlog is up.
    renderer_->setWindowHidden((windowHidden_ && game_->sceneRunning()) || game_->logOpen() || game_->touchMode() ||
                               game_->menuHidesWindow() || p.dramaVoice() || p.rerunPending());
    renderer_->setTextLayout(game_->windowScript().textLayout());
    renderer_->setWindowName(game_->windowScript().nameText(), game_->windowScript().nameAlign());
    {
        bool subFixed = true;
        std::string sf = game_->windowScript().subFont(&subFixed);
        renderer_->setSubText(game_->windowScript().subLayout(), std::move(sf), !subFixed);
    }
    renderer_->setMessageSpeed(game_->messageFrame());
    renderer_->setEffectSpeed(game_->conf("effspd", 0));
    renderer_->setMplFaceFrom(p.mplFaceFrom());
    renderer_->setFacesShown(p.stage().window.visible && !windowHidden_ && !game_->touchMode() && !game_->menuHidesWindow() &&
                             !p.dramaVoice());
    renderer_->setTextColors(game_->windowScript().textColor(), game_->windowScript().nameColor(),
                            game_->windowScript().textEdgeColor(), game_->windowScript().nameEdgeColor(),
                            game_->windowScript().textRubyColor());
    {
        bool textFixed = true, nameFixed = true;
        std::string tf = game_->windowScript().textFont(&textFixed), nf = game_->windowScript().nameFont(&nameFixed);
        renderer_->setTextFonts(std::move(tf), !textFixed, std::move(nf), !nameFixed);
        renderer_->setTextWeight(game_->textWeight());
        renderer_->setTextShadow(game_->textAround(), game_->textRightDown());
    }
}

void GameSession::frame(int width, int height, GLuint target) {
    const double dt = refreshed(display_, clockNow());
    accumulator_ += dt;
    // Only a display faster than the game has refreshes between its frames. While pictures between them are
    // shown the frames need not keep to the refreshes: the time itself is shown. Else they do, as without
    // smooth motion (the text and the menus go by the frames).
    const double period = display_.period();
    const bool faster = smooth_ && period > 0 && period < 0.97 / 60;
    int steps = framesDue(accumulator_, dt, 1 / 60.0, faster && between_ > 0 && !game_->movie() ? 0 : period, sinceStep_);
    accumulator_ -= steps / 60.0;
    // After a stall (app in background, slow load) don't try to catch up.
    if (steps > 4) {
        steps = 4;
        accumulator_ = 0;
    }
    if (steps > 1) settle();  // (what comes after the next frame is not foreseen)
    for (int i = 0; i < steps; ++i) step();
    // A refresh right on a frame is taken for one just after it (the margin is fitted): a motion's unrounded
    // place there can be a pixel from the frame's own, and showing now one and now the other would shake.
    if (faster) renderBetween(width, height, std::max(static_cast<float>(accumulator_ * 60), 1.0f / 64), target);
    else renderFrame(width, height, target);
}

void GameSession::renderFrame(int width, int height, GLuint target) { draw(width, height, target, 0); }

void GameSession::renderBetween(int width, int height, float f, GLuint target) {
    draw(width, height, target, f >= 1.0f / 64 && movesNow() ? std::min(f, 1.0f) : 0.0f);
}

bool GameSession::movesNow() const {
    // While skipping, the story goes by in jumps; a movie has nothing of either.
    if (!smooth_ || game_->movie()) return false;
    // (Skip begun since the last step: the picture that is up goes on to the next frame, not back to its own.)
    if (skipping() && !passed_) return false;
    auto& p = game_->player();
    const bool menus = menusAhead().moves || fade(1) != fade(0);
    // (A menu that hides the story: nothing of it is there to move.)
    if (!game_->sceneRunning() || game_->menuHidesStory()) return menus;
    const bool hides = p.screenHidesStory();  // (the particles stay under such a screen)
    if (!hides) p.foreseeEmotes();
    const auto moving = [&] { return cs2::moves(hides ? p.stage().withoutPictures() : p.stage(), p.frame()); };
    // Under a menu the frames may be wanted whole (wholeNeeded), so that pictures between have each frame drawn once
    // more, unseen. Particles hardly ever stand still: alone they are not worth that there and keep to the frames.
    // (Those foreseen from this frame before it opened go on, not back to the frame's own.)
    if (!menus && game_->systemScreen() && !moving()) return false;
    p.foreseeParticles();
    return menus || moving();
}

const cs2::MenusAhead& GameSession::menusAhead() const {
    auto& p = game_->player();
    cs2::Game::MenuView view;
    view.windowShown = !windowHidden_ && !game_->logOpen() && !renderer_->windowHidden();
    view.windowHidden = windowHidden_;
    view.linesRun = advancePending_ || choicePending_ >= 0 || skipping() || jumpPhase_ == JumpPhase::Run || jumpTurnsNext() ||
                    (auto_ && (p.state() == cs2::ScenePlayer::State::Input || p.state() == cs2::ScenePlayer::State::WaitKey) && game_->autoDue());
    view.textWipeEnds = renderer_->wipeDoneBy(p.stage().window.wipeStart, p.frame());
    for (const HeldButton& h : heldButtons_) {
        cs2::Game::MenuView::Press press{h.move, h.button == cs2::KeyMap::RightButton, h.down, 0, 0};
        renderer_->toVirtual(h.x, h.y, press.x, press.y);
        view.presses.push_back(press);
    }
    return game_->foreseeMenus(view);
}

// The black over it all, `part` of the way to the next frame. The step a fade ends at does more than go on with it
// (it opens the menu, runs the load): the frame's own then.
float GameSession::fade(float part) const {
    const auto all = [&](float t) { return std::max({game_->screenFade(t), jumpFade(t), game_->menuFade(t)}); };
    const float now = all(0);
    if (part <= 0 || game_->fadeTurnsNext() || jumpTurnsNext()) return now;
    return now + (all(1) - now) * part;
}

bool GameSession::jumpTurnsNext() const {
    return jumpPhase_ != JumpPhase::None && jumpPhase_ != JumpPhase::Run && jumpFrame_ + 1 >= kJumpFadeFrames;
}

void GameSession::setSmoothMotion(bool on) {
    if (!on) {
        settle();
        game_->player().dropForeseen();
        game_->dropMenusAhead();
    }
    smooth_ = on;
    between_ = 0;
}

// What the renderer keeps of a frame (a transition's start, a thumbnail, what a screen's wipe starts from) is the
// frame's own picture: one that only pictures between it and the next showed is drawn now, unseen. It has to be
// before the next tick: poses, particles and animations are no copies and move on with it.
void GameSession::settle() {
    if (!owed_ || game_->movie()) return;
    renderer_->setKeepsFrame(true);
    draw(viewW_, viewH_, 0, 0, true);
    ++settled_;
    owed_ = false;
    drawn_ = game_->player().stage().transition.id;
}

// Whether the coming step may use the frame's picture, but for a click, a pick or auto, which step() sees to
// itself. In doubt yes: it costs one more picture (every frame, where poses move all the time: a resident script's
// date up over the story is no reason by itself, only one that may wipe).
bool GameSession::wholeNeeded() const {
    const auto& p = game_->player();
    const cs2::MenusAhead* menus = game_->menusAhead();  // (none: something was done to a script since)
    if (!menus || menus->wholeNeeded || (renderer_->hadOverlay() && menus->mayWipe)) return true;
    // (The copies were told the modes the scripts can ask for as the last step set them.)
    const bool modes = focusLost_ || game_->exVar("SKIP") != static_cast<int32_t>(skipping_ || jumping_) || game_->exVar("AUTO") != static_cast<int32_t>(auto_) ||
                       game_->exVar("SKIP_FORCE") != static_cast<int32_t>(forceSkip_ || frontForceSkip_);
    // (A press held back goes in with the next step.)
    return modes || !heldButtons_.empty() || (game_->sceneRunning() && p.mayCommitNext()) || skipping() || forceSkip_ || jumpPhase_ != JumpPhase::None || game_->movie() ||
           game_->menuFading() || game_->loading() || game_->choiceScreenDue() || game_->touchMode();
}

void GameSession::draw(int width, int height, GLuint target, float part, bool settling) {
    struct Done {
        uint64_t frame;
        bool shown;
        ~Done() {
            if (shown) PhaseTimes::frameDone(frame);
        }
    } done{game_->player().frame(), !settling};  // after the scope below
    PhaseTimes::Scope timed(PhaseTimes::Draw);
    if (!settling) {
        between_ = part;
        passed_ = part > 0;
        const uint64_t id = game_->player().stage().transition.id;
        renderer_->setKeepsFrame(!smooth_ || drawn_ != id);
        if (part <= 0) drawn_ = id;
        owed_ = drawn_ != id;
        viewW_ = width, viewH_ = height;
    }
    if (auto* mv = game_->movie()) {
        renderer_->renderMovie(mv->rgba().data(), mv->width(), mv->height(), mv->changed, width, height, target);
        mv->changed = false;
        return;
    }
    auto& p = game_->player();
    // The scripts' quads: the frame's, or `part` of the way to the next where that is foreseen.
    const cs2::MenusAhead* menus = part > 0 ? game_->menusAhead() : nullptr;
    const auto quads = [&](const cs2::FesInstance& f, bool whole = false) {
        if (menus && !whole) {
            if (auto it = menus->ways.find(&f); it != menus->ways.end()) return it->second.at(part);
        }
        return f.draw(p.frame());
    };
    renderer_->setWindowGoesOn(menus && menus->window);
    std::vector<cs2::FesQuad> overlay;
    // `baseimg`: the picture the scripts' screen keeps under them (title to config and back).
    // Fitted: drawn only while no story runs, and dropped as the story starts and ends
    // (Game::execKcs / endKcs). Cyanotype's prologue starts with the splash's white still set
    // and shows on PC; where the screen draws it beside the story is not traced.
    if (!game_->sceneRunning()) overlay = game_->baseImage();
    if (game_->sceneRunning()) {
        for (const auto& r : game_->residents()) {  // the resident scripts (adv.xml regident)
            if (!r) continue;
            auto q = quads(*r);
            overlay.insert(overlay.end(), q.begin(), q.end());
        }
        for (const auto& d : p.displayScripts()) {  // `fesds` slots (date and place cards)
            if (!d) continue;
            auto q = quads(*d);
            overlay.insert(overlay.end(), q.begin(), q.end());
        }
    }
    if (p.overlay()) {
        auto q = quads(*p.overlay());
        overlay.insert(overlay.end(), q.begin(), q.end());
    }
    std::vector<cs2::FesQuad> under;
    // The base image while a story runs: on its own plane at depth 1000, under the story's planes
    // (cs2.exe 0x5f3c80), so it shows where nothing covers it (under a `fes` screen).
    if (game_->sceneRunning()) under = game_->baseImage();
    if (auto* flow = game_->flow()) {
        // Title and menu screens: over the story, but for those that stay up under it while it runs
        // (StageRenderer::setUnderQuads; a wipe of their own covers the whole screen).
        // (As a story starts over them the renderer keeps them as they are in the frame.)
        for (auto& q : quads(*flow, game_->sceneRunning() && !renderer_->hadUnder())) {
            const bool low = game_->sceneRunning() && q.layer < StageRenderer::kUnderStory && !q.texture.starts_with("@wipe:");
            (low ? under : overlay).push_back(std::move(q));
        }
    }
    renderer_->setUnderQuads(std::move(under));
    std::vector<cs2::FesQuad> top;
    // The choice screen under a menu or the log over it, gone with the story while a menu hides it
    // (menuHidesStory). With the window it goes in one list by priority, as the engine draws every
    // FE plane (Nekopara cs2.exe 0x67b800, comparator 0x678ee0, FE plane depth = PRI 0x65cca0;
    // grisaia.exe 0x52f600): the select scripts' planes (50000-55000) under the window scripts'
    // (57000-60000), a confirm dialog the window starts (Happiness 2: 61000, 62000) over both.
    std::vector<cs2::FesQuad> choice;
    if (auto* sel = game_->selectScreen(); sel && !game_->menuHidesStory()) choice = quads(*sel);
    if (auto* sys = game_->systemScreen()) top = quads(*sys);
    renderer_->setScreenFade(fade(part));
    renderer_->setStoryHidden(game_->menuHidesStory());
    // Under a `fes` / `fesjs` screen the story's planes, images and E-mote banks are off (the screen
    // itself and its own wipes are not, so setStoryHidden would not do).
    cs2::Stage bare;
    if (p.screenHidesStory()) bare = p.stage().withoutPictures();
    const cs2::Stage& stage = p.screenHidesStory() ? bare : p.stage();
    auto& ws = game_->windowScript();
    if (ws.active() && game_->sceneRunning()) {
        float a = std::clamp(p.stage().window.alpha.value(p.frame()), 0, 255) / 255.0f;
        std::vector<cs2::FesQuad> window, side;
        const bool shown = !windowHidden_ && !game_->logOpen();
        // (A foreseen way has the window's opacity in it.)
        if (shown) window = menus && menus->ways.count(ws.instance()) ? quads(*ws.instance()) : ws.draw(p.frame(), a);
        // The scripts beside the window (touch mode's paw; they show and hide themselves) are in the
        // same list, made with the window: after its planes on a tie, before the choice screen's.
        if (shown) {
            for (const auto& s : ws.side()) {
                auto q = quads(*s);
                side.insert(side.end(), q.begin(), q.end());
            }
            choice = StageRenderer::windowBand(side, choice, INT32_MIN, INT32_MAX);
        }
        renderer_->setDepthQuads(std::move(choice));
        renderer_->setWindowOrder(ws.order());
        if (settling) renderer_->settle(stage, p.frame(), width, height, overlay, &window, &top);
        else renderer_->render(stage, {p.frame(), part}, width, height, target, overlay, &window, &top);
        if (auto end = renderer_->novelTextEnd(); end && ws.setTextEnd(end->first, end->second)) game_->dropMenusAhead();
    } else {
        renderer_->setDepthQuads(std::move(choice));
        if (settling) renderer_->settle(stage, p.frame(), width, height, overlay, nullptr, &top);
        else renderer_->render(stage, {p.frame(), part}, width, height, target, overlay, nullptr, &top);
    }
    if (!jumping_ && !settling) loadAhead();
}

void GameSession::loadAhead() {
    PhaseTimes::Scope timed(PhaseTimes::Look);
    auto& p = game_->player();
    p.lookAhead();
    if (preparedSerial_ != p.picturesSerial()) {
        preparedSerial_ = p.picturesSerial();
        renderer_->prepare(p.picturesAhead(), p.frame());
    }
    renderer_->warm(p.modelsReady());
}

std::optional<Session::Dialog> GameSession::dialog() {
    auto* screen = activeScreen();
    const cs2::FesInstance::Dialog* d = screen ? screen->dialog() : nullptr;
    if (!d) return std::nullopt;
    return Dialog{d->serial, d->input, d->title, d->message, d->value, d->maxChars, d->type, d->cancel};
}

void GameSession::answerDialog(bool ok, const std::string& valueUtf8) {
    settle();
    game_->dropMenusAhead();
    if (auto* screen = activeScreen()) screen->answerDialog(ok, valueUtf8);
}

cs2::FesInstance* GameSession::activeScreen() { return game_->inputScreen(); }

const Session::Cursor* GameSession::cursor() {
    const cs2::CursorImage* c = game_->cursor();
    if (!c) return nullptr;
    if (c != cursorFrom_) {
        cursorFrom_ = c;
        cursor_ = Cursor{cursor_.serial + 1, c->width, c->height, c->argb, c->hotX, c->hotY};
    }
    return &cursor_;
}

void GameSession::pointerMove(float x, float y) {
    // Behind a held press a move waits too, so the screen sees move, update, press, move.
    if (!heldButtons_.empty()) {
        heldButtons_.push_back({0, false, x, y, true});
        return;
    }
    applyPointer(x, y);
}

// Only the screen that takes the input tests its hover again after an enable change; the others
// wait until they take it again (FesInstance::setInputOff).
void GameSession::markInputTargets() {
    cs2::FesInstance* active = activeScreen();
    if (auto* sys = game_->systemScreen()) sys->setInputOff(sys != active);
    if (auto* sel = game_->selectScreen()) sel->setInputOff(sel != active);
    if (auto* fl = game_->flow()) fl->setInputOff(fl != active);
    if (auto* ov = game_->player().overlay()) ov->setInputOff(ov != active);
    game_->windowScript().setInputOff((active != nullptr && active != game_->selectScreen()) || windowHidden_);
}

void GameSession::applyPointer(float x, float y) {
    // (What a script does as the pointer comes over it may start a wipe from the frame, or change what a thumbnail has.)
    if (renderer_->hadOverlay()) settle();
    game_->dropMenusAhead();
    // Moved from where the scripts' one pointer is (an `automove` may have put it elsewhere).
    float vx = mouseVX_, vy = mouseVY_;
    const bool known = game_->pointer(vx, vy);
    renderer_->toVirtual(x, y, mouseVX_, mouseVY_);
    game_->notePointer(mouseVX_, mouseVY_);  // the scripts' one pointer
    if (!known || mouseVX_ != vx || mouseVY_ != vy) pointerMoved_ = true;
    if (auto* screen = activeScreen()) {
        // At a choice the window's buttons take the pointer too (sscript's choice state leaves the
        // window up and its slots on: Save, Load, Config, Log, Hide). Where the window's entry is
        // over the choice screen's (its confirm dialog's low button), the choice screen has no hover.
        if (screen == game_->selectScreen() && windowOverSelect(false)) screen->clearHover();
        else screen->pointerMove(mouseVX_, mouseVY_);
        if (screen == game_->selectScreen() && !windowHidden_) game_->windowScript().pointerMove(mouseVX_, mouseVY_);
        return;
    }
    if (!windowHidden_) game_->windowScript().pointerMove(mouseVX_, mouseVY_);
    renderer_->setHoveredChoice(renderer_->choiceAt(game_->player().stage(), mouseVX_, mouseVY_));
}

void GameSession::mouseButton(int button, bool down, float x, float y) {
    settle();
    if (!heldButtons_.empty()) {  // behind a held press: in order
        heldButtons_.push_back({button, down, x, y});
        return;
    }
    applyPointer(x, y);
    // On PC the pointer always rests over a button for an update or more before a click reaches it:
    // the FE update's hover tracker (amakanoPlus.exe 0x6141c0) runs FOCUS, the screen's statements
    // see the hover (the birthday calendar reads the day under the pointer while focused), and the
    // press comes as an input of its own (0x616530, 0x702010). A touch brings the pointer and the
    // press together, so a press that came with the pointer's move (and what follows it) waits for
    // the end of the next step, after one update with the hover (fitted: the engine has no touch).
    if (activeScreen() && !game_->movie() && down && pointerMoved_) {
        heldButtons_.push_back({button, down, x, y});
        return;
    }
    deliverButton(button, down, x, y);
}

void GameSession::deliverButton(int button, bool down, float x, float y) {
    applyPointer(x, y);  // (drops what was foreseen of the scripts)
    bool right = button == KeyMap::RightButton;
    if (auto* mv = game_->movie()) {
        // A movie takes the clicks: its mode says which end it (2 left, 1 right).
        if (!down && (mv->skipMode & (right ? 1 : 2))) game_->endMovie();
        return;
    }
    if (auto* screen = activeScreen()) {
        if (screen == game_->selectScreen()) {
            selectButton(button, down, right);
            return;
        }
        // FE screens get the buttons as such; a left press also raises the script's click flag,
        // which hurries its waits (keyskip; FesInstance::mouseDown). A press that is cancelled (it
        // became a touch gesture) never releases and takes its flag back.
        if (down) screen->mouseDown(mouseVX_, mouseVY_, right);
        else screen->mouseUp(mouseVX_, mouseVY_, right);
        return;
    }
    if (!game_->sceneRunning() || game_->menuFading()) return;  // a menu's fade takes no clicks
    // The message window's own buttons (Skip, Auto, ...) take the click before the story does.
    auto& ws = game_->windowScript();
    if (!windowHidden_ && (down ? ws.mouseDown(mouseVX_, mouseVY_, right) : ws.mouseUp(mouseVX_, mouseVY_, right))) {
        return;
    }
    if (game_->touchMode()) return;  // the touch script has the clicks (its full-screen button)
    if (!right && !down && game_->player().state() == cs2::ScenePlayer::State::Choice && !windowHidden_ &&
        !game_->choiceScreenOpen()) {
        int idx = renderer_->choiceAt(game_->player().stage(), mouseVX_, mouseVY_);
        if (idx >= 0) choose(static_cast<size_t>(idx));
        return;
    }
    // Story actions bound to mouse buttons happen on the click (release); a cancelled press does nothing.
    if (down) {
        mousePending_ = button;
        return;
    }
    if (mousePending_ != button) return;
    mousePending_ = 0;
    storyInput(button, true, true);
    storyInput(button, true, false);
}

void GameSession::selectButton(int button, bool down, bool right) {
    // At a choice the engine's input reaches the choice screen, the window script and sscript's
    // request handler, whose choice state (Nekopara 0x0e2d50, Cyanotype 0x0f5a57, Amakano 2
    // 0x0f4b0e, Fruit 0x0a583c) acts on requests 0, 3, 15, 17 and 19-23 and passes the rest on to
    // the scripts (native 108). A left press goes to the choice screen as before (its buttons, its
    // click flag: request 0 with the window up passes it on, Nekopara 0x0e2ef2); one it did not
    // take goes to the window's buttons, else to the story. A right press is the story's (the
    // menu or Hide, as the game's keys have it), after the window's own buttons, as away from a
    // choice; the select scripts read no right click.
    //
    // Where both the choice screen and the window's scripts have a button (or a low button) under
    // the pointer, the higher input entry takes it: the engine keeps one list of every script's
    // entries by priority (kcTaskInput, amakano2SPlus.exe 0x5d3d30 / merge 0x5d2de0; Amakano 2's
    // cs2.exe 0x577b80; grisaia.exe 0x4b8270; see FesInstance::entryPri). A confirm dialog the
    // window starts at a choice (Happiness 2's quick save and Suspend; its `basebtnpri 50000`)
    // thus keeps the press from the options under it (their buttons PRI 10000), and the release,
    // which sets the click here (FesInstance::mouseUp), follows the press.
    auto* screen = game_->selectScreen();
    auto& ws = game_->windowScript();
    SelectPress& target = selectPress_[button & 7];
    if (down) {
        target = SelectPress::None;
        const bool over = !right && windowOverSelect(true);
        if (!right && !over && screen->mouseDown(mouseVX_, mouseVY_, right)) return;
        if (game_->menuFading()) return;
        if (!windowHidden_ && ws.mouseDown(mouseVX_, mouseVY_, right)) {
            target = over ? SelectPress::WindowOver : SelectPress::Window;
            return;
        }
        target = SelectPress::Story;
        mousePending_ = button;
        return;
    }
    const SelectPress was = std::exchange(target, SelectPress::None);
    if (!right && was != SelectPress::WindowOver) screen->mouseUp(mouseVX_, mouseVY_, right);
    if (was == SelectPress::Window || was == SelectPress::WindowOver) {
        ws.mouseUp(mouseVX_, mouseVY_, right);
    } else if (was == SelectPress::Story && mousePending_ == button) {
        mousePending_ = 0;
        if (!right) {
            // A left click is request 0 (or 2, which the state passes on): it only brings a hidden
            // window back (Nekopara 0x0e2e50; else passed on, 0x0e2ef2), whatever skip or auto do.
            if (windowHidden_ && !game_->loading() && jumpPhase_ == JumpPhase::None) {
                windowHidden_ = false;
                game_->selectWindowShown(true, true);
            }
            return;
        }
        storyInput(button, true, true);
        storyInput(button, true, false);
    }
}

bool GameSession::windowOverSelect(bool press) {
    auto* screen = game_->selectScreen();
    if (!screen || windowHidden_) return false;
    auto win = game_->windowScript().inputRankAt(mouseVX_, mouseVY_, press);
    if (!win) return false;
    auto sel = screen->inputRankAt(mouseVX_, mouseVY_, press);
    return sel && win->above(*sel);
}

namespace {
// Scroll actions of the key table, as FE scripts see them (_SCRL_U_, _SCRL_D_, _PAGE_U_, _PAGE_D_).
void scrollScreen(cs2::FesInstance& screen, const KeyMap& km, int code, bool mouse) {
    static const KeyMap::Action actions[4] = {KeyMap::ScrollUp, KeyMap::ScrollDown, KeyMap::PageUp, KeyMap::PageDown};
    for (int k = 0; k < 4; ++k) {
        if (mouse ? km.mouseSlot(actions[k], code) : km.keySlot(actions[k], code)) screen.scroll(k);
    }
}
}  // namespace

void GameSession::wheel(int steps) {
    settle();
    game_->dropMenusAhead();
    int code = steps > 0 ? KeyMap::WheelUp : KeyMap::WheelDown;
    if (auto* screen = activeScreen(); screen && screen != game_->selectScreen()) {
        for (int i = 0; i < std::abs(steps); ++i) scrollScreen(*screen, game_->keyMap(), code, true);
        return;
    }
    if (!game_->sceneRunning() || game_->touchMode()) return;
    for (int i = 0; i < std::abs(steps); ++i) {
        storyInput(code, true, true);
        storyInput(code, true, false);
    }
}

void GameSession::key(int vk, bool down) {
    settle();
    game_->dropMenusAhead();
    const auto& km = game_->keyMap();
    const bool confirm = km.keySlot(KeyMap::Confirm, vk) != 0;
    const bool confirmPress = confirm && down && confirmKey_ != vk;
    if (confirmPress) {
        confirmKey_ = vk;
        confirmTaken_ = false;
    }
    if (confirm && !down) {
        if (confirmKey_ == vk) confirmKey_ = 0;
        if (auto* screen = activeScreen()) screen->keyRelease();
        game_->windowScript().keyRelease();
    }
    if (auto* mv = game_->movie()) {
        // Force Skip is still a held key while a movie plays: sscript asks for it each frame
        // (0x0153f4), so a press or release here counts once the movie is over.
        if (km.keySlot(KeyMap::ForceSkip, vk)) forceSkip_ = down;
        // A movie takes the keys as its clicks: Confirm is request 0, which the left click's bit
        // allows, Cancel request 1, the right click's (movie.kcs 0x000742).
        if (down &&((km.keySlot(KeyMap::Confirm, vk) && (mv->skipMode & 2)) || (km.keySlot(KeyMap::Cancel, vk) && (mv->skipMode & 1))))
            game_->endMovie();
        return;
    }
    // Releasing the Force Skip key ends it wherever input is going now: it may have been pressed in
    // the story before a menu or screen came up (or the story ended) while it was held.
    if (!down && km.keySlot(KeyMap::ForceSkip, vk)) forceSkip_ = false;
    if (auto* sel = game_->selectScreen(); sel && sel == activeScreen()) {
        // At a choice the keys are the story's requests (selectButton), but for Confirm while the
        // window is up, which its state passes on to the screen (request 0, Nekopara 0x0e2e50).
        if (down && confirm) {
            if (confirmPress) confirmTaken_ = true;
            if (!windowHidden_) {
                // The choice screen's entries and the window's scripts', its dialog's among them, by
                // priority (FesInstance::keyPress).
                std::vector<cs2::FesInstance::KeyEntry> entries;
                sel->keyEntries(entries);
                game_->windowScript().keyEntries(entries);
                if (confirmPress) cs2::FesInstance::keyPress(std::move(entries));
            } else if (!game_->loading() && !game_->menuFading()) {
                windowHidden_ = false;  // request 0 on the hidden window (selectButton)
                game_->selectWindowShown(true, true);
            }
            return;
        }
        if (game_->sceneRunning() && !game_->touchMode()) storyInput(vk, false, down);
        else if (down && km.keySlot(KeyMap::ForceSkip, vk)) forceSkip_ = true;
        return;
    }
    if (auto* screen = activeScreen()) {
        // The FE scripts ask whether the Force Skip key is held each update (FesInstance::tick),
        // whatever screen is up.
        if (down && km.keySlot(KeyMap::ForceSkip, vk)) forceSkip_ = true;
        if (!down) return;
        auto& s = screen->top();
        // Confirm is a left press on the button that has the focus (FesInstance::keyPress); Cancel is
        // the right button (_CLICK_R_); scroll keys scroll.
        if (confirm) {
            if (confirmPress) {
                confirmTaken_ = true;
                std::vector<cs2::FesInstance::KeyEntry> entries;
                screen->keyEntries(entries);
                cs2::FesInstance::keyPress(std::move(entries));
            }
        } else if (km.keySlot(KeyMap::Cancel, vk)) s.click(mouseVX_, mouseVY_, true);
        scrollScreen(*screen, km, vk, false);
        return;
    }
    if (!game_->sceneRunning() || game_->touchMode()) return;
    if (confirm && down && !confirmPress && confirmTaken_) return;
    // The window's buttons are over the story's full-screen one, for the keys as for the mouse.
    if (confirmPress && !windowHidden_ && !game_->menuFading()) {
        std::vector<cs2::FesInstance::KeyEntry> entries;
        game_->windowScript().keyEntries(entries);
        if (cs2::FesInstance::keyPress(std::move(entries))) {
            confirmTaken_ = true;
            return;
        }
    }
    storyInput(vk, false, down);
}

void GameSession::storyInput(int code, bool mouse, bool down) {
    // The engine tries the input's bindings one by one until something takes it (KeyMap::actions).
    // To sscript each is the request of its number; one it has nothing to do with it passes on
    // (native 108 on its full-screen button: cs2.exe 0x648940, grisaia.exe 0x51b8e0). So in
    // Grisaia, where a right click is request 19, then 23, then 3, it opens the menu, but in auto or
    // skip (19's and 23's buttons off) it stops that.
    const std::vector<int> actions = game_->keyMap().actions(code, mouse);
    for (int action : actions) {
        if (action == KeyMap::ForceSkip) {  // held, not pressed: sscript asks for it each frame (0x0153f4)
            forceSkip_ = down;
            return;
        }
        if (!down) continue;
        if (action == KeyMap::Cancel) {
            // Request 1 (0x0dbcd0) only acts in the extras' viewer (boot -5): to its `cancellabel`.
            if (game_->cancelViewer()) return;
            continue;
        }
        if (slotOn(action) && storyAction(action)) return;
    }
}

bool GameSession::slotOn(int action) const {
    int slot = -1;
    switch (action) {
    case KeyMap::SkipMode: slot = 0; break;
    case KeyMap::AutoMode: slot = 1; break;
    case KeyMap::MessageLog: slot = 2; break;
    case KeyMap::NextOption: slot = 3; break;
    case KeyMap::PrevOption: slot = 4; break;
    case KeyMap::OptionsInGame: slot = 5; break;
    case KeyMap::SaveMenu: slot = 6; break;
    case KeyMap::LoadMenu: slot = 7; break;
    case KeyMap::ReplayVoice:
    case KeyMap::ReplayVoice2: slot = 9; break;
    case KeyMap::QuickSave: slot = 10; break;
    case KeyMap::QuickLoad: slot = 11; break;
    default: return true;  // the rest have no button, or test it themselves (HideWindow)
    }
    // While the window is hidden, however that came about, saving and loading are off; the settings
    // and the hide button stay (Nekopara 0x0a9a43..0x0a9e28, Fruit 0x080825..0x080c0a; not at a
    // choice, 0x07de7c).
    const auto& p = game_->player();
    if ((slot == 6 || slot == 7 || slot == 10 || slot == 11) && p.state() != cs2::ScenePlayer::State::Choice &&
        (windowHidden_ || !p.stage().window.visible)) {
        return false;
    }
    return game_->windowScript().slotOn(slot);
}

bool GameSession::storyAction(int action) {
    auto& p = game_->player();
    // Nothing reads input while a load or Skip to Next Option fades.
    if (game_->loading() || game_->menuFading() || jumpPhase_ != JumpPhase::None) return true;
    switch (action) {
    case KeyMap::AdvanceText:
        // sscript's handler for the advance action (request 2, Nekopara 0x0dbd9c; the action is
        // KEYCUSTOMIZE key02, a click or Enter): while skip runs it only stops skip; while auto runs
        // it stops auto, unless autoleft is on (Game::autoLeft; Fruit's 0x0a0239 always stops it),
        // when the text moves on and auto keeps going, the window hidden or not. A click that stops
        // a mode does not advance, and the window comes back (MES_SHOW 1); without a mode a click
        // on a hidden window only brings it back. In Nekopara the window's buttons are all off in
        // auto (its SETBUTTON's `btn enable 0`), so a click on the auto button comes here too.
        if (skipping_ || jumping_) {
            skipping_ = jumping_ = windowHidden_ = false;
            return true;
        }
        if (auto_ && !game_->autoLeft()) {
            auto_ = windowHidden_ = false;
            return true;
        }
        if (windowHidden_ && !auto_) {
            windowHidden_ = false;
            game_->selectWindowShown(true, true);  // at a choice, request 0 (Game::selectWindowShown)
            return true;
        }
        if (p.state() != cs2::ScenePlayer::State::Choice) advance();
        return true;
    case KeyMap::HideWindow:
        // Request 3 (Nekopara 0x0dca57; the same in all 15 sscripts): it stops skip, else auto
        // whatever autoleft is, and the window comes back (MES_SHOW 1). Only without a mode, and
        // with its button (slot 8) on, does it hide the window or show it again, but not while
        // `frameoff` keeps it away. With autoleft on, a right click, Esc or Space (as the game's
        // keys have it) is the only way out of auto in Nekopara, whose window buttons are off then.
        if (skipping_ || jumping_) {
            skipping_ = jumping_ = windowHidden_ = false;
            return true;
        }
        if (auto_) {
            auto_ = windowHidden_ = false;
            return true;
        }
        if (!game_->windowScript().slotOn(8)) return false;
        {
            const bool was = windowHidden_;
            windowHidden_ = !windowHidden_ && p.stage().window.visible;
            // At a choice its screen sleeps with the window and wakes with it (request 3).
            if (windowHidden_ != was) game_->selectWindowShown(!windowHidden_);
        }
        return true;
    case KeyMap::SkipMode: skipping_ = !skipping_; return true;
    case KeyMap::AutoMode: autoRequest(); return true;
    case KeyMap::AutoSpeedUp:
    case KeyMap::AutoSpeedDown:
        // Requests 24 / 25 (Yukikoi's sscript 0x0ee3a1 / 0x0ee433): with adv.xml etc/automag, while
        // auto runs, its level doubles or halves. Their default keys F4 / Z are Auto's too, which
        // wins them (the earlier action); F5 / X slow auto down.
        if (auto_ && game_->autoMagEnabled()) game_->stepAutoLevel(action == KeyMap::AutoSpeedUp);
        return true;
    case KeyMap::NextOption:
        if (p.state() != cs2::ScenePlayer::State::Choice && jumpPhase_ == JumpPhase::None) {
            skipping_ = auto_ = false;
            jumpPhase_ = JumpPhase::Hold;
            jumpFrame_ = 0;
            // Its first step hides the `fesds` slots (sscript state 2 step 0: Amakano 1 0x0c1a2f at
            // 0x0c1b7a, Happiness 2 0x0d15dd, Amakano 2 0x0d0a1a, Nekopara 0x0c7795).
            p.showDisplayScripts(false);
        }
        return true;
    case KeyMap::PrevOption:
        skipping_ = jumping_ = false;
        game_->returnToLastChoice();
        return true;
    case KeyMap::QuickSave:
        captureThumbnail();
        if (game_->quickSave()) game_->windowScript().quickSaved();
        return true;
    case KeyMap::QuickLoad:
        skipping_ = jumping_ = false;
        game_->quickLoad();
        return true;
    case KeyMap::SaveMenu:
    case KeyMap::LoadMenu:
    case KeyMap::OptionsInGame:
        // Requests 19 and 20 open the save / load script (state 7: Nekopara 0x0dc5ea / 0x0dc6b2), 23
        // `config` (state 19: 0x0dcc1a, 0x0d54c9), as the window's buttons do.
        systemRequest(action);
        return true;
    case KeyMap::ReplayVoice:
    case KeyMap::ReplayVoice2: game_->replayVoice(); return true;
    case KeyMap::MessageLog:
        skipping_ = jumping_ = false;
        game_->openLog(!windowHidden_);
        return true;
    default: return false;
    }
}

void GameSession::pointerUp(float x, float y) {
    mouseButton(KeyMap::LeftButton, true, x, y);
    mouseButton(KeyMap::LeftButton, false, x, y);
}

void GameSession::stepJump() {
    switch (jumpPhase_) {
    case JumpPhase::None:
        return;
    case JumpPhase::Hold:
    case JumpPhase::Out:
    case JumpPhase::In:
        if (++jumpFrame_ < kJumpFadeFrames) return;
        jumpFrame_ = 0;
        if (jumpPhase_ == JumpPhase::Hold) {
            jumpPhase_ = JumpPhase::Out;
        } else if (jumpPhase_ == JumpPhase::Out) {
            jumpPhase_ = JumpPhase::Run;
            jumping_ = true;
        } else {
            jumpPhase_ = JumpPhase::None;
            // The last step, after the fade back, shows them again (step 11: Amakano 1 0x0c198e,
            // Happiness 2 0x0d13eb, Amakano 2 0x0d0828, Nekopara 0x0c75a3).
            game_->player().showDisplayScripts(true);
        }
        return;
    case JumpPhase::Run:
        // The run ends where Skip to Next Option stops (a choice, unread text, a `jumpstop`).
        if (!jumping_) jumpPhase_ = JumpPhase::In;
        return;
    }
}

float GameSession::jumpFade(float part) const {
    const float t = (static_cast<float>(jumpFrame_) + part) / static_cast<float>(kJumpFadeFrames);
    switch (jumpPhase_) {
    case JumpPhase::Out: return t;
    case JumpPhase::Run: return 1.0f;
    case JumpPhase::In: return 1.0f - t;
    default: return 0.0f;
    }
}

void GameSession::captureThumbnail() {
    settle();
    // A screen took the picture already (`_SYS_FEXSEL_CAPTURE`, before it fades itself out): the
    // save uses that one (sscript keeps it in m[0x84530], native 113).
    if (std::exchange(thumbnailHeld_, false)) return;
    int w = game_->thumbnailWidth(), h = game_->thumbnailHeight();
    game_->setThumbnail(w, h, renderer_->captureThumbnail(w, h));
}

void GameSession::cancelPress() {
    game_->dropMenusAhead();
    mousePending_ = 0;
    for (auto& t : selectPress_) t = SelectPress::None;
    // A held press goes with the gesture; a release held after it is no click either.
    heldButtons_.clear();
    if (auto* screen = activeScreen()) screen->cancelPress();
    game_->windowScript().cancelPress();
}

void GameSession::advance() {
    advancePending_ = true;  // run by the next step, before its tick (see step())
}

bool GameSession::forceSkipOn() const {
    return frontForceSkip_ || (forceSkip_ && game_->forceSkipCounts(auto_));
}

bool GameSession::skipModeOn() const {
    return skipping_ && game_->skipModeCounts(auto_);
}

void GameSession::releaseHeld() {
    forceSkip_ = false;
    confirmKey_ = 0;
}

void GameSession::windowActive(bool active) {
    // cs2.exe's window procedure at WM_ACTIVATE (Nekopara 0x5316a0, Cyanotype 0x441e2c): losing the
    // focus does nothing while the activewindow setting is on, the engine's default (0x53181c tests
    // the field setconf's activewindow writes, 0x77e6c6). With it off the engine notes the master
    // volume, which it sets back unchanged when the focus returns (0x531830 / 0x5317fd), and sends
    // its script message 0x1f (0x531854), which sscript keeps for its next update (0xffff0019 at
    // 0x011755; see step()). Input is left alone. Only Nekopara's, Amakano 2's, Cyanotype's,
    // Happiness 2's, LSG's and Yukikoi's sscripts take the message, and only Cyanotype's config
    // offers the setting.
    if (!active && game_->focusLossStopsModes()) focusLost_ = true;
}

void GameSession::suspend() {
    settle();
    game_->dropMenusAhead();
    // Going to the background (Android) is the window losing the focus; a key held then may be let
    // go of unheard.
    windowActive(false);
    confirmKey_ = 0;
    // The app is closing or going to the background: the story's place is kept as an autosave (the
    // title's Continue picks it up, as after quitting the original), and global data is written.
    if (game_->sceneRunning() && !game_->systemScreen() && !game_->choiceScreenOpen()) {
        captureThumbnail();
        game_->autosave();
    }
    game_->saveGlobal();
}

bool GameSession::returnToTitle() {
    if (!game_->sceneRunning()) return false;
    settle();
    game_->dropMenusAhead();
    skipping_ = jumping_ = auto_ = false;
    jumpPhase_ = JumpPhase::None;
    captureThumbnail();
    game_->autosave();
    game_->retTitle();
    return true;
}

bool GameSession::openSettings() {
    // The original menu bar's settings open the engine's own Windows dialogs (cs2conf); the game's
    // own options stand in (fitted): its settings request, or the menu a right click opens where it
    // opens one (the Grisaia games', Hatsumira's, Himawari's and Yukikoi's system menu, request 19:
    // the `config` of all but Fruit only opens it in a replay). In auto too, when a game's own
    // settings button may be off.
    if (!game_->sceneRunning() || game_->systemScreen() || game_->menuFading() || game_->loading() ||
        jumpPhase_ != JumpPhase::None)
        return false;
    systemRequest(game_->keyMap().mouseSlot(KeyMap::SaveMenu, KeyMap::RightButton) ? 19 : 23);
    return game_->systemScreen() != nullptr || game_->menuFading();
}

std::vector<std::string> GameSession::languages() const {
    std::vector<std::string> names;
    for (const auto& l : game_->languages()) names.push_back(l.name);
    return names;
}

void GameSession::setLanguage(int index) {
    settle();
    game_->dropMenusAhead();
    game_->setLanguage(index);
    game_->saveGlobal();
}

void GameSession::choose(size_t index) {
    renderer_->setHoveredChoice(-1);
    // contskip / contauto: whether skip and auto carry on past a choice.
    if (!game_->conf("contskip", 0)) skipping_ = false;
    if (!game_->conf("contauto", 1)) auto_ = false;
    choicePending_ = static_cast<int64_t>(index);  // as a click: the next step makes it
}

}  // namespace nyan::render

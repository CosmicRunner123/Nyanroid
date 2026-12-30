#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

#include "nyan/cs2/fes_ahead.hpp"
#include "nyan/cs2/game.hpp"

namespace nyan::cs2 {

const MenusAhead* Game::menusAhead() const {
    return menusAhead_ && menusAhead_->frame == player_.frame() ? menusAhead_.get() : nullptr;
}

void Game::dropMenusAhead() {
    if (menusAhead()) menusBefore_ = std::move(menusAhead_);
    menusAhead_.reset();
}

FesInstance* Game::inputScreen() {
    if (systemScreen_) return systemScreen_.get();
    if (selectScreen_) return selectScreen_.get();
    if (!sceneRunning_ && flow_) return flow_.get();
    return player_.overlay();
}

const MenusAhead& Game::foreseeMenus(const MenuView& view) {
    if (menusAhead()) return *menusAhead_;
    menusAhead_ = std::make_unique<MenusAhead>();
    MenusAhead& ahead = *menusAhead_;
    const uint64_t frame = ahead.frame = player_.frame();

    // The scripts in the order Game::tick updates them. `drawn`: seen as things are; `wipes`: the renderer draws its
    // wipes of the screen (they are in the list over the story).
    struct Script {
        FesInstance* live;
        bool drawn, wipes, off;
    };
    std::vector<Script> scripts;
    const FesInstance* active = inputScreen();
    const auto add = [&](FesInstance* f, bool drawn, bool wipes, std::optional<bool> off = std::nullopt) {
        if (f) scripts.push_back({f, drawn, wipes, off ? *off : f->inputOff()});
    };
    const bool story = !menuHidesStory();
    add(player_.overlay(), story, true, player_.overlay() != active);
    for (const auto& d : player_.displayScripts()) add(d.get(), sceneRunning_ && story, true);
    add(flow_.get(), story, true, flow_.get() != active);
    if (sceneRunning_) {
        for (const auto& r : residents_) add(r.get(), story, true);
    }
    add(selectScreen_.get(), story, false, selectScreen_.get() != active);
    add(systemScreen_.get(), true, false, systemScreen_.get() != active);
    const MessageWindow& w = player_.stage().window;
    const bool windowDrawn = sceneRunning_ && story && view.windowShown;
    const size_t windowFrom = scripts.size();
    if (sceneRunning_) {
        const bool off = (active && active != selectScreen_.get()) || view.windowHidden;
        for (const auto& s : window_->side()) add(s.get(), windowDrawn, false, window_->inputOff(off, true));
        add(window_->instance(), windowDrawn && w.alpha.value(frame) > 0, false, window_->inputOff(off, false));
    }

    // Up to the last that is on the way anywhere: what comes after it changes nothing that is mixed.
    const bool windowSeen = windowDrawn && w.alpha.value(frame) > 0;  // (its fade in is seen from its first frame on)
    const bool fades = windowSeen && w.alpha.moves(frame), comes = windowSeen && player_.wipe() && w.revealed < w.revealTotal();
    std::vector<bool> goes(scripts.size());
    size_t end = 0;
    for (size_t i = 0; i < scripts.size(); ++i) {
        goes[i] = scripts[i].drawn && (scripts[i].live->goesOn(frame) || (fades && scripts[i].live == window_->instance()));
        if (goes[i] || (comes && i >= windowFrom)) end = i + 1;
    }
    const auto may = [&](size_t from) {
        return std::any_of(scripts.begin() + static_cast<std::ptrdiff_t>(from), scripts.end(), [](const Script& s) { return s.wipes && s.live->mayWipeNext(); });
    };
    // (A screen no copy ran for may do anything: end, start the story, load.)
    const auto untold = [&](size_t from) {
        return std::any_of(scripts.begin() + static_cast<std::ptrdiff_t>(from), scripts.end(), [&](const Script& s) {
            return s.live == systemScreen_.get() || s.live == selectScreen_.get() || s.live == player_.overlay() || (s.live == flow_.get() && !sceneRunning_);
        });
    };
    ahead.mayWipe = may(0);
    ahead.wholeNeeded = restartFlow_ || untold(0);
    if (end == 0 && !fades && !comes) return ahead;

    // The scripts as they stand, before the copies' variables are there.
    std::vector<std::optional<FesWay>> ways(scripts.size());
    for (size_t i = 0; i < end; ++i) {
        if (goes[i]) ways[i].emplace(*scripts[i].live, frame);
    }
    // The first `told` have met their copies. What was on its way before an input goes on, whatever is told now.
    const MenusAhead* before = menusBefore_ && menusBefore_->frame == frame ? menusBefore_.get() : nullptr;
    const auto finish = [&](size_t told) -> const MenusAhead& {
        const bool windowTold = ahead.window;
        ahead.window = windowTold || (windowDrawn && before && before->window);
        for (size_t i = 0; i < end; ++i) {
            if (!ways[i]) continue;
            const FesWay* was = nullptr;
            if (before) {
                if (auto it = before->ways.find(scripts[i].live); it != before->ways.end()) was = &it->second;
            }
            if (!was && (i >= told || (i >= windowFrom && !windowTold))) continue;
            if (scripts[i].live == window_->instance()) {
                const float now = std::clamp(w.alpha.value(frame), 0, 255) / 255.0f, next = std::clamp(w.alpha.value(frame + 1), 0, 255) / 255.0f;
                ways[i]->fade(now, w.alpha.moves(frame) && ahead.window ? next : now);
            }
            if (was) ways[i]->keep(*was);
            ahead.moves = ahead.moves || ways[i]->moves();
            ahead.ways.emplace(scripts[i].live, std::move(*ways[i]));
        }
        ahead.moves = ahead.moves || (ahead.window && (fades || comes));
        return ahead;
    };

    // What the next step does before or between the scripts' updates, which no copy sees: the story's lines, a fade's
    // turn, a request the front end has yet to answer, what the scripts are told after a load. Their pictures wait then.
    const bool screen = systemScreen_ || selectScreen_;
    const bool lines = sceneRunning_ && (view.linesRun || player_.mayCommitNext());
    if (choiceScreenDue() || restartFlow_ || quitRequested_ || movie_.open() || touchMode() || fadeTurnsNext() || lines || (residentScreen_ && !screen) ||
        (sceneRunning_ && (player_.loadCount() != residentLoads_ || player_.restoreCount() != windowRestores_ || player_.jumpCount() != residentJumps_)) ||
        (window_->instance() && window_->instance()->sendsWait()) || (player_.overlay() && player_.overlay()->sendsWait())) {
        return finish(0);
    }

    // Everything that reads or writes a variable now does so in the copy; the store's own nodes come back untouched.
    struct Lent {
        VarStore& live;
        VarStore copy;
        explicit Lent(VarStore& v) : live(v), copy(v) { std::swap(live, copy); }
        ~Lent() { std::swap(live, copy); }
    } lent{vars_};
    if (dictionaryVar_ >= 0 && dictionary_.loaded()) vars_.set(dictionaryVar_, 1);  // (as tick does)
    DryHost host(*this);
    ParticleEffect::GlobalsAhead particles;
    bool wipe = false, stopped = false;
    size_t done = 0;
    // The screen that takes the presses held back is met once they are in. (At a choice they may go to its screen or to
    // the window: they are input like any that comes later, not foreseen.)
    const bool pressed = !view.presses.empty() && active && active != selectScreen_.get();
    std::unique_ptr<FesInstance> takes;
    size_t takesAt = 0;
    for (; done < end && !stopped; ++done) {
        const Script& s = scripts[done];
        if (done >= windowFrom && !ahead.window) {
            // The window's update tells its scripts nothing then, and the text coming in is not through.
            const bool paw = !systemScreen_ && !selectScreen_ && !loading() && !player_.touchBanks().empty();
            const bool waiting = player_.state() == ScenePlayer::State::Input && w.revealed >= w.revealTotal();
            if (player_.mayRevealAllNext(view.textWipeEnds) || !window_->quietAt(w, waiting, frame + 1, player_.waitingAtPage()) ||
                (touchAttached_ && paw != touchEnabled_) || engineConfig_ != notifiedConfig_) break;
            ahead.window = true;
        }
        auto copy = s.live->lookAhead(host);
        copy->setInputOff(s.off);
        try {
            copy->tick(frame + 1);
        } catch (const FesInstance::Unforeseen&) {
            stopped = true;
        }
        // (One that ends is taken away, and what was under it goes on otherwise.)
        stopped = stopped || (copy->exited() && !s.live->exited());
        if (stopped) break;
        wipe = wipe || (s.wipes && copy->wipeStarts(frame + 1));
        if (pressed && s.live == active) takes = std::move(copy), takesAt = done;
        else if (ways[done]) ways[done]->meet(*copy, particles);
    }
    if (takes) {
        // (As GameSession::deliverButton. What a press does that no copy can tell is not foreseen either.)
        auto copy = takes->lookAhead(host);
        try {
            for (const MenuView::Press& p : view.presses) {
                host.movePointer(p.x, p.y);
                copy->pointerMove(p.x, p.y);
                if (p.move) continue;
                if (p.down) copy->mouseDown(p.x, p.y, p.right);
                else copy->mouseUp(p.x, p.y, p.right);
            }
            takes = std::move(copy);
        } catch (const FesInstance::Unforeseen&) {
        }
        wipe = wipe || (scripts[takesAt].wipes && takes->wipeStarts(frame + 1));
        if (ways[takesAt]) ways[takesAt]->meet(*takes, particles);
    }
    if (!stopped && done == end && end <= windowFrom && (fades || comes)) {
        ahead.window = !player_.mayRevealAllNext(view.textWipeEnds) && window_->quietAt(w, false, frame + 1, false);
    }
    // The window goes on as one: a script of it that could not be told keeps all of it.
    if (stopped && done >= windowFrom) ahead.window = false;
    // A sound that plays now may be over by the next update, which then does more than its copy did: that script and
    // those after it are not told as far as the frame's picture is wanted.
    size_t told = 0;
    while (told < done && !scripts[told].live->actsOnSoundEnd()) ++told;
    ahead.mayWipe = wipe || may(told);
    ahead.wholeNeeded = untold(told);
    return finish(done);
}

}  // namespace nyan::cs2

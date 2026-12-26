// What the games' scripts and screens do differently, one function for each kind of rules.
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

ScriptRules kanonScript() {
    ScriptRules r;
    r.slowWhenPicturesGo = true;
    r.datePicture = ScriptRules::DatePicture::Kanon;
    return r;
}

ScriptRules airScript() {
    ScriptRules r;
    r.lineEndUsesRewindInput = true;
    r.rebuildWaitsForPictures = true;
    r.lineDropsVoiceWhenHurrying = true;
    r.slowWhenPicturesGo = true;
    r.slowExceptFrames = 6;
    r.shakeListNotWhenSkipping = true;
    r.customMoveGroup = 2;
    r.datePicture = ScriptRules::DatePicture::Air;
    return r;
}

ScriptRules lunariaScript() {
    ScriptRules r;
    r.lineEndUsesRewindInput = true;
    r.customMoveList = true;
    r.jumpEndsWaits = true;
    r.rebuildWaitsForPictures = true;
    r.lineDropsVoiceWhenHurrying = true;
    r.alwaysSetsSepia = true;
    return r;
}

ScriptRules cartagraScript() {
    ScriptRules r;
    r.skipStopMarksUnread = true;
    r.voiceWaitsForFastRewind = true;
    r.lineEndUsesRewindInput = true;
    r.tasksFirstAfterJump = true;
    r.looksRememberEachTask = true;
    r.rebuildWaitsForPictures = true;
    r.preparesStateAgain = true;
    r.lineDropsVoiceWhenHurrying = true;
    r.typingSpeedAfterJump = -1;
    r.startsWaitedTaskAgain = true;
    r.mayEndWithSystemData = true;
    r.alwaysSetsSepia = true;
    r.loadKeepsSecondPlace = true;
    r.moveSkipEnds = true;
    r.wipeHasEdge = true;
    return r;
}

}  // namespace

ScriptRules scriptRulesFor(LucaGame game) {
    switch (game) {
        case LucaGame::Air: return airScript();
        case LucaGame::Lunaria: return lunariaScript();
        case LucaGame::Cartagra: return cartagraScript();
        case LucaGame::SummerPocketsRB: return cartagraScript();  // guess: not checked in SummerPocketsRB.exe
        case LucaGame::Loopers: return lunariaScript();           // guess: not checked in LOOPERS.exe
        case LucaGame::Kanon:
        case LucaGame::Unknown: break;
    }
    return kanonScript();
}

ScreenRules screenRulesFor(LucaGame game) {
    ScreenRules r;
    switch (game) {
        case LucaGame::Air:
        case LucaGame::Lunaria:
        case LucaGame::Loopers:  // guess: not checked in LOOPERS.exe
            r.groups = 9;
            break;
        case LucaGame::SummerPocketsRB:  // the groups are Data, the rest a guess: not checked in SummerPocketsRB.exe
        case LucaGame::Cartagra:
            if (game == LucaGame::SummerPocketsRB) r.groups = 7;
            r.layerScaleWaits = true;
            r.filmsGoOnByVariable = true;
            r.endsSnow = true;
            break;
        case LucaGame::Kanon:
        case LucaGame::Unknown: break;
    }
    return r;
}

}  // namespace nyan::luca

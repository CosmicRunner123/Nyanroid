// What the games' scripts do differently. (The screen's rules are in screen.cpp.)
#include "nyan/luca/tasks/script.hpp"

#include <algorithm>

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
    r.findsTextsByNumber = true;
    r.goesBackOncePerFrame = r.fastRewindGoesOn = true;
    r.lineEndUsesRewindInput = true;
    r.rebuildWaitsForPictures = true;
    r.lineDropsVoiceWhenHurrying = true;
    r.slowWhenPicturesGo = true;
    r.slowExceptFrames = 6;
    r.noTextEndsSearch = true;
    r.shakeListNotWhenSkipping = true;
    r.customMoveGroup = 2;
    r.wipeHasEdge = true;
    r.datePicture = ScriptRules::DatePicture::Air;
    r.forbiddenSkipStopsCtrl = true;
    r.layersCalmed = 10;
    r.restoreStopsShakeLists = true;
    return r;
}

ScriptRules lunariaScript() {
    ScriptRules r;
    r.findsTextsByNumber = true;
    r.layersCalmed = 10;
    r.goesBackOncePerFrame = r.fastRewindGoesOn = true;
    r.lineEndUsesRewindInput = true;
    r.customMoveList = true;
    r.wipeHasEdge = true;
    r.jumpEndsWaits = true;
    r.noTextEndsSearch = true;
    r.edgeWidth = 1920, r.edgeHeight = 1080;
    r.facesAskPlaces = true;
    r.rebuildWaitsForPictures = true;
    r.lineDropsVoiceWhenHurrying = true;
    r.alwaysSetsSepia = true;
    r.recordsNoPicture = 25417;  // 0x1402e0aa0
    r.skipModeRunsAtOnce = true;
    return r;
}

ScriptRules cartagraScript() {
    ScriptRules r;
    r.findsTextsByNumber = true;
    r.goesBackOncePerFrame = r.fastRewindGoesOn = true;
    r.preparesOnlyWhenStopped = true;
    r.endingsAnswerChoices = true;
    r.taskValuesKnowRunning = true;
    r.preparedIndexFollows = false;
    r.jumpKeepsTextNumber = true;
    r.repeatedTextEmptiesPlace = true;
    r.skipStopMarksUnread = true;
    r.voiceWaitsForFastRewind = true;
    r.lineEndUsesRewindInput = true;
    r.tasksFirstAfterJump = true;
    r.colour0RaisesNoCover = true;
    r.showsWithoutDrawInJump = true;
    r.looksRememberEachTask = true;
    r.restoreLooksAtFlip = true;
    r.restoreEndsAllWaits = true;
    r.rebuildWaitsForPictures = true;
    r.preparesStateAgain = true;
    r.lineDropsVoiceWhenHurrying = true;
    r.typingSpeedAfterJump = -1;
    r.startsWaitedTaskAgain = true;
    r.mayEndWithSystemData = true;
    r.alwaysSetsSepia = true;
    r.loadKeepsSecondPlace = true;
    r.moveSkipEnds = true;
    r.levelStopsAtFull = true;
    r.asksKeptMovesOfAllSlots = true;
    r.pictureThatStays = 65005;
    r.swingStartsAtRecordsCentre = true;
    r.facesAskPlaces = true;
    r.wipeHasEdge = true;
    r.quakeHasSlot = true;
    r.shakeWaitsForScreen = false;
    r.forbiddenSkipStopsCtrl = true;
    r.setSpeedSkipsBehindTasks = true;
    r.fastestKeyBeginsRewind = true;
    r.nextWholeKnowsWaits = true;
    r.unreadLineEndsFastestSkip = true;
    return r;
}

// HarmoniaFHD.exe. Its DRAW 0x140194240 has neither the slow end nor the date.
ScriptRules harmoniaScript() {
    ScriptRules r;
    r.skipModeRunsAtOnce = true;  // 0x1401f16d0
    r.nextWholeEndsVoiceWait = true;  // 0x14018d105
    r.onlyVoicedEndBlocks = r.blockEndResetsVoiceGap = false;
    r.waitEndsFinishing = true;
    return r;
}

// planetarian_SnowGlobe.exe.
ScriptRules snowGlobeScript() {
    ScriptRules r;
    r.findsTextsByNumber = true;  // 0x140195490
    r.noTextEndsSearch = true;
    r.goesBackOncePerFrame = true;  // 0x140211950
    r.fastRewindGoesOn = true;      // 0x1402136b0
    r.lineEndUsesRewindInput = true;
    r.wipeHasEdge = true;
    r.facesAskPlaces = true;           // 0x14020b753
    r.rebuildWaitsForPictures = true;  // 0x1402062c0
    r.lineDropsVoiceWhenHurrying = true;
    r.forbiddenSkipStopsCtrl = true;  // 0x14020eda0
    r.skipModeRunsAtOnce = true;      // 0x1402047a0
    // Its case 36 is CARTAGRA.exe's but for the run mode and the text that is read twice.
    r.preparesStateAgain = r.preparesOnlyWhenStopped = true;
    r.preparedIndexFollows = false;
    r.jumpKeepsTextNumber = true;
    r.typingSpeedAfterJump = -1;
    r.voiceWaitRunsToNextWait = true;
    r.skipStopMarksUnread = true;
    r.quakeHasSlot = true;
    r.fastestKeyBeginsRewind = true;
    r.nextWholeKnowsWaits = true;
    return r;
}

// KOUSAI_TOSHI.exe: CARTAGRA.exe's with a larger screen.
ScriptRules kousaiScript() {
    ScriptRules r = cartagraScript();
    r.edgeWidth = 1920, r.edgeHeight = 1080;  // 0x14023d3d0
    r.alwaysSetsSepia = false;                // 0x1401da6a0
    r.skipModeRunsAtOnce = true;              // 0x140232a50
    r.customMoveTwice = true;                 // 0x140337aa0
    r.skipStopWaitsForScreen = true;
    r.logLinesAllBegin = true;
    return r;
}

// LITBUS_WIN32.exe. What only commands_flow.cpp, commands_scene.cpp and script_frame.cpp ask is left as it is: those parts have
// their own form for it.
ScriptRules littleBustersScript() {
    ScriptRules r;
    r.early = true;
    r.startFadesMusic = 60;
    r.skippedStartEndsSounds = r.endAsksByScript = r.endCoversOnlyPictures = false;
    r.drawCommits = false;
    r.layersCalmed = 5;  // 0x4c02c0
    r.datePicture = ScriptRules::DatePicture::LittleBusters;
    r.menusStopSkipping = false;
    r.runModesSkipScene = false;
    r.menuStopsGoingBack = false;
    r.skipModeRunsAtOnce = true;  // 0x4a98cf, 0x4a9918, 0x4c4336
    return r;
}

}  // namespace

uint32_t ScriptRules::levelColour(int amount, int r, int g, int b) const {
    const auto part = [](int value, bool stops) { return static_cast<uint32_t>(stops ? std::min(value, 0xff) : value); };
    return ((part(amount, true) << 8 | part(b, levelStopsAtFull)) << 8 | part(g, levelStopsAtFull)) << 8 | part(r, levelStopsAtFull);
}

ScriptRules scriptRulesFor(LucaGame game) {
    switch (game) {
        case LucaGame::SnowGlobe: return snowGlobeScript();
        case LucaGame::Air: return airScript();
        case LucaGame::Lunaria: return lunariaScript();
        case LucaGame::KousaiToshi: return kousaiScript();
        case LucaGame::Cartagra: return cartagraScript();
        case LucaGame::SummerPocketsRB: {  // guess: not checked in SummerPocketsRB.exe
            ScriptRules rules = cartagraScript();
            // Data: 0x1400d3ee0 has 519 bytes as in LUNARiA.exe (0x140095060) and AIR.exe (0x140095990), CARTAGRA.exe's 688.
            rules.setSpeedSkipsBehindTasks = false;
            rules.customMoveList = true;  // Data: its scripts use the numbers 1 to 28 and 200 to 206 of LUNARiA.exe's list
            return rules;
        }
        case LucaGame::Loopers: {  // guess: not checked in LOOPERS.exe
            ScriptRules r = lunariaScript();
            r.recordsNoPicture = 0;  // its pictures have other ids
            r.jumpEndsWaits = false;  // Data: 0x1401b6820 has 731 bytes like the other three, LUNARiA.exe's with it 755
            return r;
        }
        case LucaGame::LittleBusters: return littleBustersScript();
        case LucaGame::Harmonia: return harmoniaScript();
        case LucaGame::Kanon:
        case LucaGame::Unknown: break;
    }
    return kanonScript();
}

}  // namespace nyan::luca

#pragma once

#include <array>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "nyan/cs2/asset_index.hpp"
#include "nyan/cs2/anm.hpp"
#include "nyan/cs2/expr.hpp"
#include "nyan/cs2/fes_script.hpp"
#include "nyan/cs2/scene_player.hpp"
#include "nyan/cs2/stage.hpp"
#include "nyan/cs2/vars.hpp"

namespace nyan::cs2 {

class SaveStore;
struct ParticleAhead;

// A message as a string object of its own draws it (a log entry), laid out by the message window's
// rules (StageRenderer::layoutMessage) with the object's `layout`.
struct FesMessage {
    std::shared_ptr<const MessageText> text;
    float sizes[5] = {}, rubySizes[5] = {};
    float moveX = 0, moveY = 0;
    float marginRight = 0;
    bool indent = false;
    bool kinsokuSet = false;
    std::string kinsoku[3];
};

// One textured quad produced by an FE script for the renderer, in virtual-screen coordinates.
struct FesQuad {
    std::string texture;  // "<image>#<frame id>", "@save:<slot>:<version>" (thumbnail); empty = solid/text
    uint32_t color = 0xFFFFFFFF;  // ARGB for solid quads
    float x[4], y[4];     // corners: top-left, top-right, bottom-right, bottom-left
    float alpha = 1;
    // Text box (when `text` is set): UTF-8 wrapped in the quad's rectangle.
    std::string text;
    float textSize = 0;           // virtual pixels
    int maxLines = 1;
    int lineChars = 0;            // wrap after this many full-width cells (0: box width)
    uint32_t outlineColor = 0;    // 0: no outline
    int align = 0;                // 0 left, 1 right, 2 centre (`\pr`, `\pc` print prefixes)
    float lineHeight = 0;         // line pitch (0: the box height / maxLines)
    bool panelText = false;       // a SAVEPANEL's SSTR part: its own layout (StageRenderer::layoutPanelText)
    std::string font;             // a font the script chose (file or face name); empty: the game's
    bool proportional = false;    // `layout fontfix 0`: glyph advances instead of the cell grid
    // The string's own edge switches (`layout shadow <right-down> <around>`) and weight (`layout
    // weight <n>`); -1 / 0: the config's, as the text follows it until the script sets them.
    int8_t edgeAround = -1, edgeRightDown = -1;
    int32_t weight = 0;
    int32_t layer = 0;            // priority of the plane it belongs to
    // A second text under it (the message log's sub language): drawn at the same size in `subFont`
    // from (subX, the main text's height + subY) within the box, wrapping in the box's width.
    std::string subText;
    std::string subFont;
    float subX = 0, subY = 0;
    // The text with its codes (instead of `text`; `subText` likewise drawn from subMessage).
    std::shared_ptr<const FesMessage> message, subMessage;
    // Readings over parts of the text (and of the second one): their size, how much lower than
    // just above their base (`layout ruby`) and colour (0: the text's).
    std::vector<RubySpan> ruby, subRuby;
    float rubySize = 0;
    int32_t rubyOffset = 0;
    uint32_t rubyColor = 0;
    // A STRING being revealed after `draw` (its `layout frame` speed above 0): frames since the
    // reveal started (-1: all shown), that speed, `scrolltype` / `wipewidth`, and for the glyph-by-
    // glyph kind the frames each glyph takes.
    int64_t revealElapsed = -1;
    int32_t revealSpeed = 0, scrollType = 0, wipeWidth = 0;
    float revealFramesPerGlyph = 0;
    // The part of the texture drawn (0..1; IMGWND's tiles cut at the window's far edges).
    float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
    // The image's `tone`: each colour channel scaled by this percentage (min(255, c * pct / 100)).
    std::array<int16_t, 3> tone{100, 100, 100};
    // Drawn only inside this screen rectangle (virtual pixels): its container's VIEWPORT.
    bool clip = false;
    float clipX = 0, clipY = 0, clipW = 0, clipH = 0;
    // Drawn through this image's alpha ("<image>#<frame id>") laid over the screen rectangle
    // (virtual pixels): the MASK object of its plane.
    std::string mask;
    float maskX = 0, maskY = 0, maskW = 0, maskH = 0;
    // A record of a PARTICLE object's layer: each corner's own colour and opacity (ARGB, in the
    // corner order above) instead of `alpha`, drawn with the layer's blend (ParticleEffect::blend:
    // 0 alpha, 1 additive, ...). `texture` is then "<image>|canvas".
    bool corners = false;
    std::array<uint32_t, 4> cornerColor{};
    int8_t blend = 0;
    // Smooth motion (fes_ahead.hpp): which piece of what the scripts show this is, the same in every frame, and
    // what of it is somewhere else at once in the next. Only lists made to look ahead have them.
    struct Piece {
        uint64_t script = 0;  // FesInstance's serial
        int32_t container = -1, object = -1, n = -1;  // the objects' places in the script, the quad's among theirs
        static constexpr uint8_t kPlace = 1, kOpacity = 2;
        uint8_t cut = 0;
    } piece;
    // The way to the next frame that has gone by, for what runs on by the frames: a wipe of the screen, a string's
    // `scrolltype 1` reveal. 0 in a frame's own list.
    float part = 0;
};

// A running FE script: its objects, variables and control flow. Driven at 60 frames per second.
class FesInstance {
public:
    ~FesInstance();
    // Engine services a script can request: running the scene engine (`execkcs sscript`).
    struct Host {
        virtual ~Host() = default;
        // `execkcs <program>` starts a kcs program in the script's own slot (cs2.exe request 4,
        // 0x5b4cc0: one per script); `endkcs` deletes that one (request 5), and the script's
        // `_EXITCODE_` is that program's (read from its slot each update). So each call names the
        // program the script started.
        virtual void execKcs(const std::string& name) = 0;
        virtual void endKcs(const std::string& name) = 0;
        // The program's exit code: -1 while it runs.
        virtual int32_t kcsExitCode(const std::string& name) = 0;
        // `rettitle`: leave the story and go back to the title screen.
        virtual void retTitle() {}
        // `xchgcursor [name]`: the mouse cursor becomes cursor.xml's `name` (`default` without one).
        virtual void changeCursor(const std::string&) {}
        // `baseimg [object]`: the picture the screen the scripts draw on keeps under them, past the
        // script that set it (empty: none). See FesInstance's `baseimg`.
        virtual void baseImage(std::vector<FesQuad>) {}
        // Save slots (`newsave`, `saveexist`, save panels, ...); null if the game has none.
        virtual SaveStore* saveStore() { return nullptr; }
        // `_SAVEOBJ_`: non-zero when there is a captured game state to save.
        virtual int32_t saveObject() { return 0; }
        // `datasave <slot> <object>`: writes the captured state.
        virtual bool dataSave(int32_t, int32_t) { return false; }
        // `send <code> <a> <b>` the engine answers at once (the script reads the result on the
        // next line, e.g. the message log's name requests). False: queue it for the engine.
        virtual bool request(int64_t, int32_t, int32_t) { return false; }
        // The same, told which script sent it (an answer may go into its locals, as sscript's
        // native 645 does).
        virtual bool request(FesInstance&, int64_t code, int32_t a, int32_t b) { return request(code, a, b); }
        // `getexvar <NAME> <var>`: engine state (SKIP, AUTO, SKIP_FORCE, STILL_READ, NAME).
        virtual std::optional<int32_t> exVar(const std::string&) { return std::nullopt; }
        // The message backlog (LOGSTRING objects).
        virtual const std::vector<ScenePlayer::LogEntry>* backlog() { return nullptr; }
        // `setconf` of a setting the engine derives others from (`autospd` -> autospd_b / _c).
        virtual void configSet(const std::string&) {}
        // Whether a CG gallery entry has been recorded (the engine's records, which sscript writes
        // into the global data, native 424).
        virtual bool cgEntrySeen(const std::string&) { return false; }
        // startup.xml SYSTEMVOICE/ch<nn> names character n (`sysvoice` picks only named ones).
        virtual bool systemVoiceNamed(int32_t) { return true; }
        // The engine's one pointer (virtual-screen pixels), which every script's input side tests:
        // false until a pointer has been seen. `automove` moves it (the engine moves the cursor).
        virtual bool pointer(float&, float&) { return false; }
        virtual void warpPointer(float, float) {}
        // The engine's glossary (adv.xml <dictionary>), for the FE `dic_*` commands; null if none.
        virtual class Dictionary* dictionary() { return nullptr; }
        // Whether music still plays on a BGM channel (a music-room track ending).
        virtual bool bgmPlaying(int32_t) { return true; }
        // Whether a key bound to Force Skip (key action 12) is held, as the FE task's update asks it
        // each frame (message 0x8e; sscript's native 285 asks the same).
        virtual bool forceSkipHeld() { return false; }
        // Whether a sound a script started (kind: the MediaCommand::Kind it was played with) is still
        // playing; false without sound.
        virtual bool soundPlaying(int, int32_t) { return false; }
        // Sound settings of soundconf.xml (getsndconfex / setsndconfex): `field` is volume, play,
        // sysplay, mute, voicebgm or voicemute; the part is `name` (master, bgm, voice, ...) when
        // `ids` is empty, else the path of part ids (`volume_id 2 1`). Nothing if the game has none.
        virtual std::optional<int32_t> soundConf(const std::string&, const std::string&, const std::vector<int32_t>&) {
            return std::nullopt;
        }
        virtual bool setSoundConf(const std::string&, const std::string&, const std::vector<int32_t>&, int32_t, bool) {
            return false;
        }
        // `sysvoiceex`: a random system-voice character among the given part paths (all of the
        // sysvoice parts when empty) whose sysplay is on; -1 for none, nothing if no soundconf.xml.
        virtual std::optional<int32_t> pickSystemVoice(const std::vector<std::vector<int32_t>>&) { return std::nullopt; }
        // `setsndconfex <v> reset <part>` / `reset_id <ids>`: the part's settings back to soundconf.xml's.
        virtual bool resetSoundConf(const std::string&, const std::vector<int32_t>&, bool) { return false; }
        // A STRING's text as the renderer lays it out: the length a wipe reveal runs along (the
        // lines' lengths added up, virtual pixels); none when nothing draws (headless).
        virtual std::optional<float> textWipeLength(const FesQuad&) { return std::nullopt; }
        // The number of lines a STRING lays out into (wrapped lines too); none when nothing draws.
        virtual std::optional<int32_t> textLineCount(const FesQuad&) { return std::nullopt; }
        // The text's laid-out extent within the box (widest line, last line's bottom), in pixels.
        virtual std::optional<std::pair<float, float>> textDrawArea(const FesQuad&) { return std::nullopt; }
        // `fontcom`: the system font list for a charset, a font file added, the startup face; and
        // the config's `font` (getconf / setconf), the face strings start with.
        virtual std::vector<std::string> fontList(int32_t) { return {}; }
        virtual void addFont(const std::string&) {}
        virtual std::string defaultFont() { return {}; }
        virtual std::string configFont() { return {}; }
        // The same for one who only looks: the engine's side of it stays as it is.
        virtual std::string configFontNow() { return configFont(); }
        virtual void setConfigFont(const std::string&) {}
        // `str` / `apend`'s text with a leading text id looked up (TextIdTable, resolveTextId), as
        // the engines that read language tables do (Love's Sweet Garnish's KoiniKanmiwoSoete.exe
        // 0x7416d0 / 0x742320 -> 0x56e440); unchanged by default.
        virtual std::string textId(const std::string& text) { return text; }
        // Frames a glyph takes at text speed `speed` (messpd's scale; startup.xml strframe_frame).
        virtual float framesPerGlyph(int32_t speed) { return static_cast<float>(speed) * 0.5f; }
        // The game's screen size (startup.xml), which the particle layers of PARTICLE objects work
        // in; 0, 0 when unknown (no layer then starts).
        virtual std::array<int32_t, 2> screenSize() const { return {0, 0}; }
    };

    struct Object {
        std::string name;  // "pl[0]", "bg"
        std::string type;  // PLANE, IMAGE, BUTTON, STRING, SOUND, ...
        int32_t uid = 0;   // value of the object's name in expressions (`_CLICK_L_==bg`)

        std::string file;              // image file (FILE), resolved from $strN
        // BGTABLE2 / CHTABLE3 (the stand viewers): the TABLE column's list file, read when the row
        // gives it (Amakano 2's cs2.exe 0x701c80 / 0x701d80); their `load` makes `file` from it.
        std::string table;
        // `tone <r> <g> <b>` (0x70a040 -> 0x6df270; the image kinds, Fruit's 0x5e8320 too): each
        // colour channel of the picture scaled by that percentage, 100 when not given (the
        // sprite's table, 0x620cc0: min(255, c * pct / 100)).
        std::array<int32_t, 3> tone{100, 100, 100};
        std::map<int, int32_t> ids;    // ID.n / settbl n -> frame id (the table; unset entries are n)
        bool idTable = false;          // an ID.n column or settbl has written the table
        int32_t idIndex = 0;           // `setid`
        bool disp = true;
        bool dispCommanded = false;  // a `disp` command has set it (not just the #OBJECT row)
        bool enable = true;
        int8_t enableSynced = -1;  // the enable the input side last heard (syncEnables); -1 not yet
        // The rectangle and priority the input side last heard (syncEnables; empty: not hit).
        std::optional<std::array<double, 5>> inputSynced;
        std::optional<std::pair<int32_t, int32_t>> keypos;  // `keypos 1 <x> <y>` (else the size's default)
        int32_t pri = 0;
        // The PRI column as written. A SCROLL's `pri` holds PRI_P (its plane's draw priority); its
        // input parts are registered from PRI (see scrollTakes).
        int32_t rowPri = 0;
        // An #OBJECT row gave PRI. The value is also the number the image or button is known by to the
        // renderer, -1 until a row sets it (`pri` does not), and its update sends nothing to draw at
        // -1 (+0x284: 2.6.1.23's 0x5b7000, 0x5af460, 0x46e8d0, 0x470cc0; grisaia.exe 0x5c5ba0,
        // 0x5c6c70, 0x51ff90, 0x5220e0; REBELLIONS.exe 0x4d1000, 0x4964c0; Nekopara's cs2.exe
        // 0x749970, 0x65d0b0, 0x660100). So one without PRI is never drawn: two of the twelve
        // buttons of Ikinari's message window. Its input entry does not ask.
        bool priColumn = false;
        // An array row that names no element adds each element's index to its PRI for the input
        // entry (0x710e10, the row's flag 0xda; see entryPri). A later `pri` command sets the value
        // alone (0x71e7e0 -> 0x6f6b00, no index), so it clears this.
        int32_t priIndex = 0;
        // Pictures of one PRI are one sprite (see syncSprites): what this one last sent it and when.
        struct Sent {
            bool disp = false;
            int32_t frame = 0, opacity = 0;
            std::string file;
            std::array<float, 6> place{};
            bool operator==(const Sent&) const = default;
        };
        std::optional<Sent> sent;
        uint64_t sentAt = 0;
        int32_t spriteTwins = -1;  // its group in spriteTwins_, -1 the only one of its PRI
        // A button's input entry's age (see entryRank): the entry list keeps equal priorities in
        // the order they were added, so a lower number wins a tie. Set when the script makes its
        // objects and again when `pri` re-sends the entry; 0 for other objects.
        uint64_t entrySeq = 0;
        std::string plane;   // PL: container this image is drawn in
        std::string viewport;  // VIEWPORT: the VIEWPORT object whose rectangle clips it
        bool originPlane = false;  // no PL: drawn in the plane over video memory's origin
        std::string parent;  // PARENT: container this container is attached to
        Tween x, y;          // POS
        // POS2 or `pos2`: the frame whose position the object takes at its next sync (syncPos2).
        std::string notedFile;
        int32_t notedId = -1;  // -1: nothing noted
        int32_t baseX = 0, baseY = 0;
        bool baseSet = false;  // BASE or `base` has set it
        bool baseSinceLoad = false;  // `base` came after the image's last `load` (BTYPE 1 keeps it)
        // `delay <n>` (cs2.exe 0x748620, +0x28): motions the object starts from now on begin n
        // frames later (each start passes it on, 0x748510); `stop` clears it (0x748540).
        int32_t delay = 0;
        // BTYPE (column 0x3e, cs2.exe 0x759e40 -> object +0x294, used when an image loads, 0x65dbf0):
        // 1 turns the image about its HG base point and puts that point at the position (pivot =
        // the image's base, no extra offset); 0, the default, keeps the canvas at the position.
        int32_t btype = 0;
        int32_t width = 0, height = 0;
        // A button's hit rectangle as the last picture that loaded left it (cs2.exe 0x5edc10 sets the
        // offset on each load that finds its frame and the size from the first; a frame the image
        // lacks loads nothing and changes neither). x, y, base: the last such frame; w, h: the
        // object's size (+300 / +0x130, -1 until set): the SIZE column, `size`, else the first frame
        // that loaded (see the refresh in tick and inputRect).
        int32_t hitX = 0, hitY = 0, hitW = -1, hitH = -1, hitBaseX = 0, hitBaseY = 0;
        // PATHMODE (column 0x41, amakano2SPlus.exe 0x705310 -> row +0x37c -> object +0x5e4 by
        // 0x710e10 / 0x6f7c00): other than 0, a load takes FILE whole and sets the size every time.
        // The picture load 0x6428b0 tests it (0x6f7c10) and then reads FILE as one file path
        // (0x615fe0 -> 0x6736d0) where it otherwise splits FILE into names and looks each up as an
        // image of the archives (0x6858d0 / 0x6855d0 -> 0x615e50: "image" and the archive index
        // 0x519280); the size is set at every load (the other path only while -1, 0x6431b7). It is
        // for the player's own pictures listed by FILELIST (not emulated), so here only the size
        // rule is kept (see tick): the scripts give it to images alone, never to a button.
        int32_t pathMode = 0;
        // SIZE2 (column 0x36, the row's string +0x1e0, flag 0x800000 -> object +0x1c4 / +0x244, flag
        // +0x248: amakano2SPlus.exe 0x710ca0 -> 0x6f7070, grisaia.exe 0x5e0440 -> 0x5c69d0, Nekopara's
        // cs2.exe 0x767be0 -> 0x7496d0): a BUTTON's update sets its size to that frame's every time
        // (see tick). -1 when the row has none or its frame was not found.
        int32_t size2W = -1, size2H = -1;
        // A BUTTON's TYPE (column 0x37, the row parser 0x705310 -> object +0x260, set on the button
        // as +0x60c by 0x6f90d0; amakanoPlus.exe and amakano2SPlus.exe, the same addresses): other
        // than 0, the input side tests the pointer against the picture's shape (see hitShape). A
        // SCROLL's TYPE is its direction, 1 across (see scrollKitBox).
        int32_t hitType = 0;
        // The picture whose shape is tested: the last that loaded (file and frame; -1: none yet).
        std::string hitFile;
        int32_t hitFrame = -1;
        std::string shapeSyncedFile;  // the shape the input side last heard (syncEnables)
        int32_t shapeSyncedFrame = -1;
        int32_t vramX = -1, vramY = -1;  // VRAM: where a plane's surface lies in video memory
        bool drawn = false;              // a PLANE the script gave `draw`
        Tween alpha = Tween::constant(255);
        Tween scaleX = Tween::constant(100), scaleY = Tween::constant(100);
        float rotation = 0, rotX = 0, rotY = 0;  // degrees (z; x/y tilts), as planes
        std::vector<Motion> motions;
        std::string text;  // STRING contents (UTF-8)
        bool mask = false;      // MASK objects shape their plane; they are not drawn
        bool animate = false;   // IDN -1: cycle through all frames of the image
        // `setanm <script>` / `anm <x>` (cs2.exe 0x770e00 / 0x770f20): an ANM script picks the frame;
        // `anm` plays it from the start unless its argument is STOP. The running script (made by
        // `anm`, stepped when the image is drawn).
        std::string anmName;
        bool anmPlaying = false;
        uint64_t anmStart = 0;
        std::shared_ptr<AnmPlayer> anmPlayer;
        // PARTICLE (kcFEScriptObjParticle, type 23; see particleMethod and syncParticle): what
        // `init` and `param` stored in the object (+0x34 .. +0x13c), the opacity `blend` set
        // (+0x140), the requests the update passes on (+0x24 load, +0x10 floats and opacity, +0x144
        // start, +0x148 stop), and its layer (a kcTaskParticle) as those messages left it.
        struct Particle {
            int32_t kind = 0;  // 0: a script, ptcl/<name>.kcs; otherwise a plugin, ptclpi/<name>.ppi
            std::string name, texture;
            int32_t count = 0, depth = 0;
            std::array<float, 32> f{};
            int32_t alpha = 255;
            bool load = false, dirty = false, start = false, stop = false;
            // The layer: loaded (0x135), its floats (+0x18c), opacity (+0x354, 0x100 from its
            // constructor), running (+0x340) and the effect a start made.
            bool loaded = false, running = false;
            int32_t layerKind = 0, layerCount = 0, layerDepth = 0;
            std::string layerName, layerTexture;
            std::array<float, 32> layerF{};
            int32_t layerAlpha = 0x100;
            std::shared_ptr<ParticleEffect> effect;
        };
        Particle particle;
        bool colorFill = false; // CPLANE/CIMAGE with COLOR: solid rectangle of SIZE
        uint32_t color = 0;
        std::string group;      // SOUND: bgm / se / voice
        int32_t stype = -1;     // SOUND: `STYPE` column, the volume class (0 = BGM); -1 when not given
        // SNDTABLE (music room): its tracks (`sndtbl <n> <bgm> <enabled>`), the play settings, and
        // whether a track was started (its end fires `<object>.STOP`).
        std::vector<std::pair<std::string, bool>> tracks;
        bool repeat = false, shuffle = false, playing = false;
        // `crossfade <on> <frames>` (cs2.exe 0x779ab0 -> +0x1bc / +0x1c0): a new track fades in
        // over the one playing instead of stopping it first (the sound sync 0x662630).
        bool crossfade = false;
        int32_t crossfadeFrames = 0;
        std::string playingFile;  // the track last started
        uint64_t playFrom = 0;
        // SOUND: the engine's playing flag (+0x148: set by `play`, cleared by `stop` and when the
        // sound task reports the sound over), and where it plays, for `wait <object>`.
        bool soundOn = false;
        int soundKind = 0;  // MediaCommand::Kind of the play
        int32_t soundChannel = 7;
        int32_t soundVolume = 100;  // SOUND: `blend` (0x74c4b0), the level a play starts at
        // SLIDER: knob image FILE moving along the track rect (POS2 frame), value in [lo, hi].
        int32_t sliderLo = 0, sliderHi = 10, sliderValue = 0;
        int32_t sliderPage = 0;  // SCROLL: values one view shows
        int32_t scrollGrab = 0, scrollThumb = 0;  // SCROLL / SCROLL2 while the thumb is dragged: where it was held, where it is
        // SCROLL / SCROLL2: the thumb's state, the offset of the pictures it shows (0 normal, 2 under
        // the pointer, 3 held: SCROLL 100 + state, SCROLL2 state * 100 + its pieces); the hover flag
        // of the thumb's input entry; the thumb's rectangle and whether its entries are on (shown
        // and enabled) as the input side last heard them (syncEnables; -1 not yet).
        int8_t scrollState = 0;
        bool scrollEntryHover = false;
        // SCROLL's arrows (parts 1 and 2: frames 10 / 20 + state, the same states as the thumb's)
        // and which of them has the hover (0 none, 1 or 2; see scrollHoverTo).
        int8_t scrollArrowState[2] = {0, 0};
        int8_t scrollArrowHover = 0;
        std::optional<std::array<double, 4>> thumbSynced;
        int8_t scrollOnSynced = -1;
        // SAVEPANEL: parts drawn from the panel image FILE and the bound save slot.
        struct PanelPart {
            std::string kind;    // NORM, SIMAGE, SSTR, NUM_O, NUM_O2
            int32_t id = 0;      // frame of the panel image: the part's image or its rectangle
            uint32_t mask = 0;   // SSTR: string key; SIMAGE: data key
            // NUM_O / NUM_O2 <id> <font> <source>[:<divisor>] (cs2.exe 0x67bdd0 / 0x668f40): the
            // digit font object; the source FLAG.<n> (a flag of the save), DATE_Y / M / D / H / N
            // / S (the save's time) or else a number (`setnum` changes it); the divisor (0: none,
            // -1 for a date without one).
            std::string font;
            std::string field;   // FLAG, DATE_*, or empty for a number
            int32_t flag = 0, div = 0, value = 0;
            int32_t size = 12, lineChars = 0, lines = 1, spacing = 0;
            uint32_t color = 0xFFFFFFFF, outline = 0;
            int32_t edge = 0;  // SSTR: bit 0 right-down, bit 1 around
            bool visible = true;
        };
        std::vector<PanelPart> parts;
        // STRING / LOGSTRING text layout (`layout size/rsize/margin/color...`).
        int32_t textSizes[5] = {16, 20, 20, 25, 28};
        int32_t rubySize = 0;
        // `rsize a [b c d e]` as `size` (amakanoPlus.exe 0x719d10 -> 0x6fc010): the ruby size at each
        // level, 10 by default (0x6fcaf0); `ruby n` (0x6fbef0, slot 22): the ruby raised n pixels less.
        int32_t rubySizes[5] = {10, 10, 10, 10, 10};
        int32_t rubyOffset = 0;
        bool rubyOffsetSet = false;
        int32_t margin[4] = {0, 0, 0, 0};  // left top right bottom
        int32_t moveX = 0, moveY = 0;      // `layout move`: extra spacing between characters / lines
        int32_t indent = 0;                // `layout indent`: hang lines under an opening bracket
        bool sizesSet = false, rubySet = false, moveSet = false, marginSet = false;  // which the script's `layout` has given
        bool indentSet = false;
        // `layout scrolltype` / `wipewidth` / `frame`: the reveal (0 glyph by glyph, 1 a wipe
        // `wipewidth` pixels soft) and its speed (-1: the config's messpd).
        int32_t scrollType = 0, wipeWidth = 0, frameSpeed = -1;
        // STRING / NVSTRING `mag [n]` (cs2.exe 0x776af0 -> +0x530 / +0x638, bare 10): the reveal's
        // speed in tenths, sent to the text with the object (message 0x1cd, 0x6634e4).
        int32_t mag = 10;
        bool scrollSet = false, wipeSet = false, frameSet = false;
        // The text object's line-break sets (UTF-8; kKinsokuDefaults until `layout c_prof / prof /
        // d_prof` changes them).
        std::string kinsoku[3];
        bool kinsokuSet = false;
        // STRING `draw` at a speed above 0: the frame the reveal started (-1: none, all shown) and
        // the speed; the frame of the last `str` (isdraw answers -1 until the next frame).
        int64_t revealStart = -1;
        int32_t revealSpeed = 0;
        uint64_t strFrame = UINT64_MAX;
        int textAlign = 0;                 // STRING: from the `str` print prefix
        // STRING: the engine's raw text (`str` sets it, `apend` adds to it: STRING8 0x71ec00 /
        // 0x71ecd0 in Love's Sweet Garnish) is not empty; a print prefix alone counts.
        bool textBegun = false;
        // `layout font <face>` / `layout fontind <n> <file>`: the text's font (empty: the game's);
        // `layout fontfix 0`: proportional spacing instead of the fixed cell grid. Until a script
        // sets one, a string follows the config's font (fontFollows; see fontOf).
        std::string fontName;
        bool fontFollows = false;
        std::string subFontName;    // `layout fontind_sub` (the message log's sub language)
        int32_t shiftSubX = 0, shiftSubY = 0;  // `layout shift_sub <x> <y>`
        bool fontFixed = true;
        // `fontind <n> <file>`, n not 0: the text is drawn with the engine's FreeType font image, whose
        // measure is the glyph's own advance whatever `fontfix` says (Nekopara cs2.exe 0x6a3690: it
        // never reads the fixed flag GDI's 0x691880 does; grisaia.exe 0x553000 the same; n is the
        // style's +0xd4, which 0x690cd0 picks the class from). `font` (n 0) and `reset` end it.
        bool fontFile = false;
        bool ownWidths() const { return !fontFixed || fontFile; }
        // `layout shadow <right-down> <around>` / `layout weight <n>` (Nekopara cs2.exe 0x74e8f0 /
        // 0x74eeb0): the string's edge switches and weight, which stop it following the config's
        // (-1: follows).
        int32_t shadow[2] = {-1, -1};
        int32_t weight = -1;
        std::map<std::string, uint32_t> colors;  // color, vcolor, acolor, vacolor, pcolor, vpcolor (ARGB)
        // LOGSTRING: first entry shown, entries per page (COUNT), highlight per row (blockcolor).
        int32_t logPos = 0, logCount = 4;
        std::string pos2File;  // POS2 frame reference: LOGSTRING block i sits at frame pos2Id + i
        int32_t pos2Id = -1;
        bool logBound = false;
        bool logSub = true;  // `remake`: entries show their sub-language line (0x7614a0)
        std::map<int32_t, int32_t> blockColor;
        int32_t saveSlot = -1;
        int32_t index = 0;      // element index within its array (`@` in handlers)
        bool element = false;   // one of a declared array's elements
        std::string base;       // array name without index ("btn" for "btn[3]")

        bool container() const;
        int32_t frame() const;  // the frame to draw; -1: the whole image (index -1)
        void setIndex(int32_t n);  // setid / IDN / load's id (cs2.exe 0x749f00)
    };

    // Engine configuration (`getconf`/`setconf`), shared by all scripts of a game.
    using Config = std::map<std::string, int32_t>;

    // Loads `<name>.fes`. Returns nullptr if the script does not exist.
    static std::unique_ptr<FesInstance> load(const AssetIndex& assets, VarStore& globals, const std::string& name,
                                             uint64_t frame, Config* config = nullptr, Host* host = nullptr);
    // An instance of a script already parsed, started at its START as load() starts it.
    static std::unique_ptr<FesInstance> create(const AssetIndex& assets, VarStore& globals, const std::string& name,
                                               FesScript script, uint64_t frame, Config* config = nullptr,
                                               Host* host = nullptr);

    // The innermost running child screen (this instance if it has none). Input goes there.
    FesInstance& top() { return child_ ? child_->top() : *this; }
    // A screen this one started (`execfes`) is running.
    bool childRunning() const { return child_ && !child_->exited(); }

    // An input entry's place in the one list every script's buttons share: its priority, then its
    // age among equal priorities (the older first). The ages are counted across all scripts.
    struct EntryRank {
        int32_t pri = 0;
        uint64_t seq = 0;
        bool above(const EntryRank& o) const { return pri > o.pri || (pri == o.pri && seq < o.seq); }
    };
    // The entry that would take the pointer at (x, y) among this script's, its running children's
    // and their low buttons (see hitLayerAt); none while it sleeps or has ended. Scripts that are
    // not parent and child are ranked against each other with it, as the engine's one list does.
    std::optional<EntryRank> inputRankAt(float x, float y, bool press = false) const {
        if (asleep_ || exited_) return std::nullopt;
        return hitLayerAt(x, y, press);
    }

    void tick(uint64_t frame);
    // Pointer input in virtual-screen coordinates. Hover changes fire FOCUS/UNFOCUS handlers.
    // The pointer is over one of this script's (or its child's) buttons.
    bool hovering() const { return hovered_ || (child_ && !child_->exited() && child_->hovering()); }
    bool dragging() const { return dragging_ || barPressed_ || (child_ && !child_->exited() && child_->dragging()); }
    void clearHover();  // the pointer left this script's buttons (UNFOCUS)
    void pointerMove(float x, float y);
    // Another screen takes the input (a system screen over this one, a hidden window): the script's
    // own hover test after an enable change waits until it takes the input again, and taking it
    // again tests the hover (fitted: the engine's one input side tests every script's buttons
    // together by priority, and buttons coming back, 0x88, ask it to test again).
    void setInputOff(bool off);
    bool inputOff() const { return inputOff_; }
    // Mouse buttons: PUSH on press, RELEASE on release, slider dragging. _CLICK_L_ / _CLICK_R_ are
    // set on the release, where the engine sets them on the press (0x60e480 event 2, cleared by the
    // release, event 4): kept by the user's decision (2026-11-02) for touch, where a finger going
    // down may still become a swipe, a hold or a two-finger gesture. Returns true if an object took
    // the press/release.
    bool mouseDown(float x, float y, bool right = false);
    bool mouseUp(float x, float y, bool right = false);
    // Forgets a press without releasing it (the touch turned into a gesture).
    void cancelPress();
    // The engine's FE sleep (`_FES_SLEEP_`, FE message 0x15c): sscript puts a `fex` screen to sleep
    // while an in-story menu runs from it and wakes it as the fade back to the story starts.
    // Asleep, its update does nothing and it takes no input.
    void setAsleep(bool on);
    bool asleep() const { return asleep_; }
    // Press + release at one point.
    bool click(float x, float y, bool right = false);
    // The Confirm key (action 0, the left button's). A button's input entry takes every device (its
    // mask is 7: grisaia.exe 0x4afd20, Amakano 2 SS+'s exe 0x5cb810, Nekopara's cs2.exe 0x5de8d0),
    // and only the mouse is tested against its rectangle (0x4b8e70, 0x5e7a20), so a key goes to the
    // enabled entries of every script from the highest priority down until one takes it. The entry's
    // script (grisaia.exe 0x4fa0f0, amakanoPE.exe 0x530c00, Nekopara 0x62bec0, message 9) hears a left
    // press on the button it has the focus on, whichever entry it was: `_CLICK_L_` its id (-1
    // without one), the click flag, its PUSH_L. Its script takes the key when it has that PUSH_L,
    // else as `sendbtn` says. The scroll bars' entries are left out.
    struct KeyEntry {
        EntryRank rank;
        FesInstance* script;
    };
    void keyEntries(std::vector<KeyEntry>& out);  // this script's and its children's, one a script: its highest
    static bool keyPress(std::vector<KeyEntry> entries);  // true when a script took it
    void keyRelease();  // RELEASE_L to the button a key pressed (message 10), here or in a child
    // Runs a block synchronously as an engine callback, with arguments in \0, \1, ...
    void invoke(const std::string& label, const std::vector<int32_t>& args = {});
    bool hasLabel(const std::string& label) const { return script_.labels.count(label) != 0; }
    // Sets a local variable (\N) before the script's first step (engine-passed arguments).
    void setLocal(int32_t index, int32_t value) { locals_.set(index, value); }
    int32_t local(int32_t index) const { return locals_.get(index); }
    // Scroll inputs for this frame (`_SCRL_U_`, `_SCRL_D_`, `_PAGE_U_`, `_PAGE_D_`), from the
    // game's key bindings: 0 up, 1 down, 2 page up, 3 page down.
    void scroll(int kind);
    // Draw STRING objects' own text (false for the message window, whose text the renderer lays out).
    void setDrawStrings(bool on) { drawStrings_ = on; }
    // Strings someone else draws (the message window's text, name and sub text, laid out by the
    // renderer); the script's other strings it draws itself (Nekopara's quick-save card).
    void setHostStrings(std::set<std::string> names) { hostStrings_ = std::move(names); }
    // The numbers the message's text gives (MessageText::ids), for its `strid`.
    void setHostIds(const std::map<int32_t, int32_t>& ids) {
        if (ids != hostIds_) hostIds_ = ids;
    }
    // Planes whose images show only within the plane's own size. The engine makes each plane a
    // surface of its size and draws its images into it (cs2.exe 0x65c810: the size from SIZE2 through
    // 0x62b310, the surface at 0x68c450; a plane of no size gets none, 0x68e960); Nyanroid draws a
    // plane's images unclipped, and cuts them only for the planes named here.
    void setSizeClip(std::set<std::string> planes) { sizeClip_ = std::move(planes); }
    // A host string's `skip` since the last call: its whole text is to show now.
    bool takeHostSkip(const std::string& name) { return hostSkipped_.erase(name) != 0; }
    // An object's priority (INT32_MAX if the script has no such object).
    int32_t objectPri(const std::string& name) const {
        auto it = byName_.find(name);
        return it == byName_.end() ? std::numeric_limits<int32_t>::max() : objects_[it->second].pri;
    }
    // An object's place among the script's objects (its #DEFINE order; -1 if there is none).
    int32_t objectIndex(const std::string& name) const {
        auto it = byName_.find(name);
        return it == byName_.end() ? -1 : static_cast<int32_t>(it->second);
    }
    // Where the renderer's message text ends, relative to the text object (`endpos`).
    void setTextEnd(int32_t x, int32_t y) { textEndX_ = x, textEndY_ = y; }
    // Text colour from a STRING object's `layout color` (0 if none).
    uint32_t stringColor(const std::string& object, const std::string& key = "color") const;
    // A string object's text layout as the script last set it (`layout size` / `rsize` / `move`);
    // fields the script hasn't set are -1.
    struct StringLayout {
        int32_t sizes[5] = {-1, -1, -1, -1, -1};
        int32_t ruby = -1;
        int32_t rubySizes[5] = {-1, -1, -1, -1, -1};  // `rsize`, each level (-1: not set)
        int32_t rubyOffset = INT32_MIN;               // `ruby` (INT32_MIN: not set)
        int32_t moveX = -1, moveY = -1;
        int32_t margin[4] = {-1, -1, -1, -1};  // left top right bottom
        int32_t indent = -1;
        int32_t scrollType = -1, wipeWidth = -1;
        int32_t frame = INT32_MIN;  // `layout frame` (-1: messpd); INT32_MIN: not set
        int32_t mag = 10;           // `mag`: glyphs show when elapsed x mag / 10 reaches them
        bool proportional = false;
        // The line-break sets (see kKinsokuDefaults), when the script changed them.
        bool kinsokuSet = false;
        std::string kinsoku[3];
    };
    // A text object's line-break sets as cs2.exe builds them (0x6921e0, the same in grisaia.exe
    // 0x547710): 0, no line start (hangs at a line's end); 1, no line end (an opener moves to the
    // next line); 2, kept together. FE `layout c_prof <n>` empties set n, `prof <n> <chars>` adds
    // to it, `d_prof <n> <chars>` takes out (applied in that order, 0x662da0: messages 0x1d4,
    // 0x1ce, 0x1d1).
    static constexpr const char* kKinsokuDefaults[3] = {
        "\u3000 \u3001\u3002\uff0c\uff0e\u30fb\uff1f\uff01\u309b\u309c\u30fd\u30fe\u309d\u309e\u3005\u30fc\uff0d\uff1d\uff5e\uff1a\uff1b\uff09\uff3d\uff5d\u300d\u300f!),.:;?]}\uff61\uff63\uff64\uff65\uff70\uff9e\uff9f\u266a"
        "\u30a1\u30a3\u30a5\u30a7\u30a9\u30c3\u30e3\u30e5\u30e7\u30ee\u30f5\u30f6\u3041\u3043\u3045\u3047\u3049\u3063\u3083\u3085\u3087\u308e"
        "\u2460\u2461\u2462\u2463\u2464\u2465\u2466\u2467\u2468\u2469\u246a\u246b\u246c\u246d\u246e\u246f\u2470\u2471\u2472\u2473",
        "\uff08\uff3b\uff5b\u300c\u300e([{\uff62",
        "\u2026\u2025\u2015"};
    StringLayout stringLayout(const std::string& object) const;
    // The font a STRING object's layout chose (empty: the game's) and whether it keeps the cell grid.
    std::string stringFont(const std::string& object, bool* fixed) const;
    // Places a top-level object (e.g. the message window plane) on screen.
    void setPosition(const std::string& object, int32_t x, int32_t y);
    // An object's position as the script left it (POS, `pos`, motions at `frame`), its PARENT and
    // its type; false if the script has no such object.
    bool objectPosition(const std::string& object, uint64_t frame, int32_t& x, int32_t& y, std::string* parent = nullptr,
                        std::string* type = nullptr) const;
    // The script's objects by name, in definition order.
    std::vector<std::string> objectNames() const;
    // A STRING object's text in UTF-8 (empty if none), and clearing it as `<object> clear` does.
    std::string objectText(const std::string& object) const;
    // An image object's picture name (its FILE, or what `load` made of a table's lists).
    std::string objectFile(const std::string& object) const;
    // A STRING's alignment from its text's print prefix: 0 left, 1 right (`\pr`), 2 centred (`\pc`).
    int objectAlign(const std::string& object) const;
    void clearText(const std::string& object);

    // `send <code> <a> <b>` requests to the engine since the last call.
    struct Send {
        int64_t code;
        int32_t a, b;
    };
    std::vector<Send> takeSends() { return std::exchange(sends_, {}); }

    // A dialog the engine shows in a window of its own on PC (`input_text`: a line of text, e.g. the
    // player's name or a save comment; `messagebox`: a question). The script waits until the
    // platform answers. Texts are UTF-8.
    struct Dialog {
        uint32_t serial = 0;    // changes with each new dialog
        bool input = false;     // input_text (else messagebox)
        std::string title;      // input_text: the prompt
        std::string message;    // messagebox body
        std::string value;      // input_text: the starting text
        // input_text: the edit box's limit in characters (EM_LIMITTEXT; 128 unless given, 0 none),
        // and whether it can be cancelled (its fifth number, 1 unless given).
        int32_t maxChars = 128;
        bool cancel = true;
        int32_t type = 0;       // messagebox: 0 OK only, 2 yes / no
    };
    // The waiting dialog of this screen or its open child, if any.
    const Dialog* dialog() const { return child_ ? child_->dialog() : dialog_ ? &*dialog_ : nullptr; }
    // The player's answer: OK / yes, and for input_text the text entered.
    void answerDialog(bool ok, const std::string& valueUtf8 = {});

    bool exited() const { return exited_; }
    // True once the script has finished its #START block (initialisation).
    bool startedUp() const { return startedUp_ || exited_; }
    int32_t exitCode() const { return exitCode_; }
    const std::string& name() const { return name_; }

    // Everything to draw this frame, back to front.
    std::vector<FesQuad> draw(uint64_t frame) const;
    // Whether the next update may begin a wipe or fade of the screen (`rwipe`, `rdraw`, a plane's `draw` or
    // `wipe`), which starts from the picture before it. In doubt yes. The story, if any, goes on.
    bool mayWipeNext() const;
    // One plane (or other container) as it shows now, nothing else (`baseimg <plane>`).
    std::vector<FesQuad> drawContainer(const std::string& name, uint64_t frame) const;

    // Smooth motion (fes_ahead.cpp). A copy to run one update ahead of this script, which leaves the script, its
    // screens and everything else as they are: its sounds and requests go nowhere, it asks the engine through `host`
    // (DryHost), and it stops (Unforeseen) at a statement that may do something outside the script or read what
    // only the real update may (a random number, a file). The variables are the script's own store: the caller puts
    // a copy of the numbers in it for the while (VarStore). It keeps no particles.
    struct Unforeseen {};
    std::unique_ptr<FesInstance> lookAhead(Host& host) const;
    // Whether anything of it is on the way from this frame to the next by itself (not by its statements): a motion,
    // a wipe, a text coming in behind one, particles. In doubt yes.
    bool goesOn(uint64_t frame) const;
    // What it shows from this frame to the next as far as its motions take it, for its copy's next picture to be
    // held against (FesWay).
    enum class Look : uint8_t { No, Now, Next };
    std::vector<FesQuad> look(uint64_t frame, Look look) const;
    bool wipeStarts(uint64_t frame) const;  // a wipe of its own or of a screen of it starts at this frame
    bool sendsWait() const { return !sends_.empty(); }
    // Whether a sound of its own or of a screen of it plays whose end it would act on: a `.STOP`, a `wait` for it. No
    // copy can tell in which update that is.
    bool actsOnSoundEnd() const;
    // Sound requests from this script and its children.
    std::vector<MediaCommand> takeMedia();

    std::function<void(const std::string&)> log;

    // A screen a scene runs draws into the scene's own video memory: where an area of it (x, y,
    // width, height) shows on the screen through the scene's planes, if it does.
    std::function<std::optional<VramView>(int32_t, int32_t, int32_t, int32_t, uint64_t)> sceneWindow;
    const std::map<std::string, size_t>& unhandled() const { return unhandled_; }

private:
    friend class FesWay;
    FesInstance(const AssetIndex& assets, VarStore& globals, std::string name, FesScript script);
    // For lookAhead, which puts right what points into the one copied.
    FesInstance(const FesInstance&) = default;
    FesInstance& operator=(const FesInstance&) = delete;
    std::optional<int32_t> ident(std::string_view id);
    std::vector<FesQuad> list(uint64_t frame, Look look) const;
    uint8_t cuts(const Object& o, uint64_t frame) const;          // FesQuad::Piece::cut
    uint8_t cutsAnywhere(const Object& o, uint64_t frame) const;  // it or what it is attached to

    struct FrameInfo {
        int32_t x = 0, y = 0, w = 0, h = 0, baseX = 0, baseY = 0;
        // The frame's attribute points (HG-3 "ats"): id, x, y, width, height, colour.
        std::vector<std::array<int32_t, 6>> attrs;
        int32_t canvasW = 0, canvasH = 0;  // the picture's whole size
    };
    const FrameInfo* frameInfo(const std::string& file, int32_t id) const;

    void createObjects();
    void applyRow(Object& o, const std::map<std::string, std::string>& values);
    std::vector<Object*> resolve(const std::string& ref);
    Object* find(const std::string& name);

    void run();
    bool execute(const FesScript::Statement& st);  // returns false when execution must stop
    void jump(const std::string& label, bool call);
    void skipBlock(bool toElse);
    void method(Object& o, const std::string& name, const std::vector<std::string>& args);
    static bool soundIsBgm(const Object& o);
    int32_t soundChannel(const Object& o) const;
    static MediaCommand::FeSound feSound(const Object& o);
    void primitive(Object& o, const std::string& prim, const std::vector<std::string>& args);
    // PARTICLE's own keywords (init, param, start; stop and blend's PARTICLE case), and the
    // update's hand-over of what they asked to the object's layer, then the layer's update.
    bool particleMethod(Object& o, const std::string& m, const std::vector<std::string>& args);
    void syncParticle(Object& o);
    void stepParticles();
    void particleQuads(const Object& o, std::vector<FesQuad>& out, const ParticleAhead* way = nullptr, float part = 0) const;
    // Whether anything moves (cs2.exe 0x601be0: a motion of the object, or of an object inside it,
    // whose running flag +0x9c is still up; mot.int's loops lower it only when stopped), as the
    // update before the frame `at` left it.
    bool animating(uint64_t at) const;
    bool moving(const Object& o, uint64_t at, int depth = 0) const;
    void unhandled(const std::string& what);
    void scriptError(const std::string& what);

    int32_t num(const std::string& expr, int32_t current = 0);
    // `_FRAME_`: the frames since the count's base (the first update, or a `reset_frame`).
    int64_t frameCount() const { return frameBase_ ? static_cast<int64_t>(frame_ - *frameBase_) : 1; }
    // A property's new value: `@` is the property's current value even in an event handler.
    int32_t numAt(const std::string& expr, int32_t current);
    float percent(const std::string& expr, float current);
    std::string str(const std::string& token) const;
    std::string wholeStr(const std::string& token) const;
    void syncPos2();

    struct Affine {
        float a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;  // x' = a*x + c*y + tx, y' = b*x + d*y + ty
        Affine operator*(const Affine& o) const;
        void apply(float x, float y, float& ox, float& oy) const;
    };
    // `kept`: the frame to place it by instead of its current one (a button's kept hit rectangle).
    Affine transform(const Object& o, uint64_t frame, const FrameInfo* kept = nullptr) const;
    const Object* shownThrough(const Object& o, const FesInstance*& owner) const;  // a hidden plane's, in a parent
    std::optional<VramView> shownInScene(const Object& o, uint64_t frame) const;
    Affine worldTransform(const Object& o, uint64_t frame, int depth = 0) const;
    float worldAlpha(const Object& o, uint64_t frame, int depth = 0) const;
    void drawSavePanel(const Object& o, const Affine& world, float alpha, uint64_t frame,
                       std::vector<FesQuad>& out, bool unseen = false) const;

    const AssetIndex& assets_;
    // ANM scripts by name (`setanm`), parsed when first drawn.
    struct Read;
    std::shared_ptr<Read> read_;  // what was read from files, the same for the script and its copies
    std::map<std::string, std::shared_ptr<const AnmScript>>& anmScripts_;
    std::vector<std::string> fontList_;  // `fontcom init`
    bool fontListMade_ = false;
    // (`looking`: for a picture that may never be a frame's, Host::configFontNow.)
    std::string startFace(bool looking) const;
    std::string fontOf(const Object& o, bool looking = false) const;
    std::shared_ptr<const AnmScript> anmScript(const std::string& name) const;
    VarStore& globals_;
    VarStore locals_;
    ExprEvaluator expr_;
    std::string name_;
    std::shared_ptr<const FesScript> source_;
    const FesScript& script_;
    std::vector<Object> objects_;
    std::unordered_map<std::string, size_t> byName_;
    void revealPlane(const Object& child);
    // A STRING's text box as draw() hands it over (corners in the object's own space), with its
    // reveal; the frames the reveal runs; what `isdraw` answers.
    FesQuad stringBox(const Object& o, uint64_t frame, bool looking = false) const;
    static void styleOf(const Object& o, FesQuad& q);  // the string's own edge switches and weight
    int64_t revealFrames(const Object& o, bool looking = false) const;
    int32_t stringDrawing(const Object& o) const;
    // Objects (base names) the script itself shows somewhere: `<name> disp <not 0>` or `<name> fade`.
    std::set<std::string> shownByScript_;
    bool wipes_ = false;  // a statement of it begins a wipe, or a script that may (mayWipeNext)
    std::set<std::string> waitsFor_;  // the objects (base names) it has a `wait` for
    static bool beginsWipe(const FesScript::Statement& st);
    bool waitsForStory() const;

    enum class State : uint8_t { Running, WaitFrames, WaitFrameCount, WaitAnimation, WaitSound, WaitObject, Idle, Dialog };
    std::string waitSound_;  // WaitSound / WaitObject: the object `wait` named
    std::optional<Dialog> dialog_;
    int32_t dialogResultVar_ = -1, dialogValueVar_ = -1;
    State state_ = State::Idle;
    size_t pc_ = 0, end_ = 0;
    std::vector<std::pair<size_t, size_t>> callStack_;
    uint64_t frame_ = 0, waitUntil_ = 0;
    uint64_t motionAt_ = 0;  // where a motion the current method starts begins (frame_ + delay)
    int64_t waitFrameCount_ = 0;  // `wait frame <n>`: until `_FRAME_` reaches n
    std::optional<uint64_t> frameBase_;  // `_FRAME_` counts from here
    // `rwipe` / `rdraw` (cs2.exe 0x780480 / 0x780280): a wipe or fade from the screen as last drawn
    // to the current one, over everything (the engine's `__rwipeobj__` / `__rdrawobj__` on top).
    // A plane's `draw` (its DRAW object, `__drawobj__`) fades the same way inside the plane's box.
    struct ScreenWipe {
        uint64_t start = 0;
        uint32_t frames = 0;
        std::string mask;  // empty: a fade
        bool box = false;  // only inside x0, y0 - x1, y1 (screen coordinates)
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    } wipe_;
    bool wiping(uint64_t frame) const { return wipe_.frames > 0 && frame < wipe_.start + wipe_.frames; }
    // A plane's `draw` makes the script's DRAW object, one at a time: a `draw` while it is there does
    // nothing, on any plane (grisaia.exe 0x5e30ed-0x5e30fb, amakanoPE.exe 0x61f6e4, cs2.exe 0x70478f).
    // The update that deletes it (0: none yet), the last update it holds a bare `wait`, and the
    // update its fade starts (see the `draw` method).
    uint64_t drawObjGone_ = 0, drawObjHold_ = 0, drawObjStart_ = 0;
    bool drawObjThere(uint64_t frame) const { return drawObjGone_ != 0 && frame <= drawObjGone_; }
    mutable const std::string* drawOnly_ = nullptr;  // drawContainer's plane
    bool exited_ = false;
    bool asleep_ = false;  // setAsleep
    bool startedUp_ = false;
    int32_t exitCode_ = -1;
    Object* current_ = nullptr;  // `@`: object of the running event handler
    const Object* hovered_ = nullptr;
    const Object* pressed_ = nullptr;
    Object* dragging_ = nullptr;
    // A press a scroll bar took that drags nothing: its track (paged once), or a thumb that cannot
    // move (a SCROLL thumb shows its picture + 3 until the release). The release goes to the bar's
    // entry too, not to the script as a click (see mouseUp).
    // The part pressed (0 the track, 1 / 2 a SCROLL arrow, 3 the thumb). A held arrow steps again
    // from barRepeatAt_ on, every 5 frames, while barRepeat_ (grisaia.exe 0x4fc8d0, +0x330 / +0x3c4).
    Object* barPressed_ = nullptr;
    int8_t barPart_ = 0;
    bool barRepeat_ = false;
    uint64_t barRepeatAt_ = 0;
    // Click skipping (Amakano 1's cs2.exe; the update 0x60de30). `keyskip` (0x62c140) sets +0x5b0
    // (on: may a click hurry a wait; on at the start, 0x60d0c0), +0x5b4 (`ctrl`) and +0x70c
    // (`cont`). A left press sets the click flag +0x5ac (the input handler 0x60e480, event 2), which
    // the update clears at its end unless `cont` or a held skip (+0x5b8, events 0x13 / 0x14 or
    // `keyskip force`) keeps it: under `cont` one click hurries every wait that follows, one an
    // update (Amakano 1's logo and title).
    bool keyskipOn_ = true, keyskipCtrl_ = false, keyskipCont_ = false;
    bool skipClick_ = false, skipHeld_ = false;
    // The Force Skip key (key action 12) as the FE task's update last asked it (+0x334, 0x52eb08:
    // message 0x8e, what sscript's native 285 asks); a change is event 0x13 / 0x14.
    bool skipKeyDown_ = false;
    // `_CLICK_L_` holds the -1 a held skip put there: the update clears it only after an input
    // event (+0x5c0, events 2, 3 and 6-14), so it stays while nothing else comes.
    bool clickFromHold_ = false;
    bool skipClickFromPress_ = false;  // set by the press still down (a gesture taking it over undoes it)
    // The engine's skip (0x601c10 on the root: every motion of every object gets its stop flag,
    // 0x63b700), as the scenes' `stop`.
    void skipMotions();
    // The hover tested again at the next update where the script takes input (`resetactive`, a
    // wake, an enable change, `automove`): see tick().
    bool rehover_ = false;
    bool inTick_ = false;     // tick() is running (an event outside it was raised by input or the host)
    int eventDepth_ = 0;      // labels run outside tick(), nested (the outermost syncs)
    bool inputOff_ = false;   // another screen takes the input (setInputOff)
    FesInstance* parent_ = nullptr;  // the script that started this one (`execfes`)
    // The buttons' enable as the object update hands it to the input side (see the definition).
    void syncEnables(bool fromInput);
    void runLabel(const std::string& label, const std::vector<int32_t>& args);
    // The pointer the engine's one input side has: the host's, else this script's last.
    bool pointerAt(float& x, float& y) const;
    // `automove`'s point: the object's place on the screen plus its `keypos` (see the definition).
    bool keyPoint(const Object& o, float& x, float& y) const;
    // The task's full-screen "low button" (cs2.exe: created by the FE task's update 0x629840, kept
    // at +0x1a4): clicks that reach no button land on it. `deletebgbutton` removes it,
    // `enablebgbutton` turns it off or on, `basebtnpri <n>` sets its priority (-1, the default:
    // the task's depth, under every button). `sendbtn <n>` (+0x820) is what the task answers for
    // an input event its script leaves unhandled (message 0x5e); with 0 the low button keeps
    // the click, so a dialog raised over its parent is modal.
    bool lowButton_ = true, lowButtonEnabled_ = true;
    std::optional<int32_t> lowButtonPri_;
    uint64_t lowButtonSeq_ = 0;  // its entry's age (see entryRank)
    int32_t sendBtn_ = 1;
    std::optional<EntryRank> blockingLayer() const;  // the low button's entry when it keeps clicks
    bool drawStrings_ = true;
    std::set<std::string> hostStrings_;
    std::map<int32_t, int32_t> hostIds_;
    std::set<std::string> sizeClip_;  // setSizeClip
    std::set<std::string> hostSkipped_;
    int32_t textEndX_ = 0, textEndY_ = 0;
    bool proportionalReset_ = false;  // the script is for the string engine whose `reset` is proportional
    // A script's images and buttons send their pictures to one drawing task under the key PRI << 16 |
    // the script task's id, whatever plane they are in: the PRI of their #OBJECT row, which a later
    // `pri` does not change (amakanoPE.exe 0x5320e0 -> 0x559040, message 0x113 at 0x4f91d0, the key
    // +0x284 of 0x6032e0; grisaia.exe 0x4c2d90, REBELLIONS.exe 0x486d50, Yukikoi 0x54cb90, Amakano 2
    // 0x585820 and Nekopara 0x5f3ad0 make the same key). So two of one PRI are one sprite: each update
    // of either puts its picture, place, opacity and display into it (0x5fc690 -> 0x5fcd90), a hidden
    // one too, and one without a picture removes it (0x114). An update is sent when something in it
    // changed (+0x10, +0x24), in the order the objects are defined in.
    void syncSprites();
    bool replaced(const Object& o) const;
    std::vector<std::vector<size_t>> spriteTwins_;
    uint64_t spriteSeq_ = 0;
    int32_t scrollFlags_[4] = {0, 0, 0, 0};
    uint64_t scrollAt_ = 0;
    void logMethod(Object& o, const std::string& m, const std::vector<std::string>& args);
    void layoutMethod(Object& o, const std::vector<std::string>& args);
    const Object* sliderAt(float x, float y, const Object* hit) const;
    static bool sliderUpright(const Object& o);
    static int32_t sliderTop(const Object& o);  // the highest value the bar can take
    // SCROLL2 (kcTaskCtrlScroll2): a thumb of three pieces on the POS2 frame's track.
    struct Scroll2Box {
        bool vertical = true;
        int32_t len = 0;     // the track's length
        int32_t thumb = 0;   // the thumb's length
        int32_t travel = 0;  // how far it moves
        int32_t span = 0;    // its values run 0..span
        int32_t cross = 0;   // its width across the track
        int32_t caps = 0;    // its end pieces' lengths
    };
    bool scroll2Box(const Object& o, Scroll2Box& b) const;
    int32_t scroll2Thumb(const Object& o, const Scroll2Box& b) const;
    static int32_t scroll2Value(const Scroll2Box& b, int32_t thumb);
    // SCROLL (kcTaskCtrlScroll, grisaia.exe 0x4fc9c0 / 0x4fe2d0 / 0x4fe620): the thumb is frames
    // 1000 (its top end), 1001 (its middle, scaled to the thumb's length) and 1002 (its bottom end);
    // frame 1001's place is also the track the middle travels in. All along the bar (down, or to
    // the right for TYPE 1), in the object's own pixels.
    struct ScrollKitBox {
        int32_t trackTop = 0;  // frame 1001's top (+0x300)
        int32_t len = 0;       // frame 1001's height (+0x308)
        int32_t thumb = 0;     // the middle's length (+0x30c)
        int32_t travel = 0;    // how far the middle moves (+0x304; see scrollKitBox)
        int32_t span = 0;      // the values run 0..span
        int32_t topCap = 0;    // frame 1000's top less frame 1001's (+0x310)
        int32_t bottomCap = 0; // frame 1002's height
        int32_t pos = 0;       // the middle's place (+0x328): from the value, or where it is dragged
    };
    bool scrollKitBox(const Object& o, ScrollKitBox& b) const;
    // A SCROLL's thumb along the track, from the picture's top (left for TYPE 1): where it starts
    // and how long it is.
    bool scrollKitThumb(const Object& o, float& top, float& len) const;
    // The point's place along a SCROLL kit's bar, in the object's pixels (false: no track).
    bool scrollKitLocal(const Object& o, float x, float y, float& along) const;
    // The thumb's input entry on the screen (false: not tested, as while it is dragged).
    bool scrollThumbRect(const Object& o, std::array<double, 4>& r) const;
    // The scroll bar whose input entry is the first one at a point where the button `hit` (or none)
    // is, and which part's it is (0 the track, 1 / 2 a SCROLL arrow, 3 the thumb).
    Object* scrollEntryAt(float x, float y, const Object* hit, int& part);
    // A SCROLL arrow's input entry on the screen (part 1: frame 10, part 2: frame 20).
    bool scrollArrowRect(const Object& o, int part, std::array<double, 4>& r) const;
    // A SCROLL arrow's step: the value one back (part 1) or on (part 2), if it can, told to the script.
    void scrollArrowStep(Object& o, int part);
    // The end of a held scroll part's press without its release (sleep, a gesture).
    void dropBarPress();
    // Whether a bar's input entries take part in the hover and presses: a SCROLL's while it is shown
    // and enabled, a SCROLL2's and a SLIDER's while it is enabled, shown or not. The update hands a
    // SCROLL's parts its display and then display and enable (see scrollHoverTo); the other two get
    // their enable (+0x14) for their entries and their display (+0x13c) for their sprite alone:
    // Nekopara's cs2.exe 0x661d00 messages 0x171 / 0x175, Cyanotype's cs2.exe 0x533c60 cases 0x177 /
    // 0x17b and 0x534d70 cases 0x16f / 0x16e, amakanoPE.exe 0x55ce00 -> 0x5366f0 cases 0x16c / 0x170,
    // grisaia.exe 0x524250 and REBELLIONS.exe 0x445a40 (the SLIDER, cases 0x15d / 0x15c) the same.
    static bool scrollOn(const Object& o) { return o.enable && (o.disp || o.type != "SCROLL"); }
    // A plane's sprites are drawn in the order of their priority, equal ones in the order of their
    // key (amakanoPE.exe 0x5fc690, the map 0x5ff260), the key the priority they were made with and,
    // below it, the sending task's id (0x4f91d0 case 0x113). An image's is its PRI (an array row's
    // plus the index, 0x61c810 / 0x61c980 / 0x61d7e0), raised by 20 as the script's first update
    // sends it (+0x120 and message 0x11f, 0x602ad0; Cyanotype's cs2.exe 0x6535c0 and message 0x131,
    // grisaia.exe 0x5c6460); a SLIDER's and a SCROLL2's is PRI + 20 from the start (0x606c30). So the
    // two compare by PRI, and at the same PRI the bar is the upper.
    static bool spriteUnder(const Object& a, const Object& b) {
        const int32_t pa = a.pri + a.priIndex, pb = b.pri + b.priIndex;
        if (pa != pb) return pa < pb;
        auto bar = [](const Object& o) { return o.type == "SLIDER" || o.type == "SCROLL2"; };
        return bar(b) && !bar(a);
    }
    // The hover moved to this bar's part (or to none): the thumbs' and SCROLL arrows' entries hear
    // FOCUS / UNFOCUS.
    void scrollHoverTo(const Object* bar, int part = 3);
    // A point along and across a SCROLL2's track.
    bool scroll2Local(const Object& o, float x, float y, float& along, float& across) const;
    bool fileExists(const std::string& path) const;
    // `archive.int/entry` as fileExists finds it (an update archive's copy first), else an asset.
    std::optional<Bytes> readFile(const std::string& path) const;
    // A BGTABLE2's or CHTABLE3's lists (Amakano 2's cs2.exe kcFEScriptObjBgTable2 /
    // kcFEScriptObjChTable3 and the list objects they hold), by object name.
    struct TableData {
        // BGTABLE2 (0x727d90): the CSV's rows (0x6c02b0, commas and quotes); a background is a row
        // whose first field is "○", its pictures the fields from the third on.
        std::vector<std::vector<std::string>> rows;
        int32_t backgrounds = 0;
        // Its `tonetbl` (0x728fb0): each picture's tone and each tone's percentages, by lower-case
        // name; none until one is read.
        bool toneTable = false;
        std::map<std::string, std::string> toneOf;
        std::map<std::string, std::array<int32_t, 3>> tones;
        // CHTABLE3 (0x729c50): the `#name` sections, each a list of (name part, next section).
        std::map<std::string, std::vector<std::pair<std::string, std::string>>> sections;
        std::string prefix;  // `baseopt` (0x72a750): put before the name's first comma
    };
    std::map<std::string, TableData> tables_;
    std::map<std::string, std::map<int32_t, std::vector<std::string>>> strTables_;  // STRTABLE files, by name
    void loadTable(Object& o);
    // A table object's own commands; false for the ones every image kind takes.
    bool tableMethod(Object& o, const std::string& m, const std::vector<std::string>& args);
    // The pictures an image object shows: a CHTABLE3's name, or a name with commas, may stand for
    // several (its parts).
    std::vector<std::string> pictures(const Object& o) const;
    std::vector<std::string> pictures(const std::string& file) const;  // a name's parts
    bool composite(const Object& o) const;  // an image kind whose name has commas
    std::unordered_map<std::string, std::vector<std::string>>& parts_;  // by name
    // `cgreg_init`'s table (the FE task's +0x6cc, amakanoPE.exe 0x62c8b0): the groups of the list
    // it named (empty if that list is missing). None before cgreg_init: the gallery commands
    // answer 0. The records are the engine's (Host::cgEntrySeen).
    std::optional<std::vector<ScenePlayer::CgGroup>> cgTable_;
    // A gallery group token: a number (starting with $, \ or a digit) or a group name of the table
    // (case-insensitive, 0x642430); -1 if none.
    int32_t cgTableGroup(const std::string& tok);
    int32_t cgTableIndex(const std::string& name) const;
    // The group's entries recorded / in all; false if the table has no such group.
    bool cgTableCount(int32_t group, int32_t& seen, int32_t& total) const;
    void dragTo(Object& slider, float x);
    bool sliderTrack(const Object& o, float& x0, float& x1, float& y0, float& y1) const;
    std::vector<Send> sends_;
    Config* config_ = nullptr;
    Host* host_ = nullptr;
    struct Child : std::unique_ptr<FesInstance> {
        using std::unique_ptr<FesInstance>::unique_ptr;
        using std::unique_ptr<FesInstance>::operator=;
        Child() = default;
        Child(const Child&) : std::unique_ptr<FesInstance>() {}  // (lookAhead copies it)
    };
    Child child_;  // `execfes`
    uint64_t launches_ = 0;  // the `execfes` so far: a new child may lie where the last one did
    enum class Launched : uint8_t { None, Fes, Kcs } launched_ = Launched::None;
    bool kcsRunning_ = false;  // this script's `execkcs` program is running (the one `endkcs` ends)
    std::string kcsProgram_;   // the program this script last started
    size_t blockStart_ = 0;  // start of the main block, re-run every frame when it ends
    size_t blockEnd_ = 0;    // and its end (an empty block, `#WAIT` right above `#EXIT`, stays empty)
    int32_t exitCodeOfLaunched() const;
    int32_t entryPri(const Object& o) const;  // its input entry's priority, in script terms
    EntryRank entryRank(const Object& o) const { return {entryPri(o), o.entrySeq}; }
    // press: a press or release (the rectangle and a TYPE button's shape) rather than the hover
    // (a TYPE button's shape alone), see hitShape.
    std::optional<EntryRank> hitLayerAt(float x, float y, bool press = false) const;
    bool childTakes(float x, float y, bool press = false) const;
    bool childBlocks(float x, float y, bool press = false) const;
    // The highest blocking low button among the scripts started from this one, at any depth.
    std::optional<EntryRank> descendantBlockingLayer() const;
    const Object* hitTest(float x, float y, bool press = false) const;
    // A button's rectangle on the screen as the input side tests it, and its priority (the last
    // value); false if the hit test passes it by (see hitTest).
    bool inputRect(const Object& o, std::array<double, 5>& r) const;
    // Whether the input side's test for the button holds at the pointer: the rectangle r, or for a
    // TYPE button its picture's opaque pixels (alone for the hover, with the rectangle for a press).
    bool hitShape(const Object& o, const std::array<double, 5>& r, float x, float y, bool press) const;
    // Whether a press at a point that hits the button `hit` (or none) goes to this SCROLL instead.
    bool scrollTakes(const Object& o, float x, float y, const Object* hit) const;
    void fireEvent(const Object& o, const std::string& event);

    // Click identifiers: 0 = no click this frame, -1 = clicked empty space, else the object's uid.
    const Object* keyPressed_ = nullptr;  // the button the Confirm key pressed
    int32_t clickL_ = 0, clickR_ = 0;
    uint64_t clickAt_ = 0;    // frame of the last click
    bool clickRead_ = false;  // the script read a click identifier this frame
    float mouseX_ = 0, mouseY_ = 0;
    bool pointerSeen_ = false;  // a pointer position has been given

    std::vector<MediaCommand> media_;
    std::map<std::string, size_t> unhandled_;
    std::set<std::string> scriptErrors_;
    std::unordered_map<std::string, std::map<int32_t, FrameInfo>>& frames_;
    // The hit shapes of TYPE buttons' pictures: a frame's pixels with alpha other than 0, by file and id.
    struct HitMask {
        int32_t w = 0, h = 0;
        std::vector<uint8_t> bits;
    };
    std::unordered_map<std::string, std::map<int32_t, HitMask>>& hitMasks_;
    struct Read {
        std::map<std::string, std::shared_ptr<const AnmScript>> anmScripts;
        std::unordered_map<std::string, std::vector<std::string>> parts;
        std::unordered_map<std::string, std::map<int32_t, FrameInfo>> frames;
        std::unordered_map<std::string, std::map<int32_t, HitMask>> hitMasks;
    };
    uint64_t serial_ = 0;            // told from every other script started, not from its copies
    bool ahead_ = false;             // a copy (lookAhead)
    uint64_t aheadSeq_ = 0;          // its count of input entries, going on from all scripts'
    uint64_t nextEntry();            // the next number of that count
};

}  // namespace nyan::cs2

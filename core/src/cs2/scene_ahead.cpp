// What the scene's next lines will load, so that it can be read and decoded before its turn
// (ScenePlayer::setLoadAhead). The engine loads each file when its line runs: its E-mote models on
// its main thread, a pause on the PC too. Here a tablet would stop for a tenth of a second or more.

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "nyan/common/file_source.hpp"
#include "nyan/cs2/psb.hpp"
#include "nyan/cs2/save_data.hpp"
#include "nyan/cs2/scene_player.hpp"

namespace nyan::cs2 {
namespace {

constexpr size_t kLinesAhead = 400;   // how far to look,
constexpr int kInputsAhead = 3;       // past at most so many waits for the reader,
constexpr size_t kModelsAhead = 3, kPicturesAhead = 6, kSoundsAhead = 6;  // for at most so many
constexpr int kInputsSkipping = 8;    // while skipping, whose waits go by in a frame or a few
constexpr size_t kPicturesSkipping = 10;
constexpr size_t kMasksAhead = 3;     // wipes' masks, besides
constexpr std::array<std::string_view, 4> kWipes = {"wipe ", "rwipe ", "wipe2 ", "wipe3 "};

std::vector<std::string> wordsOf(const std::string& text) {
    std::vector<std::string> out;
    for (size_t i = 0; i < text.size();) {
        i = text.find_first_not_of(" \t", i);
        if (i == std::string::npos) break;
        const size_t end = std::min(text.find_first_of(" \t", i), text.size());
        out.push_back(text.substr(i, end - i));
        i = end;
    }
    return out;
}

// A plain number, with or without `%`.
bool plain(const std::string& s, int32_t& out) {
    size_t n = 0;
    while (n < s.size() && std::isdigit(static_cast<unsigned char>(s[n]))) ++n;
    if (n == 0 || n > 6 || (n < s.size() && s.substr(n) != "%")) return false;
    out = std::stoi(s.substr(0, n));
    return true;
}

}  // namespace

void ScenePlayer::setLoadAhead(bool on) {
    loadAhead_ = on;
    if (on && !modelsAhead_) {
        modelsAhead_ = std::make_unique<LoadAhead<std::shared_ptr<const EmoteModel>>>(2);
        soundsAhead_ = std::make_unique<LoadAhead<Sound>>();
    }
}

std::vector<std::shared_ptr<const EmoteModel>> ScenePlayer::modelsReady() {
    std::vector<std::shared_ptr<const EmoteModel>> out = modelsHeld_;
    if (modelsAhead_) modelsAhead_->each([&](const std::string&, const auto& m) { out.push_back(m); });
    return out;
}

namespace {

StageImage loadOf(const StageImage& img) {  // what the picture's load left, without the rest
    StageImage p;
    p.parts = img.parts;
    p.filterApplied = img.filterApplied;
    p.loadScaled = true;
    p.loadScaleX = img.loadScaleX, p.loadScaleY = img.loadScaleY;
    p.loadBlurX = img.loadBlurX, p.loadBlurY = img.loadBlurY;
    p.loadCanvasW = img.loadCanvasW, p.loadCanvasH = img.loadCanvasH;
    return p;
}

}  // namespace

void ScenePlayer::foresee(const Resume& r) {
    if (!loadAhead_) return;
    foreseen_ = true;
    lookedFrom_ = {};  // the lists are the load's now: look again, though it lands on the same place
    std::vector<StageImage> pictures;
    for (Layer layer : {Layer::Bg, Layer::Cg, Layer::Eg, Layer::Fg, Layer::Fw}) {
        for (const auto& [n, saved] : r.shown.layer(layer)) {
            if (saved.parts.empty() || !saved.visible) continue;
            StageImage img = saved;  // as restore leaves it
            img.loadScaled = true;
            loadImageRecord(img);
            pictures.push_back(loadOf(img));
        }
    }
    picturesAhead_ = std::move(pictures);
    ++picturesSerial_;
    std::vector<std::string> models;
    for (const auto& [n, img] : r.shown.layer(Layer::Mpl)) {
        if (img.emote.empty() || std::find(models.begin(), models.end(), img.emote) != models.end()) continue;
        if (auto m = emoteModels_.find(img.emote); m != emoteModels_.end() && !m->second.expired()) continue;
        models.push_back(img.emote);
    }
    wantModels(models);
}

void ScenePlayer::foreseeLog(uint32_t id) {
    if (!loadAhead_) return;
    const auto it = std::find_if(log_.begin(), log_.end(), [&](const LogEntry& e) { return e.id == id; });
    if (id == 0 || it == log_.end() || !it->point) return;
    try {
        foresee(decodeSave(*it->point, frame_).resume);
    } catch (const Error&) {  // returnToLog finds out itself
    }
}

void ScenePlayer::lookAhead() {
    // Once per stop of the story. Nothing here changes the scene or its variables: the lines are
    // only read, one under an `if` when its test holds in a copy of the variables; a wrong guess is not used.
    if (!loadAhead_ || foreseen_ || !scene_ || state_ == State::Running) return;
    const std::tuple<std::string, size_t, bool> at{sceneName_, pc_, skipping_};
    if (at == lookedFrom_) return;
    lookedFrom_ = at;
    if (calledScenes_.size() >= 32) calledScenes_.clear();

    std::vector<std::string> models;
    std::vector<std::shared_ptr<const EmoteModel>> held;
    std::vector<std::string> masks;
    std::vector<std::pair<std::string, LoadAhead<Sound>::Job>> sounds;
    std::vector<StageImage> pictures;
    // First those loaded but not seen yet: a plane that fades in, or a picture hidden till a wipe.
    for (Layer layer : {Layer::Bg, Layer::Cg, Layer::Eg, Layer::Fg, Layer::Fw}) {
        for (const auto& [n, img] : pending_.layer(layer)) {
            if (img.loadScaled && !img.loadPending && !img.parts.empty()) pictures.push_back(loadOf(img));
        }
    }
    size_t most = pictures.size() + (skipping_ ? kPicturesSkipping : kPicturesAhead);
    std::map<std::pair<Layer, int32_t>, StageImage> slots;  // the records as the lines leave them
    auto record = [&](Layer layer, int32_t n) -> StageImage& {
        auto it = slots.find({layer, n});
        if (it != slots.end()) return it->second;
        const StageImage* now = slot(layer, n, false);
        return slots.emplace(std::pair{layer, n}, now ? *now : newSlot(layer, n)).first->second;
    };
    // The variables as the lines on the way leave them, in a copy: names are made of them (the
    // costumes of Amakano 2+, event pictures' slots and places). What an FE script sets on the way
    // is not known here.
    VarStore vars = vars_;
    auto priv = calcPrivate_;
    auto expand = [&](const std::string& text) {
        if (text.find("$str") == std::string::npos) return text;
        std::string out;
        for (size_t i = 0; i < text.size();) {
            if (text.compare(i, 4, "$str") == 0 && i + 4 < text.size() && std::isdigit(static_cast<unsigned char>(text[i + 4]))) {
                size_t j = i + 4;
                while (j < text.size() && std::isdigit(static_cast<unsigned char>(text[j]))) ++j;
                const int32_t n = std::atoi(text.c_str() + i + 4);
                out += vars.str(n);
                i = j;
            } else {
                out += text[i++];
            }
        }
        return out;
    };
    auto number = [&](const std::string& s, int32_t& out) {
        if (plain(s, out)) return true;
        if (!s.starts_with('#')) return false;
        out = engineCalc(s, vars, priv);
        return true;
    };
    // The command after `if (<test>)` where the test holds as things stand; else nothing (nor where it
    // compares texts, or its `(` is left open).
    auto passed = [&](std::string text) {
        while (text.starts_with("if")) {
            const size_t open = text.find_first_not_of(" \t", 2);
            if (open == std::string::npos || text[open] != '(') return std::string();
            int depth = 0;
            size_t close = open;
            for (; close < text.size(); ++close) {
                if (text[close] == '(') ++depth;
                else if (text[close] == ')' && --depth == 0) break;
            }
            if (close >= text.size()) return std::string();
            const std::string test = text.substr(open, close - open + 1);
            if (test.find("$str") != std::string::npos || test.find('"') != std::string::npos || !engineCalc(test, vars, priv)) return std::string();
            const size_t from = text.find_first_not_of(" \t", close + 1);
            text = from == std::string::npos ? std::string() : text.substr(from);
        }
        return text;
    };
    struct Place {
        const CstScene* scene;
        size_t k;
    };
    std::vector<Place> places;  // the scene, over those whose `call` it returns to
    for (const auto& c : callStack_) places.push_back({&c.scene, c.pc});
    places.push_back({&*scene_, pc_});
    int inputs = 0;
    for (size_t looked = 0; looked < kLinesAhead && !places.empty(); ++looked) {
        if (places.back().k >= places.back().scene->lines().size()) {
            places.pop_back();
            continue;
        }
        const CstLine& line = places.back().scene->lines()[places.back().k++];
        if ((line.type == CstLineType::Input || line.type == CstLineType::Page) && ++inputs > (skipping_ ? kInputsSkipping : kInputsAhead)) break;
        if (line.type != CstLineType::Command || line.text.empty()) continue;
        // A sound under an `if` is read too, whichever way the test goes (both ways often name the
        // same file); the test is not evaluated.
        std::string_view guarded = line.text;
        if (guarded.starts_with("if")) {
            const size_t close = guarded.find(')');
            guarded = close == std::string_view::npos ? std::string_view() : guarded.substr(close + 1);
            while (guarded.starts_with(' ') || guarded.starts_with('\t')) guarded.remove_prefix(1);
        }
        int32_t channel = 0;
        const std::string text0 = passed(line.text);
        if (text0.starts_with('#') || text0.starts_with("(#")) {
            engineCalc(text0, vars, priv);
            continue;
        }
        if (text0.starts_with("strcmp ")) {  // as ScenePlayer's
            const auto words = wordsOf(expand(text0));
            int32_t n = 0;
            if (words.size() < 3 || !plain(words[1], n)) continue;
            const int c = words[2].compare(words.size() > 3 ? words[3] : std::string());
            vars.set(n, c < 0 ? -1 : c > 0 ? 1 : 0);
            continue;
        }
        if (text0.starts_with("call ")) {
            const auto words = wordsOf(expand(text0));
            const CstScene* called = words.size() >= 2 && places.size() < callStack_.size() + 3 ? calledScene(words[1]) : nullptr;
            if (called) places.push_back({called, 0});
            continue;
        }
        if (text0.starts_with("str ")) {  // as ScenePlayer's `str`
            const auto words = wordsOf(expand(text0));
            int32_t n = 0;
            if (words.size() >= 2 && plain(words[1], n)) {
                std::string v;
                for (size_t i = 2; i < words.size(); ++i) v += (i > 2 ? " " : "") + words[i];
                vars.setStr(n, v);
            }
            continue;
        }
        if (std::any_of(kWipes.begin(), kWipes.end(), [&](std::string_view w) { return guarded.starts_with(w); })) {
            // `<wipe> <mask> ...`: the mask is a picture too, drawn as its file has it.
            const auto words = wordsOf(expand(std::string(guarded)));
            if (effectCut_ || masks.size() >= kMasksAhead || words.size() < 2 || std::find(masks.begin(), masks.end(), words[1]) != masks.end()) continue;
            masks.push_back(words[1]);
            StageImage mask;
            mask.parts = {words[1]};
            pictures.push_back(std::move(mask));
            ++most;
            continue;
        }
        const bool bank = text0.starts_with("mpl ");
        Layer layer = Layer::Mpl;
        if (!bank) {
            const std::string_view word = std::string_view(text0).substr(0, text0.find_first_of(" \t"));
            if (word == "bg") layer = Layer::Bg;
            else if (word == "cg") layer = Layer::Cg;
            else if (word == "eg") layer = Layer::Eg;
            else if (word == "fg") layer = Layer::Fg;
            else if (word == "fw") layer = Layer::Fw;
            else if (sounds.size() < kSoundsAhead &&
                     (guarded.starts_with("pcm ") || guarded.starts_with("se ") || guarded.starts_with("bgm "))) {
                // `pcm [channel] [loop] <name>`
                const auto words = wordsOf(expand(std::string(guarded)));
                size_t at = words.size() > 2 && plain(words[1], channel) ? 2 : 1;
                if (words.size() > at + 1 && words[at] == "loop") ++at;
                const std::string name = words.size() > at ? words[at] : std::string();
                auto ref = name.empty() ? std::nullopt : assets_.find(name + ".ogg");
                if (ref && !ref->archive->loose() &&
                    std::none_of(sounds.begin(), sounds.end(), [&](const auto& s) { return s.first == name; })) {
                    sounds.emplace_back(name, [ref = *ref]() -> std::optional<Sound> { return readSound(ref); });
                }
                continue;
            } else continue;
        }
        const std::string text = text0.find('%') != std::string::npos ? assets_.expand(text0) : text0;
        const auto args = wordsOf(expand(text));
        int32_t n = 0, v = 0;
        if (args.size() == 1 && !bank) {  // every slot of the layer cleared, its record too
            for (const auto& [i, now] : pending_.layer(layer)) slots.insert_or_assign({layer, i}, newSlot(layer, i));
            for (auto& [at, img] : slots) {
                if (at.first == layer) img = newSlot(layer, at.second);
            }
            continue;
        }
        if (args.size() < 2 || !number(args[1], n)) continue;
        if (bank) {
            if (args.size() < 3 || models.size() >= kModelsAhead) continue;
            const auto r = emoteProfiles_.resolve(args[2]);
            if (!r || std::find(models.begin(), models.end(), r->model) != models.end()) continue;
            if (auto m = emoteModels_.find(r->model); m != emoteModels_.end()) {
                if (auto model = m->second.lock()) {  // loaded before: its texture may be gone
                    if (std::find(held.begin(), held.end(), model) == held.end()) held.push_back(std::move(model));
                    continue;
                }
            }
            models.push_back(r->model);
            continue;
        }
        if (args.size() == 2) {
            slots.insert_or_assign({layer, n}, newSlot(layer, n));
        } else if (args[2] == "scale") {
            int32_t x = 100, y = 100;
            if ((args.size() > 3 && !plain(args[3], x)) || (args.size() > 4 && !plain(args[4], y))) continue;
            StageImage& img = record(layer, n);
            img.recordScaleX = static_cast<float>(x) / 100.0f, img.recordScaleY = static_cast<float>(y) / 100.0f;
        } else if (args[2] == "blur") {
            StageImage& img = record(layer, n);
            img.blurX = static_cast<int16_t>(args.size() > 3 && plain(args[3], v) ? std::min(v, 255) : 0);
            img.blurY = static_cast<int16_t>(args.size() > 4 && plain(args[4], v) ? std::min(v, 255) : 0);
        } else if (args[2] == "mode") {
            const std::string m = args.size() > 3 ? toLowerAscii(args[3]) : "";
            record(layer, n).filter = m == "mono" ? 1 : m == "sepia" ? 2 : m == "np" ? 3 : 0;
        } else if (pictures.size() < most) {
            // A load, as setImage and markLoad leave the slot (a subcommand names no picture).
            const auto parts = spriteParts(assets_, args[2]);
            if (parts.empty()) continue;
            StageImage& img = record(layer, n);
            img.parts = parts;
            img.solid = false;
            loadImageMode(img);
            img.loadScaled = true;
            loadImageRecord(img);
            pictures.push_back(loadOf(img));
        }
    }
    picturesAhead_ = std::move(pictures);
    ++picturesSerial_;
    soundsAhead_->want(std::move(sounds));

    modelsHeld_ = std::move(held);
    wantModels(models);
}

const CstScene* ScenePlayer::calledScene(const std::string& name) {
    if (auto it = calledScenes_.find(name); it != calledScenes_.end()) return it->second ? &*it->second : nullptr;
    if (calledScenes_.size() >= 32) return nullptr;  // enough for one look (lookAhead makes room)
    std::optional<CstScene> scene;
    const auto ref = assets_.find(name + ".cst");
    if (ref && ref->entry->length <= 4096) {  // a few lines that put up a picture
        try {
            scene = CstScene::parse(ref->archive->read(*ref->entry));
        } catch (const Error&) {
        }
    }
    const auto& kept = calledScenes_.emplace(name, std::move(scene)).first->second;
    return kept ? &*kept : nullptr;
}

void ScenePlayer::wantModels(const std::vector<std::string>& models) {
    std::vector<std::pair<std::string, LoadAhead<std::shared_ptr<const EmoteModel>>::Job>> jobs;
    for (const auto& name : models) {
        auto ref = assets_.find(EmoteProfiles::modelFile(name));
        if (!ref || ref->archive->loose() || badModels_.count(name)) continue;
        jobs.emplace_back(name, [ref = *ref, keys = assets_.emoteKeys(), start = EmoteProfiles::modelStart(name)]() -> std::optional<std::shared_ptr<const EmoteModel>> {
            // As AssetIndex::emoteKey, which keeps the key when the line asks for a model itself.
            const Bytes file = ref.archive->read(*ref.entry);
            auto key = std::find_if(keys.begin(), keys.end(), [&](uint32_t k) { return Psb::keyFits(file, k); });
            auto model = EmoteModel::load(file, key == keys.end() ? 0 : *key, start);
            if (!model) return std::nullopt;
            return std::make_shared<const EmoteModel>(std::move(*model));
        });
    }
    modelsAhead_->want(std::move(jobs));
}

}  // namespace nyan::cs2

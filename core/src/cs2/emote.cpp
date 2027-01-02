#include "nyan/cs2/emote.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <unordered_map>
#include <unordered_set>

#include "cs2/emote_points.hpp"
#include "nyan/common/error.hpp"
#include "nyan/cs2/psb.hpp"

namespace nyan::cs2 {
namespace {

constexpr std::array<float, 32> identityMesh() {
    std::array<float, 32> m{};
    for (int j = 0; j < 4; ++j) {
        for (int i = 0; i < 4; ++i) {
            m[(j * 4 + i) * 2] = static_cast<float>(i) / 3.0f;
            m[(j * 4 + i) * 2 + 1] = static_cast<float>(j) / 3.0f;
        }
    }
    return m;
}
constexpr std::array<float, 32> kIdentity = identityMesh();

}  // namespace

// One step of the transform from a layer's space to the model's, the innermost first, each linked to
// the one above: an affine map, or a mesh layer's bending of its rectangle (points in the
// rectangle's normalised space go through the patch). Rigid: the meshes above it only move what is
// below, by where its origin goes, without bending it (a layer that doesn't take its parents'
// bending: emotedriver 0x1003f530).
struct EmoteModel::Step {
    enum class Kind { Affine, Mesh, Rigid } kind = Kind::Affine;
    const Step* up = nullptr;
    float a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;  // x' = a x + b y + tx, y' = c x + d y + ty
    float w = 1, h = 1, ox = 0, oy = 0;
    const float* mesh = nullptr;
};

namespace {

bool parseRect(const std::string& icon, float& w, float& h, float& ox, float& oy) {
    // Blank layers give their rectangle as "w:h:originX:originY".
    if (std::count(icon.begin(), icon.end(), ':') != 3) return false;
    char* e = nullptr;
    const char* p = icon.c_str();
    w = std::strtof(p, &e);
    h = std::strtof(e + 1, &e);
    ox = std::strtof(e + 1, &e);
    oy = std::strtof(e + 1, &e);
    return w > 0 && h > 0;
}

}  // namespace

// What only the loading needs: names not yet turned into indices.
struct EmoteModel::Loader {
    bool started = false;  // the base motion was given: curves are only looked for in such models
    std::unordered_map<std::string, int> icons, labels, params;
    std::unordered_map<std::string, int> motions;  // "<object>\n<motion>"
    std::vector<std::string> paramNames;           // in the order found

    static int intern(std::unordered_map<std::string, int>& ids, std::vector<std::string>& names, const std::string& s) {
        auto [it, added] = ids.try_emplace(s, static_cast<int>(names.size()));
        if (added) names.push_back(s);
        return it->second;
    }
};

namespace {

// A tweened curve `easing` lists, or none.
int16_t curveOf(const PsbValue& content, const char* name) {
    const PsbValue* v = content.get(name);
    return v && v->isNumber() ? static_cast<int16_t>(v->number()) : int16_t{-1};
}

// The sources the motion `start` ("<object>|<motion>") and those it shows take their pictures from.
std::unordered_set<std::string> sourcesOf(const PsbValue& root, const std::string& start) {
    std::unordered_set<std::string> sources, seen;
    std::vector<std::string> todo{start};
    while (!todo.empty()) {
        const std::string name = std::move(todo.back());
        todo.pop_back();
        const size_t bar = name.find('|');
        if (bar == std::string::npos || !seen.insert(name).second) continue;
        const PsbValue* motion = root["object"][name.substr(0, bar)]["motion"].get(name.substr(bar + 1));
        if (!motion) continue;
        auto layers = [&](auto& self, const PsbValue& list) -> void {
            for (const auto& l : list.list) {
                for (const auto& f : l["frameList"].list) {
                    const PsbValue& c = f["content"];
                    if (c.type != PsbValue::Type::Object) continue;
                    sources.insert(c["src"].str());
                    todo.push_back(c["src"].str() + '|' + c["icon"].str());
                }
                self(self, l["children"]);
            }
        };
        layers(layers, (*motion)["layer"]);
    }
    return sources;
}

}  // namespace

float EmoteModel::Curve::at(float t) const {
    const size_t n = std::min({x.size(), y.size(), p.size()});
    if (n < 2) return t;
    size_t k = 1;
    while (k + 1 < n && t > x[k]) ++k;
    const float h = x[k] - x[k - 1];
    if (!(h > 0)) return y[k];
    const float u = (t - x[k - 1]) / h, v = 1 - u;
    return v * y[k - 1] + u * y[k] + ((v * v * v - v) * p[k - 1] + (u * u * u - u) * p[k]) * h * h / 6;
}

std::optional<EmoteModel> EmoteModel::load(ByteSpan psz, uint32_t key, const std::string& start) {
    auto psb = Psb::load(psz, key);
    if (!psb) return std::nullopt;
    const PsbValue& root = psb->root();
    EmoteModel m;
    Loader ld;
    ld.started = !start.empty() && root["metadata"]["base"].isNull();
    m.meshes_.push_back(kIdentity);

    // The textures: source/<name>/texture (RGBA8 stored as BGRA) and their icons (sprite
    // rectangles), which image layers name as src <name>, icon <icon>. Version 3 models (Amakano 1)
    // split the parts over several sources (tex#000, tex#001); later ones have one, `tex`. They are
    // stacked into one atlas, each icon moved by its texture's place in it. Version 2 models (Witch's
    // Garden) have a source per group of parts, for all the costumes in the file: too much for one
    // column, so what the base motion can show is set out in rows.
    struct Source {
        const std::string* name;
        const PsbValue* icons;
        int w, h;
        ByteSpan px;
        int bytes;  // per pixel: 4, 2 (A8L8) or 1 (A8)
        int left = 0, top = 0;
    };
    const auto wanted = ld.started ? sourcesOf(root, start) : std::unordered_set<std::string>{};
    std::vector<Source> sources;
    constexpr int kGap = 2;  // clear rows between stacked textures, so filtering never mixes them
    if (const PsbValue* source = root.get("source"); source && source->type == PsbValue::Type::Object) {
        for (const auto& [name, src] : source->object) {
            const PsbValue& tex = src["texture"];
            if (tex.isNull() || (ld.started && !wanted.count(name))) continue;
            int w = static_cast<int>(tex.num("width")), h = static_cast<int>(tex.num("height"));
            int th = static_cast<int>(tex.num("truncated_height", h));
            ByteSpan px = psb->resource(static_cast<size_t>(tex["pixel"].i));
            const std::string& type = tex["type"].str();
            const int bytes = type == "RGBA8" ? 4 : type == "A8L8" ? 2 : type == "A8" ? 1 : 0;
            if (!bytes || w <= 0 || th <= 0 || px.size() < static_cast<size_t>(w) * th * bytes) continue;
            sources.push_back({&name, &src["icon"], w, th, px, bytes});
        }
    }
    if (sources.empty()) return std::nullopt;
    if (!ld.started) {
        for (auto& s : sources) {
            s.top = m.texH_ + (m.texH_ ? kGap : 0);
            m.texW_ = std::max(m.texW_, s.w);
            m.texH_ = s.top + s.h;
        }
    } else {
        // The tallest first, each row as tall as its first.
        std::vector<Source*> order;
        for (auto& s : sources) order.push_back(&s), m.texW_ = std::max(m.texW_, s.w);
        std::stable_sort(order.begin(), order.end(), [](const Source* a, const Source* b) { return a->h > b->h; });
        const int wide = std::max(m.texW_, 4096);
        int left = 0, top = 0;
        m.texW_ = 0;
        for (Source* s : order) {
            if (left > 0 && left + s->w > wide) left = 0, top = m.texH_ + kGap;
            s->left = left, s->top = top;
            left += s->w + kGap;
            m.texW_ = std::max(m.texW_, s->left + s->w);
            m.texH_ = std::max(m.texH_, top + s->h);
        }
    }
    m.rgba_.assign(static_cast<size_t>(m.texW_) * m.texH_ * 4, 0);
    for (const auto& s : sources) {
        for (int y = 0; y < s.h; ++y) {
            const uint8_t* from = s.px.data() + static_cast<size_t>(y) * s.w * s.bytes;
            uint8_t* to = m.rgba_.data() + (static_cast<size_t>(s.top + y) * m.texW_ + s.left) * 4;
            if (s.bytes < 4) {
                // Direct3D's A8L8 and A8 (black with its alpha), which the DLL's loader gives them to (0x10054b10).
                for (int x = 0; x < s.w; ++x) {
                    const uint8_t l = s.bytes == 2 ? from[x * 2] : uint8_t{0};
                    to[x * 4] = to[x * 4 + 1] = to[x * 4 + 2] = l;
                    to[x * 4 + 3] = s.bytes == 2 ? from[x * 2 + 1] : from[x];
                }
                continue;
            }
            for (int x = 0; x < s.w; ++x) {
                to[x * 4] = from[x * 4 + 2], to[x * 4 + 1] = from[x * 4 + 1];
                to[x * 4 + 2] = from[x * 4], to[x * 4 + 3] = from[x * 4 + 3];
            }
        }
        for (const auto& [iname, ic] : s.icons->object) {
            ld.icons[*s.name + '/' + iname] = static_cast<int>(m.icons_.size());
            m.icons_.push_back(
                Icon{static_cast<float>(ic.num("left") + s.left), static_cast<float>(ic.num("top") + s.top), static_cast<float>(ic.num("width")),
                     static_cast<float>(ic.num("height")), static_cast<float>(ic.num("originX")), static_cast<float>(ic.num("originY"))});
        }
    }
    if (ld.started) {
        for (const auto& e : root["easing"].list) {
            Curve c;
            if (!e.list.empty()) {
                for (double v : e.list[0]["x"].numbers()) c.x.push_back(static_cast<float>(v));
                for (double v : e.list[0]["y"].numbers()) c.y.push_back(static_cast<float>(v));
                for (double v : e.list[0]["p"].numbers()) c.p.push_back(static_cast<float>(v));
            }
            m.curves_.push_back(std::move(c));
        }
    }

    const PsbValue& meta = root["metadata"];
    for (const auto& v : meta["variableList"].list) m.variables_.push_back(v["label"].str());
    for (const auto& v : meta["instantVariableList"].list) m.instant_.insert(v.str());
    for (const auto& tv : meta["timelineControl"].list) {
        Timeline tl;
        tl.loopBegin = static_cast<float>(tv.num("loopBegin", -1));
        tl.loopEnd = static_cast<float>(tv.num("loopEnd", -1));
        tl.lastTime = static_cast<float>(tv.num("lastTime", -1));
        for (const auto& vv : tv["variableList"].list) {
            std::vector<Timeline::Key> keys;
            Timeline::Key k;
            for (const auto& f : vv["frameList"].list) {
                k.time = static_cast<float>(f.num("time"));
                k.end = f.num("type") == 0;
                if (!k.end && f["content"].type == PsbValue::Type::Object) {
                    k.value = static_cast<float>(f["content"].num("value"));
                    k.easing = static_cast<float>(f["content"].num("easing"));
                }
                tl.maxTime = std::max(tl.maxTime, k.time);
                keys.push_back(k);
            }
            tl.variables.push_back(vv["label"].str());
            if (!keys.empty()) tl.tracks.emplace_back(vv["label"].str(), std::move(keys));
        }
        m.timelines_[tv["label"].str()] = std::move(tl);
    }
    for (const auto& ev : meta["eyeControl"].list) {
        if (ev.num("enabled", 1) == 0 || m.blink_) continue;
        Blink b;
        b.variable = ev["label"].str();
        b.beginFrame = static_cast<int>(ev.num("beginFrame"));
        b.endFrame = static_cast<int>(ev.num("endFrame"));
        b.frames = static_cast<float>(ev.num("blinkFrameCount", 16));
        b.intervalMin = static_cast<float>(ev.num("blinkIntervalMin", 30));
        b.intervalMax = static_cast<float>(ev.num("blinkIntervalMax", 180));
        b.enabled = ev.num("blinkEnabled") != 0;
        m.blink_ = std::move(b);
    }
    for (const auto& mv : meta["mouthControl"].list) {
        if (m.talk_.empty()) m.talk_ = mv["talkLabel"].str();
    }
    // Physics (emotedriver.dll 0x1000e3d0 / 0x1000e060 / 0x1000e230 for the bust, 0x1000f790 /
    // 0x1000f260 / 0x1000ee80 for hair and parts): enabled entries only.
    auto vec3 = [](const PsbValue& v) {
        return std::array<float, 3>{static_cast<float>(v.num("x")), static_cast<float>(v.num("y")), static_cast<float>(v.num("z"))};
    };
    auto pair = [](const PsbValue& v, float* out) {
        auto n = v.numbers();
        for (size_t k = 0; k < 2 && k < n.size(); ++k) out[k] = static_cast<float>(n[k]);
    };
    for (const auto& bv : meta["bustControl"].list) {
        if (bv.num("enabled", 1) == 0) continue;
        Bust b;
        b.layer = bv["baseLayer"].str(), b.varLR = bv["var_lr"].str(), b.varUD = bv["var_ud"].str();
        b.gravity = static_cast<float>(bv.num("gravity")), b.spring = static_cast<float>(bv.num("spring"));
        b.friction = static_cast<float>(bv.num("friction"));
        b.scaleX = static_cast<float>(bv.num("scale_x", 1)), b.scaleY = static_cast<float>(bv.num("scale_y", 1));
        const PsbValue& pr = bv["param"];
        b.op = vec3(pr["op"]), b.p = vec3(pr["p"]), b.pv = vec3(pr["pv"]);
        b.ofs = static_cast<float>(pr.num("ofs"));
        m.busts_.push_back(std::move(b));
    }
    auto pends = [&](const PsbValue& list, std::vector<Pend>& out) {
        for (const auto& hv : list.list) {
            if (hv.num("enabled", 1) == 0) continue;
            Pend h;
            h.layer = hv["baseLayer"].str(), h.varLR = hv["var_lr"].str(), h.varLRM = hv["var_lrm"].str();
            h.varUD = hv["var_ud"].str();
            h.gravity = static_cast<float>(hv.num("gravity"));
            h.frictionX = static_cast<float>(hv.num("friction_x")), h.frictionY = static_cast<float>(hv.num("friction_y"));
            h.bRate = static_cast<float>(hv.num("b_rate")), h.vBound = static_cast<float>(hv.num("v_bound"));
            h.udEft = static_cast<int>(hv.num("ud_eft"));
            pair(hv["length"], h.length);
            pair(hv["scale_x"], h.scaleX);
            pair(hv["scale_y"], h.scaleY);
            h.bendSpd = static_cast<float>(hv.num("bend_spd")), h.bendVol = static_cast<float>(hv.num("bend_vol"));
            const PsbValue& pr = hv["param"];
            h.op = vec3(pr["op"]);
            for (size_t k = 0; k < 2; ++k) {
                if (k < pr["bp"].list.size()) h.bp[k] = vec3(pr["bp"].list[k]);
                if (k < pr["p"].list.size()) h.p[k] = vec3(pr["p"].list[k]);
                if (k < pr["pv"].list.size()) h.pv[k] = vec3(pr["pv"].list[k]);
            }
            h.ofs = static_cast<float>(pr.num("ofs"));
            h.bendR = static_cast<float>(pr.num("bendR")), h.bendS = static_cast<float>(pr.num("bendS"));
            out.push_back(std::move(h));
        }
    };
    // Clamps (loader 0x10015850): enabled pairs.
    for (const auto& cv : meta["clampControl"].list) {
        if (cv.num("enabled", 1) == 0) continue;
        m.clamps_.push_back({static_cast<int>(cv.num("type")), static_cast<float>(cv.num("min")),
                             static_cast<float>(cv.num("max")), cv["var_lr"].str(), cv["var_ud"].str()});
    }
    for (const auto& sv : meta["selectorControl"].list) {
        if (sv.num("enabled", 1) == 0) continue;
        Selector s;
        s.label = sv["label"].str();
        for (const auto& ov : sv["optionList"].list) {
            s.options.push_back({ov["label"].str(), static_cast<float>(ov.num("offValue", 1)),
                                 static_cast<float>(ov.num("onValue", 0))});
        }
        m.selectors_.push_back(std::move(s));
    }
    pends(meta["hairControl"], m.hairs_);
    pends(meta["partsControl"], m.parts_);

    for (const auto& b : m.busts_) m.anchors_.push_back(b.layer);
    for (const auto* list : {&m.hairs_, &m.parts_}) {
        for (const auto& h : *list) m.anchors_.push_back(h.layer);
    }
    std::sort(m.anchors_.begin(), m.anchors_.end());
    m.anchors_.erase(std::unique(m.anchors_.begin(), m.anchors_.end()), m.anchors_.end());

    // The motions, named first: layers refer to them.
    for (const auto& [oname, obj] : root["object"].object) {
        for (const auto& [mname, mv] : obj["motion"].object) {
            ld.motions.try_emplace(oname + '\n' + mname, static_cast<int>(ld.motions.size()));
        }
    }
    m.motions_.resize(ld.motions.size());
    for (const auto& [oname, obj] : root["object"].object) {
        for (const auto& [mname, mv] : obj["motion"].object) {
            Motion mo;
            if (const PsbValue* p = mv.get("parameterize"); p && p->isNumber()) mo.parameterize = static_cast<int>(p->number());
            mo.last = static_cast<float>(mv.num("lastTime")), mo.loop = static_cast<float>(mv.num("loopTime", -1));
            for (const auto& pv : mv["parameter"].list) {
                mo.params.push_back({Loader::intern(ld.params, ld.paramNames, pv["id"].str()), static_cast<float>(pv.num("rangeBegin")),
                                     static_cast<float>(pv.num("rangeEnd")), static_cast<float>(pv.num("division"))});
            }
            m.addLayers(ld, mo, mv["layer"], mo.roots);
            // The masks' layers, by name; only images and shown motions make a mask (0x10049130).
            for (auto& L : mo.layers) {
                std::vector<int> at;
                for (size_t k = 0; k < mo.layers.size(); ++k) {
                    Layer& o = mo.layers[k];
                    if ((o.type != 0 && o.type != 3) || (L.stencilType & 4) == 0) continue;
                    if (std::find(L.stencilMasks.begin(), L.stencilMasks.end(), o.label) == L.stencilMasks.end()) continue;
                    at.push_back(static_cast<int>(k)), o.masks = true;
                }
                L.stencilMasks = std::move(at);
                if ((L.stencilType & 3) != 0 && !L.children.empty() && (L.type == 0 || L.type == 3 || L.type == 12)) L.masks = true;
                m.sums_ = m.sums_ || !L.inherits;
            }
            // Each layer's index (layerIndexMap, by label; 999 without one), which the priority lists name.
            const PsbValue& indexMap = mv["layerIndexMap"];
            std::vector<int> index(mo.layers.size(), 999);
            for (size_t k = 0; k < index.size(); ++k) {
                if (const PsbValue* ix = indexMap.get(m.labels_[static_cast<size_t>(mo.layers[k].label)])) index[k] = static_cast<int>(ix->number());
            }
            for (const auto& pf : mv["priority"].list) {
                const std::vector<double> order = pf["content"].numbers();
                if (order.empty()) continue;
                std::map<int, int> rank;
                for (size_t n = 0; n < order.size(); ++n) rank[static_cast<int>(order[n])] = static_cast<int>(n);
                std::vector<int> ranks(index.size(), -1);
                for (size_t k = 0; k < index.size(); ++k) {
                    if (auto it = rank.find(index[k]); it != rank.end()) ranks[k] = it->second;
                }
                mo.priority.emplace_back(static_cast<float>(pf.num("time")), std::move(ranks));
            }
            m.motions_[static_cast<size_t>(ld.motions[oname + '\n' + mname])] = std::move(mo);
        }
    }
    if (auto it = ld.motions.find(meta["base"]["chara"].str() + '\n' + meta["base"]["motion"].str()); it != ld.motions.end()) m.base_ = it->second;
    if (const size_t bar = start.find('|'); ld.started && bar != std::string::npos) {
        if (auto it = ld.motions.find(start.substr(0, bar) + '\n' + start.substr(bar + 1)); it != ld.motions.end()) m.base_ = it->second;
        // Whether it shows motions that run by themselves: more than one key, and no variable picks it.
        std::vector<bool> seen(m.motions_.size());
        bool runs = false;
        auto look = [&](auto& self, int index) -> void {
            if (index < 0 || seen[static_cast<size_t>(index)]) return;
            seen[static_cast<size_t>(index)] = true;
            const Motion& mo = m.motions_[static_cast<size_t>(index)];
            for (const auto& L : mo.layers) {
                int keys = 0;
                for (const auto& f : L.frames) {
                    keys += f.content;
                    if (L.type == 3) self(self, f.motion);
                }
                runs = runs || (keys > 1 && L.parameterize < 0 && mo.parameterize < 0);
            }
        };
        look(look, m.base_);
        if (runs) m.clock_ = Loader::intern(ld.params, ld.paramNames, kClock);
    }

    // The variables in name order, so a pose's are gathered in one pass over the player's map.
    std::vector<int> byName(ld.paramNames.size()), place(byName.size());
    for (size_t k = 0; k < byName.size(); ++k) byName[k] = static_cast<int>(k);
    std::sort(byName.begin(), byName.end(),
              [&](int a, int b) { return ld.paramNames[static_cast<size_t>(a)] < ld.paramNames[static_cast<size_t>(b)]; });
    for (size_t k = 0; k < byName.size(); ++k) {
        place[static_cast<size_t>(byName[k])] = static_cast<int>(k);
        m.params_.push_back(ld.paramNames[static_cast<size_t>(byName[k])]);
    }
    for (auto& mo : m.motions_) {
        for (auto& p : mo.params) p.var = place[static_cast<size_t>(p.var)];
    }
    if (m.clock_ >= 0) m.clock_ = place[static_cast<size_t>(m.clock_)];

    // Which layers lead to an anchor layer, through the motions they show too (these may nest in any
    // order, so until nothing changes).
    for (bool changed = true; changed;) {
        changed = false;
        for (auto& mo : m.motions_) {
            for (size_t k = mo.layers.size(); k-- > 0;) {  // children come after their parent
                Layer& L = mo.layers[k];
                if (L.holdsAnchor) continue;
                bool holds = L.anchor >= 0;
                for (int c : L.children) holds = holds || mo.layers[static_cast<size_t>(c)].holdsAnchor;
                if (L.type == 3) {
                    for (const auto& f : L.frames) {
                        if (holds || f.motion < 0) continue;
                        for (const auto& n : m.motions_[static_cast<size_t>(f.motion)].layers) holds = holds || n.holdsAnchor;
                    }
                }
                if (holds) L.holdsAnchor = changed = true;
            }
        }
    }
    // The same for the masks.
    for (bool changed = true; changed;) {
        changed = false;
        for (auto& mo : m.motions_) {
            for (size_t k = mo.layers.size(); k-- > 0;) {
                Layer& L = mo.layers[k];
                if (L.holdsMask) continue;
                bool holds = L.masks;
                for (int c : L.children) holds = holds || mo.layers[static_cast<size_t>(c)].holdsMask;
                if (L.type == 3) {
                    for (const auto& f : L.frames) {
                        if (holds || f.motion < 0) continue;
                        for (const auto& n : m.motions_[static_cast<size_t>(f.motion)].layers) holds = holds || n.holdsMask;
                    }
                }
                if (holds) L.holdsMask = changed = true;
            }
        }
    }
    return m;
}

void EmoteModel::addLayers(Loader& ld, Motion& m, const PsbValue& list, std::vector<int>& out) {
    for (const auto& lv : list.list) {
        Layer L;
        const std::string& label = lv["label"].str();
        L.label = Loader::intern(ld.labels, labels_, label);
        L.type = static_cast<int>(lv.num("type"));
        if (L.type == 1) {
            auto it = std::lower_bound(anchors_.begin(), anchors_.end(), label);
            if (it != anchors_.end() && *it == label) L.anchor = static_cast<int>(it - anchors_.begin());
        }
        if (const PsbValue* p = lv.get("parameterize"); p && p->isNumber()) L.parameterize = static_cast<int>(p->number());
        L.meshTransform = lv.num("meshTransform") != 0;
        if (const PsbValue* im = lv.get("inheritMask"); im && im->isNumber()) L.inheritMask = static_cast<int>(im->number());
        if (const PsbValue* ms = lv.get("meshSyncChildMask"); ms && ms->isNumber()) L.meshSyncChildMask = static_cast<int>(ms->number());
        L.passedOver = L.inheritMask >= 0 && (L.inheritMask & 0x400000) != 0;
        L.independent = lv.num("motionIndependentLayerInherit") != 0;
        L.stencilType = static_cast<int>(lv.num("stencilType"));
        for (const auto& sv : lv["stencilCompositeMaskLayerList"].list) L.stencilMasks.push_back(Loader::intern(ld.labels, labels_, sv.str()));
        const auto& frames = lv["frameList"].list;
        L.times.reserve(frames.size()), L.frames.reserve(frames.size());
        for (const auto& fv : frames) {
            Frame f;
            L.times.push_back(static_cast<float>(fv.num("time")));
            f.type = static_cast<uint8_t>(fv.num("type"));
            const PsbValue& c = fv["content"];
            if (c.type == PsbValue::Type::Object) {
                f.content = true;
                const std::string &src = c["src"].str(), &icon = c["icon"].str();
                if (auto it = ld.icons.find(src + '/' + icon); it != ld.icons.end()) {
                    f.icon = it->second;
                    const Icon& ic = icons_[static_cast<size_t>(f.icon)];
                    f.rw = ic.width, f.rh = ic.height, f.rox = ic.originX, f.roy = ic.originY;
                    f.hasRect = true;
                } else {
                    f.hasRect = parseRect(icon, f.rw, f.rh, f.rox, f.roy);
                }
                if (auto it = ld.motions.find(src + '\n' + icon); it != ld.motions.end()) f.motion = it->second;
                if (const PsbValue* co = c.get("coord")) {
                    auto v = co->numbers();
                    f.hasCoord = true;
                    f.x = v.size() > 0 ? static_cast<float>(v[0]) : 0;
                    f.y = v.size() > 1 ? static_cast<float>(v[1]) : 0;
                    f.z = v.size() > 2 ? static_cast<float>(v[2]) : 0;
                }
                if (const PsbValue* a = c.get("angle")) f.hasAngle = true, f.angle = static_cast<float>(a->number());
                if (const PsbValue* o = c.get("opa")) f.hasOpa = true, f.opa = static_cast<float>(o->number());
                if (const PsbValue* me = c.get("mesh")) {
                    auto bp = (*me)["bp"].numbers();
                    f.mesh = 0;  // no points: the undeformed rectangle
                    if (bp.size() == 32) {
                        std::array<float, 32> mesh;
                        for (size_t k = 0; k < 32; ++k) mesh[k] = static_cast<float>(bp[k]);
                        f.mesh = static_cast<int>(meshes_.size());
                        meshes_.push_back(mesh);
                    }
                }
                auto field = [&](const char* name, float& v) {
                    if (const PsbValue* n = c.get(name); n && n->isNumber()) v = static_cast<float>(n->number()), f.shaped = true;
                };
                field("zx", f.zoomX), field("zy", f.zoomY), field("sx", f.slantX), field("sy", f.slantY);
                field("ox", f.pivotX), field("oy", f.pivotY);
                f.flipX = c.num("fx") != 0, f.flipY = c.num("fy") != 0;
                f.shaped = f.shaped || f.flipX || f.flipY;
                if (ld.started) {
                    f.curve = {curveOf(c, "ccc"), curveOf(c, "acc"), curveOf(c, "zcc"), curveOf(c, "scc"), curveOf(c, "occ"), curveOf(c["mesh"], "cc")};
                }
                f.timeOffset = static_cast<float>(c["motion"].num("timeOffset"));
                f.bm = static_cast<int>(c.num("bm"));
            }
            L.frames.push_back(f);
        }
        int index = static_cast<int>(m.layers.size());
        m.layers.push_back(std::move(L));
        out.push_back(index);
        std::vector<int> children;
        addLayers(ld, m, lv["children"], children);
        Layer& made = m.layers[static_cast<size_t>(index)];
        made.children = std::move(children);
        // (An anchor layer with nothing under it is only a place, which takes no matrix of its own.)
        made.inherits = made.inheritMask < 0 || (made.inheritMask & 0x1fc) == 0x1fc || (made.type == 1 && made.children.empty());
    }
}

const EmoteModel::Timeline* EmoteModel::timeline(const std::string& label) const {
    auto it = timelines_.find(label);
    return it == timelines_.end() ? nullptr : &it->second;
}

namespace {

// A layer's flips, slants, zooms and angle, and the matrix they make (0x1003d1b0; transformOrder is
// always flip, slant, zoom, turn).
struct Shape {
    bool flipX = false, flipY = false;
    float angle = 0, zoomX = 1, zoomY = 1, slantX = 0, slantY = 0;
};
struct Linear {
    float a = 1, b = 0, c = 0, d = 1;  // x' = a x + b y, y' = c x + d y
    Linear operator*(const Linear& o) const {
        return {a * o.a + b * o.c, a * o.b + b * o.d, c * o.a + d * o.c, c * o.b + d * o.d};
    }
};

Linear matrix(const Shape& s) {
    const float fx = s.flipX ? -1.0f : 1.0f, fy = s.flipY ? -1.0f : 1.0f, r = s.angle * 3.14159265f / 180.0f;
    const Linear slanted{s.zoomX * fx, s.zoomX * s.slantX * fy, s.zoomY * s.slantY * fx, s.zoomY * fy};
    const float c = std::cos(r), n = std::sin(r);
    return Linear{c, -n, n, c} * slanted;
}

// m^-1 x o; nothing (all at one point) if m has no inverse.
Linear under(const Linear& m, const Linear& o) {
    const float det = m.a * m.d - m.b * m.c;
    if (det == 0) return {0, 0, 0, 0};
    return Linear{m.d / det, -m.b / det, -m.c / det, m.a / det} * o;
}

}  // namespace

// What a layer hands on to what is under it.
struct EmoteModel::Place {
    const Step* step = nullptr;
    bool rigid = false;  // there is a Rigid step on the way
    float z = 0, opa = 1;
    int clip = -1;  // in Pose::clips
    bool masking = false;  // in a motion that is a mask
    // For models with layers that don't inherit all (sums_): the sums and the matrix since the shown
    // motion's root.
    Shape sum;
    Linear linear;
};

// A walk over the layers for one set of variables: the images of a pose (Anchors false), or only the
// anchor layers' places.
struct EmoteModel::Walk {
    const EmoteModel& model;
    const float* vars;
    Pose* pose = nullptr;
    std::vector<std::optional<std::array<float, 2>>>* found = nullptr;
    // The stencils in force (the layers being walked that are some), outermost first.
    std::vector<Pose::Shown> stencils;
    int showings = 0;  // of motions, so far

    float paramTime(const Motion& m, int idx) const {
        if (idx < 0 || idx >= static_cast<int>(m.params.size())) return 0.0f;
        const Param& p = m.params[static_cast<size_t>(idx)];
        const float v = std::clamp(vars[p.var], std::min(p.begin, p.end), std::max(p.begin, p.end));
        return p.end != p.begin ? (v - p.begin) * p.division / (p.end - p.begin) : 0.0f;
    }

    template <bool Anchors>
    void motion(int index, float t, const Place& at, int depth) {
        if (depth > 16 || index < 0) return;
        const Motion& m = model.motions_[static_cast<size_t>(index)];
        const int showing = showings++;
        if (m.parameterize >= 0) {
            t = paramTime(m, m.parameterize);
        } else if (model.clock_ >= 0 && t >= m.last && m.last > 0) {
            // Around from loopTime (0x10040ea0), or staying before the end (fitted: the keys end there).
            t = m.loop >= 0 && m.last > m.loop ? m.loop + std::fmod(t - m.loop, m.last - m.loop) : m.last - 1;
        }
        if constexpr (Anchors) {
            layers<true>(m, m.roots, t, at, nullptr, showing, depth);
        } else {
            // The priority list in force (front to back) orders this motion's items (each layer's
            // images, its children's apart); depth sorting later keeps this order between items at
            // the same depth.
            const std::vector<int>* ranks = nullptr;
            for (const auto& [pt, list] : m.priority) {
                if (pt <= t + 1e-4f) ranks = &list;
            }
            auto& items = pose->items;
            const size_t first = items.size(), from = pose->draws.size();
            layers<false>(m, m.roots, t, at, ranks, showing, depth);
            auto front = [](const Pose::Item& a, const Pose::Item& b) { return a.rank > b.rank; };
            const auto begin = items.begin() + static_cast<std::ptrdiff_t>(first);
            if (ranks && !std::is_sorted(begin, items.end(), front)) {
                std::stable_sort(begin, items.end(), front);
                auto& sorted = pose->sorted;
                sorted.clear();
                for (auto it = begin; it != items.end(); ++it) {
                    sorted.insert(sorted.end(), pose->draws.begin() + it->from, pose->draws.begin() + it->to);
                }
                std::copy(sorted.begin(), sorted.end(), pose->draws.begin() + static_cast<std::ptrdiff_t>(from));
            }
            items.resize(first);
        }
    }

    template <bool Anchors>
    void layers(const Motion& m, const std::vector<int>& list, float t, const Place& parent, const std::vector<int>* ranks,
                int showing, int depth) {
        for (int li : list) {
            const Layer& L = m.layers[static_cast<size_t>(li)];
            if (Anchors && !L.holdsAnchor) continue;
            const float lt = L.parameterize >= 0 ? paramTime(m, L.parameterize) : t;
            // The key in force: the last at or before lt; type 3 tweens to the next key.
            size_t k = 0;
            while (k < L.times.size() && L.times[k] <= lt + 1e-4f) ++k;
            static const Frame kNone;  // nothing of its own now; its children still draw
            const Frame* cur = k > 0 && L.frames[k - 1].type != 0 && L.frames[k - 1].content ? &L.frames[k - 1] : &kNone;
            bool turns = cur->hasCoord || cur->hasAngle;
            float x = cur->x, y = cur->y, fz = cur->z, angle = cur->angle, fopa = cur->opa;
            const float* mesh = cur->mesh >= 0 ? model.meshes_[static_cast<size_t>(cur->mesh)].data() : nullptr;
            float mixed[32];
            bool shaped = cur->shaped;
            float zoomX = cur->zoomX, zoomY = cur->zoomY, slantX = cur->slantX, slantY = cur->slantY;
            if (cur->type == 3 && k < L.frames.size() && L.frames[k].content && L.times[k] > L.times[k - 1]) {
                const Frame& nxt = L.frames[k];
                const float at = (lt - L.times[k - 1]) / (L.times[k] - L.times[k - 1]);
                auto way = [&](size_t which) {
                    const int c = cur->curve[which];
                    return c < 0 || c >= static_cast<int>(model.curves_.size()) ? at : model.curves_[static_cast<size_t>(c)].at(at);
                };
                auto mix = [](float a, float b, float w) { return a + (b - a) * w; };
                if (cur->hasCoord || nxt.hasCoord) {
                    const float w = way(0);
                    turns = true, x = mix(x, nxt.x, w), y = mix(y, nxt.y, w), fz = mix(fz, nxt.z, w);
                }
                if (cur->hasAngle || nxt.hasAngle) {
                    turns = true;
                    if (angle != nxt.angle) {
                        // The short way round, then back into a turn (0x1002b8f0; Amakano 2's 0x10031500):
                        // models write small turns either way as 356 and 4.
                        float to = nxt.angle;
                        if (to - angle > 180.0f) to -= 360.0f;
                        else if (angle - to > 180.0f) to += 360.0f;
                        angle = mix(angle, to, way(1));
                        if (angle < 0.0f) angle += 360.0f;
                        else if (angle >= 360.0f) angle -= 360.0f;
                    }
                }
                if (shaped || nxt.shaped) {
                    shaped = true;
                    const float z = way(2), s = way(3);
                    zoomX = mix(zoomX, nxt.zoomX, z), zoomY = mix(zoomY, nxt.zoomY, z);
                    slantX = mix(slantX, nxt.slantX, s), slantY = mix(slantY, nxt.slantY, s);
                }
                if (cur->hasOpa || nxt.hasOpa) fopa = mix(fopa, nxt.opa, way(4));
                if ((cur->mesh >= 0 || nxt.mesh >= 0) && cur->mesh != nxt.mesh) {
                    const float* a = model.meshes_[static_cast<size_t>(std::max(0, cur->mesh))].data();
                    const float* b = model.meshes_[static_cast<size_t>(std::max(0, nxt.mesh))].data();
                    const float w = way(5);
                    for (int q = 0; q < 32; ++q) mixed[q] = a[q] + (b[q] - a[q]) * w;
                    mesh = mixed;
                }
            }
            const float opa = parent.opa * std::clamp(fopa / 255.0f, 0.0f, 1.0f);
            // Nothing under it shows either, but it can be a mask.
            if (!Anchors && !(opa > 0) && !L.passedOver && !L.holdsMask && !parent.masking) continue;
            const float z = parent.z + fz;

            // Not taking the parents' bending (inheritMask without 0x2000000): the meshes above
            // only move this layer and what is under it (0x1003f530, +0x2c1).
            const Step* mine = parent.step;
            bool held = parent.rigid;
            Step hold, own, bend;
            Place here;
            if (L.inheritMask >= 0 && (L.inheritMask & 0x2000000) == 0) {
                hold.kind = Step::Kind::Rigid, hold.up = mine;
                mine = &hold, held = true;
            }
            if (shaped || !L.inherits) {
                const Shape& up = parent.sum;
                Shape& sum = here.sum;
                sum = {cur->flipX, cur->flipY, angle, zoomX, zoomY, slantX, slantY};
                const Linear alone = matrix(sum);
                const int bits = L.inherits ? 0x1fc : L.inheritMask;
                if (bits & 4) sum.flipX ^= up.flipX;
                if (bits & 8) sum.flipY ^= up.flipY;
                if (bits & 0x10) sum.angle += up.angle;
                if (bits & 0x20) sum.zoomX *= up.zoomX;
                if (bits & 0x40) sum.zoomY *= up.zoomY;
                if (bits & 0x80) sum.slantX += up.slantX;
                if (bits & 0x100) sum.slantY += up.slantY;
                here.linear = L.inherits ? parent.linear * alone : matrix(sum);
                const Linear l = L.inherits ? alone : under(parent.linear, here.linear);
                own.a = l.a, own.b = l.b, own.tx = x;
                own.c = l.c, own.d = l.d, own.ty = y;
                own.up = mine;
                mine = &own;
            } else if (turns) {
                const float a = angle * 3.14159265f / 180.0f;
                const float c = a == 0 ? 1.0f : std::cos(a), s = a == 0 ? a : std::sin(a);
                own.a = c, own.b = -s, own.tx = x;
                own.c = s, own.d = c, own.ty = y;
                own.up = mine;
                mine = &own;
            }
            if (model.sums_ && L.inherits && !shaped) {
                here.sum = parent.sum;
                here.sum.angle += angle;
                here.linear = turns ? parent.linear * Linear{own.a, own.b, own.c, own.d} : parent.linear;
            }
            here.step = mine, here.rigid = held, here.z = z, here.opa = opa, here.clip = parent.clip, here.masking = parent.masking;
            // A shown motion: from its own start, sums included, unless the layer says otherwise. Its time
            // goes on from the key that shows it (0x10040ea0); under a variable's key, as the clock does.
            Step moved;
            auto inside = [&] {
                Place p = here;
                p.masking = p.masking || L.masks;
                if (!L.independent) p.sum = {}, p.linear = {};
                if (cur->pivotX != 0 || cur->pivotY != 0) {
                    moved.tx = -cur->pivotX, moved.ty = -cur->pivotY, moved.up = mine;
                    p.step = &moved;
                }
                return p;
            };
            const float inner = model.clock_ < 0 ? lt + cur->timeOffset
                                : L.parameterize >= 0 || m.parameterize >= 0 ? vars[model.clock_] + cur->timeOffset
                                                      : lt - (k > 0 ? L.times[k - 1] : 0.0f) + cur->timeOffset;
            if constexpr (Anchors) {
                if (L.anchor >= 0 && !(*found)[static_cast<size_t>(L.anchor)]) {
                    // Its origin through its own and its parents' transforms.
                    float px = 0, py = 0;
                    emote::applySteps<float>(mine, held, &px, &py, 1);
                    (*found)[static_cast<size_t>(L.anchor)] = {px, py};
                }
                if (L.type == 3 && cur->motion >= 0) motion<true>(cur->motion, inner, inside(), depth + 1);
            } else {
                const uint32_t from = static_cast<uint32_t>(pose->draws.size());
                const bool ownMask = L.type == 12 && L.masks && (L.stencilType & 4) == 0;
                if ((L.type == 0 || ownMask) && cur->icon >= 0) {
                    Draw d;
                    d.icon = &model.icons_[static_cast<size_t>(cur->icon)];
                    d.opacity = opa;
                    d.z = z;
                    d.blend = cur->bm & 0xF;
                    d.label = L.label;
                    d.slot = from;
                    d.stencilAt = static_cast<uint32_t>(pose->stencils.size());
                    d.stencilCount = static_cast<uint32_t>(stencils.size());
                    d.maskOnly = ownMask, d.clip = here.clip;
                    for (const auto& s : stencils) {
                        pose->stencils.push_back({s.layer->stencilType & 3, 0, 0});
                        pose->maskOf.push_back(s);  // evaluate() finds their images
                    }
                    const size_t at = static_cast<size_t>(from) * kStride;
                    if (pose->xs.size() < at + kStride) pose->xs.resize(at + kStride), pose->ys.resize(at + kStride);
                    emote::gridPoints(mesh, cur->rw, cur->rh, cur->rox + cur->pivotX, cur->roy + cur->pivotY, mine, held, &pose->xs[at],
                                      &pose->ys[at]);
                    pose->draws.push_back(d);
                } else if (L.type == 3 && cur->motion >= 0) {
                    motion<false>(cur->motion, inner, inside(), depth + 1);
                } else if (L.type == 7 && cur->content) {
                    here.clip = clipped(*cur, here);
                }
                const uint32_t to = static_cast<uint32_t>(pose->draws.size());
                if (to > from) pose->items.push_back({ranks ? (*ranks)[static_cast<size_t>(li)] : -1, from, to});
                if (to > from && L.masks) pose->shown.push_back({&L, &m, showing, from, to});
            }

            if (L.children.empty()) continue;
            if (L.meshTransform && (L.meshSyncChildMask & 8) != 0 && mesh && cur->hasRect) {
                bend.kind = Step::Kind::Mesh;
                bend.w = cur->rw, bend.h = cur->rh, bend.ox = cur->rox, bend.oy = cur->roy;
                bend.mesh = mesh;
                bend.up = mine;
                here.step = &bend;
            }
            // A layer with a stencilType masks what is under it, not what it shows itself (0x1004958b
            // copies stencilType to each draw's chain, 0x10049287 links it to the stencil above). One
            // without a picture where its picture is the mask is none (the DLL's 0x1003ea40).
            const bool stencil = (L.stencilType & 3) != 0 &&
                                 (L.type == 12 && (L.stencilType & 4) != 0 ? true : L.type == 3 ? cur->content : cur->icon >= 0);
            if (stencil) stencils.push_back({&L, &m, showing});
            if (L.passedOver) {
                const int clip = here.clip;
                here = parent;
                here.clip = clip;
            }
            layers<Anchors>(m, L.children, t, here, ranks, showing, depth);
            if (stencil) stencils.pop_back();
        }
    }

    // A clip layer (type 7): 32 x 32 about its origin by its own matrix, as the upright rectangle around
    // that, within the one it is under (0x10040980). The meshes above only move it.
    int clipped(const Frame& f, const Place& at) {
        float x[4] = {-16 - f.pivotX, 16 - f.pivotX, 16 - f.pivotX, -16 - f.pivotX};
        float y[4] = {-16 - f.pivotY, -16 - f.pivotY, 16 - f.pivotY, 16 - f.pivotY};
        Step still;
        still.kind = Step::Kind::Rigid, still.up = at.step;
        emote::applySteps<float>(&still, true, x, y, 4);
        std::array<float, 4> r{std::min({x[0], x[1], x[2], x[3]}), std::min({y[0], y[1], y[2], y[3]}),
                               std::max({x[0], x[1], x[2], x[3]}), std::max({y[0], y[1], y[2], y[3]})};
        if (at.clip >= 0) {
            const auto& o = pose->clips[static_cast<size_t>(at.clip)];
            r = {std::max(r[0], o[0]), std::max(r[1], o[1]), std::min(r[2], o[2]), std::min(r[3], o[3])};
        }
        pose->clips.push_back(r);
        return static_cast<int>(pose->clips.size()) - 1;
    }
};

void EmoteModel::inputs(const std::map<std::string, float>& vars, std::vector<float>& out) const {
    // Both in name order; a variable without a value is 0.
    out.assign(params_.size(), 0.0f);
    auto it = vars.begin();
    for (size_t k = 0; k < params_.size() && it != vars.end();) {
        const int c = it->first.compare(params_[k]);
        if (c < 0) {
            ++it;
        } else {
            if (c == 0) out[k] = it->second;
            ++k;
        }
    }
}

void EmoteModel::evaluate(const std::map<std::string, float>& vars, float time, Pose& pose) const {
    inputs(vars, pose.next);
    evaluate(pose.next, time, pose);
}

void EmoteModel::evaluate(const std::vector<float>& inputs, float time, Pose& pose) const {
    if (evaluated(inputs, time, pose)) return;
    pose.vars = inputs;
    pose.model = this, pose.time = time;
    pose.draws.clear(), pose.stencils.clear(), pose.masks.clear(), pose.items.clear();
    pose.clips.clear(), pose.maskOf.clear(), pose.shown.clear();
    Walk walk{*this, pose.vars.data(), &pose, nullptr, {}};
    walk.motion<false>(base_, clock_ >= 0 ? time + pose.vars[static_cast<size_t>(clock_)] : time, {}, 0);

    auto& draws = pose.draws;
    // Each stencilled image gets its masks' images (of the stencil's layer and those it names), by slot.
    for (const auto& d : draws) {
        for (uint32_t k = d.stencilAt; k < d.stencilAt + d.stencilCount; ++k) {
            const Pose::Shown& s = pose.maskOf[k];
            const std::vector<int>& named = s.layer->stencilMasks;
            auto masks = [&](const Draw& m) {
                for (const auto& o : pose.shown) {
                    if (m.slot < o.from || m.slot >= o.to || o.showing != s.showing) continue;
                    if (o.layer == s.layer || std::any_of(named.begin(), named.end(), [&](int n) { return &s.motion->layers[static_cast<size_t>(n)] == o.layer; }))
                        return true;
                }
                return false;
            };
            pose.stencils[k].maskAt = static_cast<uint32_t>(pose.masks.size());
            for (const auto& m : draws) {
                if (&m != &d && masks(m)) pose.masks.push_back(m.slot);
            }
            pose.stencils[k].maskCount = static_cast<uint32_t>(pose.masks.size()) - pose.stencils[k].maskAt;
        }
    }
    // Back to front by depth.
    std::stable_sort(draws.begin(), draws.end(), [](const Draw& a, const Draw& b) { return a.z < b.z; });
    if (!pose.masks.empty()) {
        pose.place.resize(draws.size());
        for (size_t k = 0; k < draws.size(); ++k) pose.place[draws[k].slot] = static_cast<uint32_t>(k);
        for (auto& m : pose.masks) m = pose.place[m];
    }
}

int EmoteModel::input(const std::string& name) const {
    const auto it = std::lower_bound(params_.begin(), params_.end(), name);
    return it != params_.end() && *it == name ? static_cast<int>(it - params_.begin()) : -1;
}

EmoteModel::Swaps EmoteModel::swaps() const {
    Swaps out(params_.size());
    // A layer's time as the walk has it: (v - begin) x rate + offset for an input's value v between low
    // and high, or fixed (var -1).
    struct Time {
        int var = -1;
        float begin = 0, rate = 0, offset = 0, low = 0, high = 0;
        auto operator<=>(const Time&) const = default;
    };
    auto param = [](const Motion& m, int idx) {
        Time t;
        if (idx < 0 || idx >= static_cast<int>(m.params.size())) return t;
        const Param& p = m.params[static_cast<size_t>(idx)];
        if (p.end == p.begin || p.division == 0) return t;
        return Time{p.var, p.begin, p.division / (p.end - p.begin), 0, std::min(p.begin, p.end), std::max(p.begin, p.end)};
    };
    auto add = [&](const Time& t, const std::vector<float>& times) {
        std::vector<float> at;
        for (float k : times) {
            const float v = (k - t.offset) / t.rate + t.begin;
            if (v >= t.low && v <= t.high) at.push_back(v);
        }
        if (at.empty()) return;
        std::sort(at.begin(), at.end());
        auto& layers = out[static_cast<size_t>(t.var)];
        if (std::find(layers.begin(), layers.end(), at) == layers.end()) layers.push_back(std::move(at));
    };
    auto shows = [](const Frame& f) { return f.type != 0 && f.content; };
    std::set<std::pair<int, Time>> seen;
    std::vector<float> times;
    auto motion = [&](auto& self, int index, Time t, int depth) -> void {
        if (depth > 16 || index < 0) return;
        const Motion& m = motions_[static_cast<size_t>(index)];
        if (m.parameterize >= 0) t = param(m, m.parameterize);
        if (!seen.insert({index, t}).second) return;
        if (t.var >= 0 && m.priority.size() > 1) {
            times.clear();
            for (size_t k = 1; k < m.priority.size(); ++k) {
                if (m.priority[k].second != m.priority[k - 1].second) times.push_back(m.priority[k].first);
            }
            add(t, times);
        }
        for (const Layer& L : m.layers) {
            const Time lt = L.parameterize >= 0 ? param(m, L.parameterize) : t;
            if (lt.var >= 0) {
                times.clear();
                for (size_t k = 1; k < L.frames.size(); ++k) {
                    const Frame &a = L.frames[k - 1], &b = L.frames[k];
                    const bool both = shows(a) && shows(b);
                    const bool other = both ? a.icon != b.icon || a.motion != b.motion || a.bm != b.bm || a.flipX != b.flipX || a.flipY != b.flipY ||
                                                    a.pivotX != b.pivotX || a.pivotY != b.pivotY
                                              : shows(a) != shows(b);
                    const bool jump = both && a.type != 3 && (a.x != b.x || a.y != b.y || a.z != b.z || a.angle != b.angle ||
                                                             a.zoomX != b.zoomX || a.zoomY != b.zoomY || a.slantX != b.slantX || a.slantY != b.slantY ||
                                                             a.opa != b.opa || a.mesh != b.mesh || a.timeOffset != b.timeOffset);
                    if (other || jump) times.push_back(L.times[k]);
                }
                add(lt, times);
            }
            if (L.type != 3) continue;
            for (const Frame& f : L.frames) {
                Time inner = clock_ >= 0 ? Time{} : lt;
                inner.offset += f.timeOffset;
                self(self, f.motion, inner, depth + 1);
            }
        }
    };
    motion(motion, base_, Time{}, 0);
    return out;
}

int EmoteModel::swapsPassed(const std::vector<std::vector<float>>& layers, float a, float b) {
    if (a > b) std::swap(a, b);
    int most = 0;
    for (const auto& at : layers) {
        // (A key counts from its time on, with the walk's margin.)
        const auto from = std::upper_bound(at.begin(), at.end(), a + 1e-4f), to = std::upper_bound(at.begin(), at.end(), b + 1e-4f);
        most = std::max(most, static_cast<int>(to - from));
    }
    return most;
}

bool EmoteModel::straysAtSwaps(const std::vector<float>& from, size_t k, float to, const std::vector<std::vector<float>>& layers,
                               float distance, std::array<Pose, 3>& poses) const {
    constexpr float kBeside = 1e-3f;
    const float low = std::min(from[k], to), high = std::max(from[k], to);
    std::vector<float> beside;
    for (const auto& at : layers) {
        for (float v : at) {
            for (float b : {v - kBeside, v + kBeside}) {
                if (b > low && b < high) beside.push_back(b);
            }
        }
    }
    std::sort(beside.begin(), beside.end());
    beside.erase(std::unique(beside.begin(), beside.end()), beside.end());
    if (beside.empty()) return false;
    auto& [a, b, c] = poses;
    std::vector<float> values = from;
    evaluate(values, 0, a);
    values[k] = to;
    evaluate(values, 0, b);
    // The same image in another pose (the poses' orders are alike: from the place the last one was at on).
    auto same = [](const Pose& pose, const Draw& d, size_t& hint) -> const Draw* {
        for (size_t n = 0; n < pose.draws.size(); ++n, ++hint) {
            if (hint >= pose.draws.size()) hint = 0;
            const Draw& o = pose.draws[hint];
            if (o.label == d.label && o.icon == d.icon) return &pose.draws[hint++];
        }
        return nullptr;
    };
    const float most = distance * distance;
    for (float v : beside) {
        values[k] = v;
        evaluate(values, 0, c);
        size_t inA = 0, inB = 0;
        for (const Draw& d : c.draws) {
            if (d.opacity < 0.03f) continue;
            const Draw *p = same(a, d, inA), *q = same(b, d, inB);
            if (!p || !q) continue;
            const float *ax = a.x(*p), *ay = a.y(*p), *bx = b.x(*q), *by = b.y(*q), *cx = c.x(d), *cy = c.y(d);
            for (int i = 0; i < kPoints; ++i) {
                const float dx = bx[i] - ax[i], dy = by[i] - ay[i], mx = cx[i] - ax[i], my = cy[i] - ay[i];
                const float len = dx * dx + dy * dy, t = len > 0 ? std::clamp((mx * dx + my * dy) / len, 0.0f, 1.0f) : 0.0f;
                const float ox = mx - t * dx, oy = my - t * dy;
                if (ox * ox + oy * oy > most) return true;
            }
        }
    }
    return false;
}

void EmoteModel::anchorPositions(const std::map<std::string, float>& vars,
                                 std::vector<std::optional<std::array<float, 2>>>& out) const {
    out.assign(anchors_.size(), std::nullopt);
    if (anchors_.empty()) return;
    std::vector<float> values;
    inputs(vars, values);
    Walk walk{*this, values.data(), nullptr, &out, {}};
    walk.motion<true>(base_, 0, {}, 0);
}

}  // namespace nyan::cs2

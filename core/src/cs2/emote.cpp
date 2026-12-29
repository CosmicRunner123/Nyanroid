#include "nyan/cs2/emote.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <unordered_map>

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
    std::unordered_map<std::string, int> icons, labels, params;
    std::unordered_map<std::string, int> motions;  // "<object>\n<motion>"
    std::vector<std::string> paramNames;           // in the order found

    static int intern(std::unordered_map<std::string, int>& ids, std::vector<std::string>& names, const std::string& s) {
        auto [it, added] = ids.try_emplace(s, static_cast<int>(names.size()));
        if (added) names.push_back(s);
        return it->second;
    }
};

std::optional<EmoteModel> EmoteModel::load(ByteSpan psz, uint32_t key) {
    auto psb = Psb::load(psz, key);
    if (!psb) return std::nullopt;
    const PsbValue& root = psb->root();
    EmoteModel m;
    Loader ld;
    m.meshes_.push_back(kIdentity);

    // The textures: source/<name>/texture (RGBA8 stored as BGRA) and their icons (sprite
    // rectangles), which image layers name as src <name>, icon <icon>. Version 3 models (Amakano 1)
    // split the parts over several sources (tex#000, tex#001); later ones have one, `tex`. They are
    // stacked into one atlas, each icon moved down by its texture's place in it.
    struct Source {
        const std::string* name;
        const PsbValue* icons;
        int w, h;
        ByteSpan px;
    };
    std::vector<Source> sources;
    constexpr int kGap = 2;  // clear rows between stacked textures, so filtering never mixes them
    if (const PsbValue* source = root.get("source"); source && source->type == PsbValue::Type::Object) {
        for (const auto& [name, src] : source->object) {
            const PsbValue& tex = src["texture"];
            if (tex.isNull()) continue;
            int w = static_cast<int>(tex.num("width")), h = static_cast<int>(tex.num("height"));
            int th = static_cast<int>(tex.num("truncated_height", h));
            ByteSpan px = psb->resource(static_cast<size_t>(tex["pixel"].i));
            if (tex["type"].str() != "RGBA8" || w <= 0 || th <= 0 || px.size() < static_cast<size_t>(w) * th * 4) continue;
            sources.push_back({&name, &src["icon"], w, th, px});
            m.texW_ = std::max(m.texW_, w);
            m.texH_ += th + (sources.size() > 1 ? kGap : 0);
        }
    }
    if (sources.empty()) return std::nullopt;
    m.rgba_.assign(static_cast<size_t>(m.texW_) * m.texH_ * 4, 0);
    int top = 0;
    for (const auto& s : sources) {
        for (int y = 0; y < s.h; ++y) {
            const uint8_t* from = s.px.data() + static_cast<size_t>(y) * s.w * 4;
            uint8_t* to = m.rgba_.data() + (static_cast<size_t>(top + y) * m.texW_) * 4;
            for (int x = 0; x < s.w; ++x) {
                to[x * 4] = from[x * 4 + 2], to[x * 4 + 1] = from[x * 4 + 1];
                to[x * 4 + 2] = from[x * 4], to[x * 4 + 3] = from[x * 4 + 3];
            }
        }
        for (const auto& [iname, ic] : s.icons->object) {
            ld.icons[*s.name + '/' + iname] = static_cast<int>(m.icons_.size());
            m.icons_.push_back(
                Icon{static_cast<float>(ic.num("left")), static_cast<float>(ic.num("top") + top), static_cast<float>(ic.num("width")),
                     static_cast<float>(ic.num("height")), static_cast<float>(ic.num("originX")), static_cast<float>(ic.num("originY"))});
        }
        top += s.h + kGap;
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
            for (const auto& pv : mv["parameter"].list) {
                mo.params.push_back({Loader::intern(ld.params, ld.paramNames, pv["id"].str()), static_cast<float>(pv.num("rangeBegin")),
                                     static_cast<float>(pv.num("rangeEnd")), static_cast<float>(pv.num("division"))});
            }
            m.addLayers(ld, mo, mv["layer"], mo.roots);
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
        m.layers[static_cast<size_t>(index)].children = std::move(children);
    }
}

const EmoteModel::Timeline* EmoteModel::timeline(const std::string& label) const {
    auto it = timelines_.find(label);
    return it == timelines_.end() ? nullptr : &it->second;
}

// A walk over the layers for one set of variables: the images of a pose (Anchors false), or only the
// anchor layers' places.
struct EmoteModel::Walk {
    const EmoteModel& model;
    const float* vars;
    Pose* pose = nullptr;
    std::vector<std::optional<std::array<float, 2>>>* found = nullptr;
    // The stencils in force (type-12 layers being walked), outermost first.
    std::vector<const Layer*> stencils;

    float paramTime(const Motion& m, int idx) const {
        if (idx < 0 || idx >= static_cast<int>(m.params.size())) return 0.0f;
        const Param& p = m.params[static_cast<size_t>(idx)];
        const float v = std::clamp(vars[p.var], std::min(p.begin, p.end), std::max(p.begin, p.end));
        return p.end != p.begin ? (v - p.begin) * p.division / (p.end - p.begin) : 0.0f;
    }

    template <bool Anchors>
    void motion(int index, float t, const Step* up, bool rigid, float z0, float opa0, int depth) {
        if (depth > 16 || index < 0) return;
        const Motion& m = model.motions_[static_cast<size_t>(index)];
        if (m.parameterize >= 0) t = paramTime(m, m.parameterize);
        if constexpr (Anchors) {
            layers<true>(m, m.roots, t, up, rigid, z0, opa0, nullptr, depth);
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
            layers<false>(m, m.roots, t, up, rigid, z0, opa0, ranks, depth);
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
    void layers(const Motion& m, const std::vector<int>& list, float t, const Step* parent, bool rigid, float zp, float op,
                const std::vector<int>* ranks, int depth) {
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
            if (cur->type == 3 && k < L.frames.size() && L.frames[k].content && L.times[k] > L.times[k - 1]) {
                const Frame& nxt = L.frames[k];
                const float at = (lt - L.times[k - 1]) / (L.times[k] - L.times[k - 1]);
                auto mix = [at](float a, float b) { return a + (b - a) * at; };
                if (cur->hasCoord || nxt.hasCoord) turns = true, x = mix(x, nxt.x), y = mix(y, nxt.y), fz = mix(fz, nxt.z);
                if (cur->hasAngle || nxt.hasAngle) turns = true, angle = mix(angle, nxt.angle);
                if (cur->hasOpa || nxt.hasOpa) fopa = mix(fopa, nxt.opa);
                if ((cur->mesh >= 0 || nxt.mesh >= 0) && cur->mesh != nxt.mesh) {
                    const float* a = model.meshes_[static_cast<size_t>(std::max(0, cur->mesh))].data();
                    const float* b = model.meshes_[static_cast<size_t>(std::max(0, nxt.mesh))].data();
                    for (int q = 0; q < 32; ++q) mixed[q] = a[q] + (b[q] - a[q]) * at;
                    mesh = mixed;
                }
            }
            const float opa = op * std::clamp(fopa / 255.0f, 0.0f, 1.0f);
            if (!Anchors && !(opa > 0)) continue;  // nothing under it shows either
            const float z = zp + fz;

            // Not taking the parents' bending (inheritMask without 0x2000000): the meshes above
            // only move this layer and what is under it (0x1003f530, +0x2c1).
            const Step* mine = parent;
            bool held = rigid;
            Step hold, own, bend;
            if (L.inheritMask >= 0 && (L.inheritMask & 0x2000000) == 0) {
                hold.kind = Step::Kind::Rigid, hold.up = mine;
                mine = &hold, held = true;
            }
            if (turns) {
                const float a = angle * 3.14159265f / 180.0f;
                const float c = a == 0 ? 1.0f : std::cos(a), s = a == 0 ? a : std::sin(a);
                own.a = c, own.b = -s, own.tx = x;
                own.c = s, own.d = c, own.ty = y;
                own.up = mine;
                mine = &own;
            }
            if constexpr (Anchors) {
                if (L.anchor >= 0 && !(*found)[static_cast<size_t>(L.anchor)]) {
                    // Its origin through its own and its parents' transforms.
                    float px = 0, py = 0;
                    emote::applySteps<float>(mine, held, &px, &py, 1);
                    (*found)[static_cast<size_t>(L.anchor)] = {px, py};
                }
                if (L.type == 3 && cur->motion >= 0) motion<true>(cur->motion, lt + cur->timeOffset, mine, held, z, opa, depth + 1);
            } else {
                const uint32_t from = static_cast<uint32_t>(pose->draws.size());
                if (L.type == 0 && cur->icon >= 0) {
                    Draw d;
                    d.icon = &model.icons_[static_cast<size_t>(cur->icon)];
                    d.opacity = opa;
                    d.z = z;
                    d.blend = cur->bm & 0xF;
                    d.label = L.label;
                    d.slot = from;
                    d.stencilAt = static_cast<uint32_t>(pose->stencils.size());
                    d.stencilCount = static_cast<uint32_t>(stencils.size());
                    for (const Layer* s : stencils) {
                        pose->stencils.push_back({s->stencilType & 3, 0, 0});
                        pose->maskLabels.push_back(&s->stencilMasks);  // evaluate() finds their images
                    }
                    const size_t at = static_cast<size_t>(from) * kStride;
                    if (pose->xs.size() < at + kStride) pose->xs.resize(at + kStride), pose->ys.resize(at + kStride);
                    emote::gridPoints(mesh, cur->rw, cur->rh, cur->rox, cur->roy, mine, held, &pose->xs[at], &pose->ys[at]);
                    pose->draws.push_back(d);
                } else if (L.type == 3 && cur->motion >= 0) {
                    motion<false>(cur->motion, lt + cur->timeOffset, mine, held, z, opa, depth + 1);
                }
                const uint32_t to = static_cast<uint32_t>(pose->draws.size());
                if (to > from) pose->items.push_back({ranks ? (*ranks)[static_cast<size_t>(li)] : -1, from, to});
            }

            if (L.children.empty()) continue;
            if (L.meshTransform && (L.meshSyncChildMask & 8) != 0 && mesh && cur->hasRect) {
                bend.kind = Step::Kind::Mesh;
                bend.w = cur->rw, bend.h = cur->rh, bend.ox = cur->rox, bend.oy = cur->roy;
                bend.mesh = mesh;
                bend.up = mine;
                mine = &bend;
            }
            // A stencil layer (type 12) masks what is under it (0x1004958b copies stencilType to
            // each draw's chain, 0x10049287 links it to the stencil above).
            const bool stencil = L.type == 12 && (L.stencilType & 3) != 0 && (L.stencilType & 4) != 0;
            if (stencil) stencils.push_back(&L);
            layers<Anchors>(m, L.children, t, mine, held, z, opa, ranks, depth);
            if (stencil) stencils.pop_back();
        }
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
    pose.draws.clear(), pose.stencils.clear(), pose.masks.clear(), pose.items.clear(), pose.maskLabels.clear();
    Walk walk{*this, pose.vars.data(), &pose, nullptr, {}};
    walk.motion<false>(base_, time, nullptr, false, 0, 1, 0);

    auto& draws = pose.draws;
    // Each stencilled image gets its masks' images (by layer label, as the pose has them), by slot.
    for (const auto& d : draws) {
        for (uint32_t k = d.stencilAt; k < d.stencilAt + d.stencilCount; ++k) {
            const std::vector<int>& labels = *pose.maskLabels[k];
            pose.stencils[k].maskAt = static_cast<uint32_t>(pose.masks.size());
            for (const auto& m : draws) {
                if (&m != &d && std::find(labels.begin(), labels.end(), m.label) != labels.end()) pose.masks.push_back(m.slot);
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
                    const bool other = both ? a.icon != b.icon || a.motion != b.motion || a.bm != b.bm : shows(a) != shows(b);
                    const bool jump = both && a.type != 3 && (a.x != b.x || a.y != b.y || a.z != b.z || a.angle != b.angle ||
                                                             a.opa != b.opa || a.mesh != b.mesh || a.timeOffset != b.timeOffset);
                    if (other || jump) times.push_back(L.times[k]);
                }
                add(lt, times);
            }
            if (L.type != 3) continue;
            for (const Frame& f : L.frames) {
                Time inner = lt;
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
    walk.motion<true>(base_, 0, nullptr, false, 0, 1, 0);
}

}  // namespace nyan::cs2

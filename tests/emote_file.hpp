#pragma once

// A made-up E-mote character for the tests: a small writer of the PSB format (read by nyan::cs2::Psb), a model
// of a few coloured squares made with it, and the profile files a scene's `mpl` line finds it through.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace testdata {

// A value of a PSB tree.
struct Psb {
    enum class Kind { Number, Text, List, Object, Resource } kind = Kind::Number;
    float number = 0;
    std::string text;
    std::vector<Psb> list;
    std::map<std::string, Psb> object;

    Psb(int v) : number(static_cast<float>(v)) {}
    Psb(double v) : number(static_cast<float>(v)) {}
    Psb(const char* s) : kind(Kind::Text), text(s) {}
    Psb(std::string s) : kind(Kind::Text), text(std::move(s)) {}
    Psb(std::vector<Psb> v) : kind(Kind::List), list(std::move(v)) {}
    Psb(std::map<std::string, Psb> v) : kind(Kind::Object), object(std::move(v)) {}
    static Psb resource(int index) {
        Psb v(index);
        v.kind = Kind::Resource;
        return v;
    }
};
using List = std::vector<Psb>;
using Object = std::map<std::string, Psb>;

inline void le32(std::string& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>(v >> (8 * i)));
}

// Four bytes for everything: the count and each entry.
inline std::string psbArray(const std::vector<uint32_t>& v) {
    std::string out(1, '\x10');
    le32(out, static_cast<uint32_t>(v.size()));
    out += '\x10';
    for (uint32_t x : v) le32(out, x);
    return out;
}

// A version 2 file (nothing encrypted) with its resources. `bare`: its own length left at 0, as the oldest files
// have it.
inline std::string psbFile(const Psb& root, const std::vector<std::string>& resources, bool bare = false) {
    std::map<std::string, uint32_t> names;
    std::vector<std::string> strings;
    auto collect = [&](auto& self, const Psb& v) -> void {
        for (const auto& x : v.list) self(self, x);
        for (const auto& [k, x] : v.object) names[k] = 0, self(self, x);
    };
    collect(collect, root);
    // The names' trie. A node's children sit at its offset plus their character, the end of a name at the offset
    // itself (character 0); each node gets 256 places of its own, the root the first.
    std::vector<uint32_t> offsets, nodes, ends;
    auto place = [&](uint32_t at) {
        if (offsets.size() <= at) offsets.resize(at + 1), nodes.resize(at + 1);
        return at;
    };
    uint32_t blocks = 0, index = 0;
    auto open = [&](uint32_t node) { offsets[place(node)] = 1 + 256 * blocks++; };
    open(0);
    std::map<std::string, uint32_t> prefixes{{"", 0}};
    for (auto& [name, number] : names) {
        uint32_t node = 0;
        for (size_t n = 1; n <= name.size(); ++n) {
            const auto [it, added] = prefixes.try_emplace(name.substr(0, n), 0);
            if (added) {
                it->second = place(offsets[node] + static_cast<uint8_t>(name[n - 1]));
                nodes[it->second] = node;
                open(it->second);
            }
            node = it->second;
        }
        const uint32_t end = place(offsets[node]);
        nodes[end] = node;
        ends.push_back(end);
        number = index++;
    }
    auto write = [&](auto& self, const Psb& v) -> std::string {
        std::string out;
        switch (v.kind) {
        case Psb::Kind::Number: {
            uint32_t bits;
            std::memcpy(&bits, &v.number, 4);
            out = '\x1E';
            le32(out, bits);
            break;
        }
        case Psb::Kind::Text:
            out = '\x18';
            le32(out, static_cast<uint32_t>(strings.size()));
            strings.push_back(v.text);
            break;
        case Psb::Kind::Resource:
            out = {'\x19', static_cast<char>(v.number)};
            break;
        case Psb::Kind::List:
        case Psb::Kind::Object: {
            std::vector<uint32_t> keys, at;
            std::string body;
            auto add = [&](const Psb& x) {
                at.push_back(static_cast<uint32_t>(body.size()));
                body += self(self, x);
            };
            for (const auto& x : v.list) add(x);
            for (const auto& [k, x] : v.object) keys.push_back(names[k]), add(x);
            out = v.kind == Psb::Kind::List ? "\x20" + psbArray(at) + body : "\x21" + psbArray(keys) + psbArray(at) + body;
            break;
        }
        }
        return out;
    };
    const std::string tree = write(write, root);
    std::vector<uint32_t> at;
    std::string text;
    for (const auto& s : strings) at.push_back(static_cast<uint32_t>(text.size())), text += s + '\0';
    const std::string nameTable = psbArray(offsets) + psbArray(nodes) + psbArray(ends);
    std::vector<uint32_t> places, sizes;
    std::string resource;
    for (const auto& one : resources) {
        places.push_back(static_cast<uint32_t>(resource.size())), sizes.push_back(static_cast<uint32_t>(one.size()));
        resource += one;
    }
    const std::string parts[] = {nameTable, psbArray(at), text, tree, psbArray(places), psbArray(sizes), resource};
    uint32_t start[8] = {56};
    for (int k = 0; k < 7; ++k) start[k + 1] = start[k] + static_cast<uint32_t>(parts[k].size());
    std::string out("PSB\0\2\0\0\0", 8);
    // Its own length; the names, strings, their text; the resource's place and length, itself; the tree.
    for (uint32_t v : {bare ? 0u : 56u, start[0], start[1], start[2], start[4], start[5], start[6], start[3], 0u, 0u, 0u, 0u}) le32(out, v);
    for (const auto& p : parts) out += p;
    return out;
}

// The model. Its variables and what they do:
//   turn -30..30   the whole of it (red) goes from 60 left to 60 right
//   eye 0..30      a square of another colour from 10 on, and another from 20 on
//   arm 0..3       held: another colour at 1, 2 and 3
//   sway -40..40   a square goes left and right (a host's spring sets it)
//   hair -40..40   the same, set by the model's own pendulum, which hangs from the body
//   lean -10..10   the body up and down
//   brow 0..10     a square of another colour from 6 on, and one that goes right until 6, then back: past where it ends
// Timelines: `idle` turns to and fro (a loop of 80 frames, `lean` set at once in the middle of it), `nod` leans once and
// raises the brow in two frames.
inline std::string emoteModel(int red) {
    // A texture of six 16 x 16 squares side by side.
    const int kColours[6][3] = {{red, 0, 0}, {0, 255, 0}, {0, 160, 80}, {0, 80, 160}, {0, 0, 255}, {200, 200, 0}};
    std::string pixels;
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 96; ++x) {
            const int* c = kColours[x / 16];
            pixels += {static_cast<char>(c[2]), static_cast<char>(c[1]), static_cast<char>(c[0]), '\xFF'};
        }
    }
    Object icons;
    for (int k = 0; k < 6; ++k) {
        icons.emplace("c" + std::to_string(k), Object{{"left", 16 * k}, {"top", 0}, {"width", 16}, {"height", 16}, {"originX", 8}, {"originY", 8}});
    }
    auto key = [](double time, int type, const char* icon, double x, double y) {
        Object content{{"coord", List{x, y, 0}}};
        if (icon) content.emplace("src", "tex"), content.emplace("icon", icon);
        return Psb(Object{{"time", time}, {"type", type}, {"content", content}});
    };
    auto layer = [](const char* label, int type, int parameter, List frames, List children = {}) {
        Object o{{"label", label}, {"type", type}, {"frameList", std::move(frames)}, {"children", std::move(children)}};
        if (parameter >= 0) o.emplace("parameterize", parameter);
        return Psb(std::move(o));
    };
    auto parameter = [](const char* id, double begin, double end) {
        return Psb(Object{{"id", id}, {"rangeBegin", begin}, {"rangeEnd", end}, {"division", end - begin}});
    };
    const Psb eye = layer("eye", 0, 1, {key(0, 2, "c1", -12, -30), key(10, 2, "c2", -12, -30), key(20, 2, "c3", -12, -30)});
    const Psb arm = layer("arm", 0, 2, {key(0, 2, "c1", 30, 10), key(1, 2, "c2", 30, 10), key(2, 2, "c3", 30, 10), key(3, 2, "c4", 30, 10)});
    const Psb sway = layer("sway", 0, 3, {key(0, 3, "c4", -40, 50), key(80, 2, "c4", 40, 50)});
    const Psb hair = layer("hair", 0, 4, {key(0, 3, "c5", -40, -60), key(80, 2, "c5", 40, -60)});
    const Psb brow = layer("brow", 0, 6, {key(0, 2, "c1", 0, -50), key(6, 2, "c2", 0, -50)});
    const Psb bent = layer("bent", 0, 6, {key(0, 3, "c4", 0, -70), key(6, 3, "c4", 30, -70), key(10, 2, "c4", 0, -70)});
    const Psb root = layer("root", 1, -1, {key(0, 2, nullptr, 0, -20)});
    const Psb lean = layer("lean", 1, 5, {key(0, 3, nullptr, 0, -10), key(20, 2, nullptr, 0, 10)}, {root, eye, arm, sway, hair, brow, bent});
    const Psb body = layer("body", 0, 0, {key(0, 3, "c0", -60, 0), key(60, 2, "c0", 60, 0)}, {lean});
    const Object motion{{"parameter", List{parameter("turn", -30, 30), parameter("eye", 0, 30), parameter("arm", 0, 3),
                                           parameter("sway", -40, 40), parameter("hair", -40, 40), parameter("lean", -10, 10), parameter("brow", 0, 10)}},
                        {"layer", List{body}}};
    auto at = [](double time, double value, double easing = 0) {
        return Psb(Object{{"time", time}, {"type", 2}, {"content", Object{{"value", value}, {"easing", easing}}}});
    };
    auto end = [](double time) { return Psb(Object{{"time", time}, {"type", 0}}); };
    auto track = [](const char* label, List keys) { return Psb(Object{{"label", label}, {"frameList", std::move(keys)}}); };
    const Object idle{{"label", "idle"}, {"loopBegin", 0}, {"loopEnd", 80}, {"lastTime", 80},
                      {"variableList", List{track("turn", {at(0, 24), at(40, -24, 1), end(80)}),
                                            track("lean", {at(0, 0), at(49, 8), at(50, 0), end(80)})}}};
    const Object nod{{"label", "nod"}, {"loopBegin", -1}, {"loopEnd", -1}, {"lastTime", 30},
                     {"variableList", List{track("lean", {at(0, 9), at(15, 0), end(30)}),
                                           track("brow", {at(0, 0), at(4, 10), at(7, 0), at(28, 0), end(30)})}}};
    const Object pend{{"baseLayer", "root"}, {"var_lr", "hair"}, {"var_lrm", "hairM"}, {"var_ud", "hairU"},
                      {"gravity", 1.2}, {"friction_x", 0.06}, {"friction_y", 0.06}, {"b_rate", 0.3}, {"v_bound", 0.5}, {"ud_eft", 1},
                      {"length", List{40, 40}}, {"scale_x", List{1, 1}}, {"scale_y", List{1, 1}}, {"bend_spd", 0}, {"bend_vol", 0},
                      {"param", Object{{"op", Object{{"x", 0}, {"y", 0}}},
                                       {"p", List{Object{{"x", 0}, {"y", 40}}, Object{{"x", 0}, {"y", 80}}}},
                                       {"pv", List{Object{{"x", 0}}, Object{{"x", 0}}}}}}};
    List variables;
    for (const char* v : {"turn", "eye", "arm", "sway", "hair", "lean", "brow"}) variables.push_back(Object{{"label", v}});
    return psbFile(Object{{"source", Object{{"tex", Object{{"icon", icons},
                                                          {"texture", Object{{"width", 96}, {"height", 16}, {"type", "RGBA8"},
                                                                             {"pixel", Psb::resource(0)}}}}}}},
                          {"object", Object{{"chara", Object{{"motion", Object{{"base", motion}}}}}}},
                          {"metadata", Object{{"base", Object{{"chara", "chara"}, {"motion", "base"}}},
                                              {"variableList", variables},
                                              {"timelineControl", List{idle, nod}},
                                              {"hairControl", List{pend}}}}},
                   {pixels});
}

// An older model: no metadata, its base motion ("one|base") named by the caller, a source per group of parts with
// its own texture, and another character ("two") in the same file. Its layers, each a 16 x 16 square unless said:
//   big      at 10, 20, twice as wide, turned over; under it `small` at 4, 0, which takes no zoom from it, and
//            `plain`, the same place, which takes all
//   ghost    unseen and 500 away, but passed over: `kept` under it is at 0, 40
//   eased    from 0 to 100 over `way` 0..10 along a curve that is a quarter of the way at the half
//   nod      turned from 350 degrees to 10 over `way` 0..10, and on to 190
//   window   a clip of 32 x 32 about 200, 0; `seen` under it
//   white    a mask, unseen itself; under `lid` (masked by it, and by nothing of another showing) `iris`
//   hole     a cut-out with `lash` under it
//   eyes     the motion with white, lid and iris shown twice, 300 apart
//   tail     a motion that runs by itself: 0 to 40 over 20 frames, and around
inline std::string oldEmoteModel(bool bare) {
    auto key = [](double time, int type, Object content) {
        return Psb(Object{{"time", time}, {"type", type}, {"content", std::move(content)}});
    };
    auto at = [](double x, double y, const char* src = nullptr, const char* icon = nullptr, Object more = {}) {
        more.emplace("coord", List{x, y, 0});
        if (src) more.emplace("src", src), more.emplace("icon", icon);
        return more;
    };
    auto layer = [](const char* label, int type, List frames, List children = {}, Object more = {}) {
        more.insert({{"label", label}, {"type", type}, {"frameList", std::move(frames)}, {"children", std::move(children)}});
        return Psb(std::move(more));
    };
    const Psb small = layer("small", 0, {key(0, 2, at(4, 0, "skin", "s"))}, {}, {{"inheritMask", 0x1fc & ~0x60}});
    const Psb plain = layer("plain", 0, {key(0, 2, at(4, 0, "skin", "s"))});
    const Psb big = layer("big", 0, {key(0, 2, at(10, 20, "skin", "s", {{"zx", 2}, {"fx", 1}}))}, {small, plain});
    const Psb kept = layer("kept", 0, {key(0, 2, at(0, 40, "skin", "s"))});
    const Psb ghost = layer("ghost", 0, {key(0, 2, at(500, 0, "skin", "s", {{"opa", 0}}))}, {kept}, {{"inheritMask", 0x1fc | 0x400000}});
    const Psb eased = layer("eased", 0, {key(0, 3, at(0, 0, "skin", "s", {{"ccc", 0}})), key(10, 2, at(100, 0, "skin", "s"))}, {}, {{"parameterize", 0}});
    const Psb nod = layer("nod", 0, {key(0, 3, at(0, 0, "skin", "s", {{"angle", 350}})), key(10, 3, at(0, 0, "skin", "s", {{"angle", 10}})),
                                     key(20, 2, at(0, 0, "skin", "s", {{"angle", 190}}))}, {}, {{"parameterize", 0}});
    const Psb seen = layer("seen", 0, {key(0, 2, at(10, 0, "skin", "s"))});
    const Psb window = layer("window", 7, {key(0, 2, at(200, 0))}, {seen});
    const Psb lash = layer("lash", 0, {key(0, 2, at(0, 0, "skin", "s"))});
    const Psb hole = layer("hole", 0, {key(0, 2, at(0, 90, "grey", "s"))}, {lash}, {{"stencilType", 2}});
    const Psb white = layer("white", 0, {key(0, 2, at(0, 0, "mask", "s", {{"opa", 0}}))});
    const Psb iris = layer("iris", 0, {key(0, 2, at(2, 0, "skin", "s"))});
    const Psb lid = layer("lid", 12, {key(0, 2, at(0, 0))}, {iris}, {{"stencilType", 5}, {"stencilCompositeMaskLayerList", List{"white"}}});
    const Psb left = layer("left", 3, {key(0, 2, at(-150, 0, "one", "eye"))}), right = layer("right", 3, {key(0, 2, at(150, 0, "one", "eye"))});
    const Psb tail = layer("tail", 3, {key(0, 2, at(0, -90, "one", "wag"))});
    const Psb tip = layer("tip", 0, {key(0, 3, at(0, 0, "skin", "s")), key(20, 2, at(40, 0, "skin", "s"))});
    const Psb other = layer("other", 0, {key(0, 2, at(0, 0, "coat", "s"))});
    const Psb way = Object{{"id", "way"}, {"rangeBegin", 0}, {"rangeEnd", 20}, {"division", 20}};
    auto source = [](int resource, const char* type, int size) {
        const Object icon{{"left", 0}, {"top", 0}, {"width", 16}, {"height", 16}, {"originX", 8}, {"originY", 8}};
        return Psb(Object{{"icon", Object{{"s", icon}}},
                          {"texture", Object{{"width", size}, {"height", size}, {"type", type}, {"pixel", Psb::resource(resource)}}}});
    };
    std::string skin, grey;
    for (int k = 0; k < 16 * 16; ++k) skin += "\x10\x20\x30\xFF", grey += "\x50\x60";
    return psbFile(Object{{"source", Object{{"skin", source(0, "RGBA8", 16)}, {"grey", source(1, "A8L8", 16)}, {"mask", source(2, "A8", 16)},
                                            {"coat", source(3, "A8", 64)}}},
                          {"easing", List{List{Object{{"x", List{0, 0.5, 1}}, {"y", List{0, 0.25, 1}}, {"p", List{0, 0, 0}}}}}},
                          {"object",
                           Object{{"one", Object{{"motion", Object{{"base", Object{{"parameter", List{way}},
                                                                                  {"layer", List{big, ghost, eased, nod, window, hole, left, right, tail}}}},
                                                                   {"eye", Object{{"layer", List{white, lid}}}},
                                                                   {"wag", Object{{"lastTime", 20}, {"loopTime", 0}, {"layer", List{tip}}}}}}}},
                                  {"two", Object{{"motion", Object{{"base", Object{{"layer", List{other}}}}}}}}}}},
                   {skin, grey, std::string(16 * 16, '\x70'), std::string(64 * 64, '\x7F')}, bare);
}

// Stands for the emotedriver.dll beside them (a key, as it holds one): without it a spec has the motion
// between the body and the first argument.
inline std::string emoteLibrary() { return std::string("\0" "1234567\0", 9); }

// The files a game keeps it in: `mpl <bank> who,<a or b>,<eye>,<arm>,<face>`, a and b two models. Eye 0 blinks
// slowly from where it rests, eye 1 in two frames and from elsewhere; another arm comes at once, another face over
// 12 frames; `m2body <n>` nothing. A bank's moves and the face push `sway`.
inline std::vector<std::pair<std::string, std::string>> emoteFiles() {
    return {{"one.psz", emoteModel(255)},
            {"two.psz", emoteModel(180)},
            {"m2view.cnf", "#profile\nwho who.pfl\n#fade\n14\n"},
            {"who.pfl", "#charaname\na x one\nb x two\n#motname\na 0 idle who.dif\nb 0 idle who.dif\n"},
            {"who.dif", "#include\nwho.inc\n#position\n0 0\n#scale\n1\n"},
            {"who.inc",
             "#defval\nlean 0\n#dif\n1 eye\n2 arm\n3 face\n"
             "#pattern\n%1 0\neye 0\n%1 1\neye 5\n%2 0\narm 0\n%2 2\narm 2\n%3 0\nturn 0\n%3 1\nturn 5\n"
             "#chain\n1 fix 0\n2 fix 0\n3 linear 12\n"
             "#blink\n1 0 0 25 10 20 21\n1 1 0 29 2 24 25\n"
             "#material\nsway 1 0.25 0.2 0.8 60 0 30 0\n#inertia_lr\nsway\n#inertia_dif\nturn sway 0.5 30\nlean sway 1 30\n"}};
}

}  // namespace testdata

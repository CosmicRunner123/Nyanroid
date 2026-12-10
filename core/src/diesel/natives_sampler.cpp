// SQSampler1D: a curve sampled in time, read from a file (slow_damage_en.exe only: its own
// registration callback 0x401ad0 registers the class at 0x409b20; constructor 0x40a2c0, object 0xc4
// bytes, vtable 0x5fbd7c). A task object made with a name, holding a vector of (time, value) float
// pairs at +0xb8 .. +0xc0. The game reads its lip-sync curves with it.

#include <algorithm>
#include <cstring>

#include "natives.hpp"

namespace nyan::diesel {

namespace {

struct Sampler1DObject final : NativeObject, FrameTask {
    ScriptHost::Impl* host;
    std::vector<std::pair<float, float>> samples;  // +0xb8: (time, value)

    Sampler1DObject(ScriptHost::Impl* h, std::string n) : host(h) {
        taskName = std::move(n);
        created = h->clock.milliTime;
        host->addTask(this);
    }
    ~Sampler1DObject() override { host->removeTask(this); }
    // The task update (vtable slot 14) is the task object base's (0x4711d0): nothing of its own.
    void update(ScriptHost::Impl&) override {}
};

NativeObject* make(HSQUIRRELVM v) { return new Sampler1DObject(&host(v), argString(v, 2)); }

#define SAMPLER_SELF                                   \
    Sampler1DObject* o = self<Sampler1DObject>(v);     \
    if (!o) return sq_throwerror(v, "SQSampler1D: not an instance");

// load(file): int (0x409cd0). The file opened through Mware's file manager (0x45ed90); its first four
// bytes must be "VEC1" (else -1, the samples left as they were); then the vector is resized to
// (size - 4) >> 3 pairs and read whole, as float32 (time, value) pairs (0). A file that does not
// open reads no magic: -1.
SQInteger load(HSQUIRRELVM v) {
    SAMPLER_SELF
    auto& h = host(v);
    std::string path = argString(v, 2);
    auto data = h.readAnyFile(path);
    if (!data) h.note(h.missing, path);
    if (!data || data->size() < 4 || std::memcmp(data->data(), "VEC1", 4) != 0) {
        sq_pushinteger(v, -1);
        return 1;
    }
    size_t n = (data->size() - 4) >> 3;
    o->samples.assign(n, {0.0f, 0.0f});
    for (size_t i = 0; i < n; ++i) {
        std::memcpy(&o->samples[i].first, data->data() + 4 + i * 8, 4);
        std::memcpy(&o->samples[i].second, data->data() + 8 + i * 8, 4);
    }
    sq_pushinteger(v, 0);
    return 1;
}

// get(time: float): float (0x409df0): the value of the first sample whose time is not below `time`
// (std::lower_bound over the times, 0x40aca0), 0 past the last.
SQInteger get(HSQUIRRELVM v) {
    SAMPLER_SELF
    float t = argFloat(v, 2);
    auto it = std::lower_bound(o->samples.begin(), o->samples.end(), t,
                               [](const std::pair<float, float>& s, float x) { return s.first < x; });
    sq_pushfloat(v, it == o->samples.end() ? 0.0f : it->second);
    return 1;
}

}  // namespace

ClassNatives sampler1DNatives() {
    ClassNatives c;
    c.make = make;
    c.methods = {{"load", load}, {"get", get}};
    return c;
}

}  // namespace nyan::diesel

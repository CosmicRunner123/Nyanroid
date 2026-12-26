#pragma once

// Two crowds of small pictures that drift over the scene, a far one and a near one (class task::cParticle, LUNARiA.exe vtable
// 0x14049f148, object 0x141783ee0, code from 0x140368730): one of the scenario's pictures. Its operand says how they drift.

#include <array>
#include <memory>

#include "nyan/luca/context.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/siglus_draw.hpp"
#include "nyan/luca/siglus_particle.hpp"
#include "nyan/luca/tasks/image_linked.hpp"

namespace nyan::luca {

class Particle : public ImageLinkedTask {
public:
    explicit Particle(Engine& engine);  // 0x140020450

    void init() override;                             // 11: 0x140368770
    void main() override;                             // 12: 0x140368830
    void draw(DrawStep step) override;                // 18: 0x140355b00
    void listFiles(FileList& files) override;         // 31: 0x1403687b0
    void startFromScript(ScriptVm& script) override;  // 38: 0x1403687e0. After the place: i8 mode

    static constexpr int kPictures = 128;
    // The two crowds of a mode.
    struct Crowd {
        int first, count;  // of the pictures
        int picture;
        bool ownScales;                 // false: it stays as the mode before left it (exe)
        bool gathersBelow;              // Course::gatherY is the screen's height, else 0
        SiglusParticle::Course course;  // without gatherY
        int turnFrom, turnTo;
        int spread;
        SiglusParticle::State state;
        int brightFrom, brightTo;
        int strength;
    };
    // By mode - 1. 1: they rise, each once; 2: a little slower, and again and again; 3: other ones fall, each once. Another number:
    // nothing to be seen, but the task stays open.
    static const std::array<std::array<Crowd, 2>, 3> kModes;

private:
    ImageList list_;                              // +0xe20
    std::array<Image*, kPictures> pictures_{};    // +0x1078
    std::array<SiglusParticle, 2> crowds_;        // +0x1478, +0x15e8
    SiglusDraw timeline_;                         // +0x1758
    std::unique_ptr<TaskValue> mode_;             // +0x17b0
};

}  // namespace nyan::luca

#pragma once

#include <memory>
#include <mutex>
#include <vector>

#include "nyan/luca/thumbnail.hpp"

namespace nyan::luca {

class GameFiles;

// The saves' pictures, decoded before they are shown (class cPngCache, Kanon.exe vtable 0x140494140; the save page has the
// only one, 0x141111d60). Its page has many of them at once: threads decode them while it opens, and the texture store
// takes from here what is there and decodes the rest itself.
//
// decode() may be called from any thread. A picture that is damaged or no PNG is just not there, and the next one who asks
// tries again.
class PngCache {
public:
    explicit PngCache(const GameFiles& files) : files_(files) {}

    // Has room for `count` pictures from `first` on; empty again. The save page: 202 from 64798 on (Kanon.exe 0x1401c5d80).
    void open(int first, int count);
    // Slot 4, Kanon.exe 0x140287780.
    void close();
    // Reads and decodes a picture unless it is there. False if this can't have it: closed, another id, no such file, no PNG.
    // Kanon.exe 0x140286f00, CARTAGRA.exe 0x1402ea000, LUNARiA.exe 0x140276a70, AIR.exe 0x1402877a0.
    bool decode(int id);
    // What the texture store asks when it makes a picture (in Kanon.exe 0x14029d050); nullptr if it has to decode it itself. The
    // cache has it no longer then: a save that is written while the page is open has another picture afterwards.
    std::shared_ptr<const ThumbnailImage> take(int id);

private:
    // Where the picture belongs; nullptr if it doesn't. Only under the lock.
    std::shared_ptr<const ThumbnailImage>* entry(int id);

    const GameFiles& files_;
    std::mutex lock_;
    int first_ = 0;                                                // +0x3c
    std::vector<std::shared_ptr<const ThumbnailImage>> entries_;  // +0x30, +0x38
    int opening_ = 0;  // counts open(): a picture that was decoded for an earlier one isn't kept
};

}  // namespace nyan::luca

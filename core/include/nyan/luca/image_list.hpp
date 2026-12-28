// A list of pictures that are drawn in the order of their priorities (the exe's cImageList): what the script puts on the
// screen, and what a task shows in a window of its own. private/docs/luca-trace/screen.md, section 16.
#pragma once

#include <cstdint>
#include <deque>
#include <list>
#include <memory>
#include <string_view>
#include <vector>

#include "nyan/luca/image.hpp"

namespace nyan::luca {

class FiberTask;
class ImageList;

// Something a list draws (class cImageList::stNode): a picture, a layer's plain colour, a task, or what a class made from
// this one does.
class DrawNode {
public:
    DrawNode() = default;
    virtual ~DrawNode();
    DrawNode(const DrawNode&) = delete;
    DrawNode& operator=(const DrawNode&) = delete;

    // Once a frame, before anything is drawn: slot 1, Kanon.exe 0x14013a230.
    virtual void prepare();
    // Slot 2, Kanon.exe 0x14013a270. oldPicture: ImageList::oldPicture.
    virtual void draw(bool oldPicture, int alpha);

    Image* image() const { return image_; }
    Layer* layer() const { return layer_; }

    // What is drawn, if it is a task: it is asked for its place in the order as a picture is (task +0xc56 to +0xc58).
    Task* task = nullptr;  // +0x38
    // Where it is drawn: the smallest first. Kept from the last time it was shown (exe).
    int64_t key = 0;       // +0x28

private:
    friend class ImageList;
    template <class T> friend class PicturePointer;

    std::unique_ptr<Image> owned_;    // the list made it
    Image* image_ = nullptr;          // +0x10; +0x08 only for those that are no ImageRef
    Layer* layer_ = nullptr;          // +0x18
    std::shared_ptr<Image*> alive_;   // for PicturePointer
};

// A pointer to a picture of a list that turns empty when the list lets go of it (classes pImage, pImageRef, pImageCore).
template <class T = Image>
class PicturePointer {
public:
    PicturePointer() = default;
    // From ImageList::track().
    explicit PicturePointer(std::shared_ptr<Image*> alive) : alive_(std::move(alive)) {}

    T* get() const { return alive_ && *alive_ ? static_cast<T*>(*alive_) : nullptr; }
    T* operator->() const { return get(); }
    T& operator*() const { return *get(); }
    explicit operator bool() const { return get() != nullptr; }
    void reset() { alive_.reset(); }

private:
    std::shared_ptr<Image*> alive_;
};

// Not ported, since nothing comes of it: +0xc8, the store that a new picture's six textures belong to (here there is one for all,
// texture_store.hpp); +0xe8, -1 from the constructor on; CARTAGRA.exe 0x140196290, "something moves", which only its end roll asks, a
// task that exe never registers (tasks/air_end_roll.hpp).
class ImageList : public ObjectLink {
public:
    explicit ImageList(Services& services);  // Kanon.exe 0x1400257c0
    ~ImageList() override;                   // 0x14013a410

    // What the pictures it makes start with.
    int smooth = -1;             // +0xc4: Image::smooth; negative: as a picture has it by itself
    int followsSkipping = -1;    // +0xec: Image::followsSkipping, alike
    // Off: its pictures are not updated by the frame; its owner does it.
    bool updates = true;         // +0xd2
    // It belongs to the scenario's old picture, the one that is being wiped away: tasks draw themselves as they were then.
    bool oldPicture = false;     // +0x251
    // The screen shakes with a QUAKE of its own (+0x23c); its owner says so, restless() asks.
    bool quakes = false;

    // ---- pictures. A list that makes one belongs to the running task from then on, unless noAutoLink.

    // A picture of its own that shows this file; nullptr if there is no such picture. While its file is being loaded, the
    // running task waits, frame by frame. Kanon.exe 0x14013b0f0, CARTAGRA.exe 0x140196b60.
    Image* open(int id);
    // By name, as the picture archives have it. Kanon.exe 0x14013b5f0, 0x14013b7b0.
    Image* open(std::string_view name);
    // One that shows nothing yet. Kanon.exe 0x14013bc50.
    Image& add();
    // One that shows another image's picture, which has to live as long. Kanon.exe 0x14013c130; without one yet 0x14013c380.
    ImageRef& add(const Image& other);
    ImageRef& addRef();
    // A picture of somebody else, a task, something else that draws. In Kanon.exe 0x140354110 (the screen); 0x14013b080.
    void link(Image& image);
    DrawNode& add(std::unique_ptr<DrawNode> node);
    // Drops this picture and forgets it. Kanon.exe 0x14013c880.
    void remove(Image& image);
    // For who keeps a picture of the list longer than the list may keep it.
    template <class T>
    PicturePointer<T> track(T& image) const {
        return PicturePointer<T>(token(image));
    }

    // Asks for its files later: loadNext() opens one of these at each call and says so, false when there is none left. While
    // the file is being loaded, the running task waits. Kanon.exe 0x14013bf00 (the option page's pictures).
    void loadLater(Image& image) { later_.push_back(&image); }
    bool loadNext();

    // ---- layers

    static constexpr int kLayers = 32;
    // Makes the 32 layers; each has a node of its own, for its colour. Pictures are put into the first one. nullptr if it has
    // some already (exe). Kanon.exe 0x14013c5d0.
    Layer* makeLayers();
    // The layers of another list instead, for the pictures there are and those to come: they move with it. LITBUS_WIN32.exe 0x4618e0.
    void shareLayersOf(const ImageList& other);
    Layer* layers() const { return layers_; }
    int layerCount() const { return layerCount_; }

    // ---- a frame

    // Takes over what was asked for: the layers first. DRAW. Kanon.exe 0x14013c9c0.
    void apply();
    void prepareDraw() override;  // slot 3, Kanon.exe 0x14013a510
    // Draws everything, the smallest key first. Kanon.exe 0x14013a590, CARTAGRA.exe 0x140195c00.
    void draw();
    // Lets every picture go, and the layers. Slot 4, Kanon.exe 0x14013a2a0.
    void unlink() override;
    void pause() override;   // slot 5, 0x14013a370
    void resume() override;  // slot 6, 0x14013a3c0
    // The films in its pictures stand still until they are shown again. Kanon.exe 0x14013ca40, CARTAGRA.exe 0x140198a40, LUNARiA.exe
    // 0x140137560, AIR.exe 0x14013c8c0.
    void holdMovies() const;

    // ---- questions

    // The files of all pictures that are asked for are there. Once a frame; after a true it starts from the beginning.
    // Kanon.exe 0x14013caf0, CARTAGRA.exe 0x140198af0. (The exe also makes textures of them, for part of a frame's time.)
    bool filesReady();
    // filesReady() has begun to wait and not found everything yet (+0x228 == 1): the screen goes on asking then, even where it
    // would not begin to (Kanon.exe 0x1401e7340).
    bool waitsForFiles() const { return waits_; }
    // The next DRAW changes a picture: one is asked for, or one that is shown goes back to its start. Kanon.exe 0x14013a9a0.
    bool pictureAsked() const;
    // Something in it moves, may move or cannot be drawn from what was drawn before. Kanon.exe 0x14013aa20, CARTAGRA.exe
    // 0x140196510.
    bool restless() const;

    size_t size() const { return nodes_.size(); }  // +0x40
    const std::list<std::unique_ptr<DrawNode>>& nodes() const { return nodes_; }

private:
    struct LayerArray;

    void autoLink();
    DrawNode& makeNode();
    void belong(Image& image);
    void openWaiting(Image& image, int id);
    // Gives the node its key; false: it is not drawn in this frame.
    bool place(DrawNode& node, int number, bool& sorted) const;
    void clearNodes();
    std::shared_ptr<Image*> token(Image& image) const;

    Services& services_;
    std::list<std::unique_ptr<DrawNode>> nodes_;  // +0x30
    std::unique_ptr<LayerArray> ownLayers_;
    Layer* layers_ = nullptr;                     // +0xd8
    int layerCount_ = 0;                          // +0xe4
    bool autoLinked_ = false;                     // +0x29
    std::deque<Image*> later_;                    // +0xf0

    std::vector<int> waiting_;                    // +0x180: the pictures filesReady() waits for
    bool waits_ = false;                          // +0x228
    double askedAt_ = -1.0;                       // +0x230: FrameClock::now()
};

}  // namespace nyan::luca

// See image_list.hpp. Kanon.exe 0x14013a100 to 0x14013cfe0, CARTAGRA.exe 0x140195910 to 0x1401990b0.
#include "nyan/luca/image_list.hpp"

#include <algorithm>
#include <new>

#include "nyan/common/error.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/own_pictures.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/texture_store.hpp"

namespace nyan::luca {

// ---- What is drawn --------------------------------------------------------------------------------------------------

DrawNode::~DrawNode() {
    if (alive_) *alive_ = nullptr;
}

void DrawNode::prepare() {
    if (image_ && image_->stateNow() != -1) image_->prepareDraw();
}

void DrawNode::draw(bool /*oldPicture*/, int alpha) {
    if (image_) image_->draw(alpha);
    else if (layer_) layer_->drawFill();
}

// ---- The list -------------------------------------------------------------------------------------------------------

// Pictures count from the first layer on, so they have to lie in one piece, and a layer cannot be moved.
struct ImageList::LayerArray {
    explicit LayerArray(Services& services) : data(std::allocator<Layer>().allocate(kLayers)) {
        for (; made < kLayers; ++made) new (data + made) Layer(services);
    }
    ~LayerArray() {
        while (made > 0) data[--made].~Layer();
        std::allocator<Layer>().deallocate(data, kLayers);
    }
    LayerArray(const LayerArray&) = delete;
    LayerArray& operator=(const LayerArray&) = delete;

    Layer* data;
    int made = 0;
};

ImageList::ImageList(Services& services) : services_(services) {}

ImageList::~ImageList() {
    for (const auto& node : nodes_)
        if (node->owned_) node->owned_->drop();
    clearNodes();
}

void ImageList::clearNodes() {
    nodes_.clear();
    later_.clear();
    waiting_.clear();
    waits_ = false;
}

void ImageList::autoLink() {
    if (autoLinked_ || noAutoLink || !services_.tasks || !services_.tasks->current()) return;
    services_.tasks->link(*this);
    autoLinked_ = true;
}

DrawNode& ImageList::makeNode() { return *nodes_.emplace_back(std::make_unique<DrawNode>()); }

DrawNode& ImageList::add(std::unique_ptr<DrawNode> node) { return *nodes_.emplace_back(std::move(node)); }

std::shared_ptr<Image*> ImageList::token(Image& image) const {
    for (const auto& node : nodes_) {
        if (node->image_ != &image) continue;
        if (!node->alive_) node->alive_ = std::make_shared<Image*>(&image);
        return node->alive_;
    }
    fail("Luca: this picture is not in the list");
}

// What a list does with every picture of its own.
void ImageList::shareLayersOf(const ImageList& other) {
    layers_ = other.layers_;
    layerCount_ = other.layerCount_;
    for (const std::unique_ptr<DrawNode>& node : nodes_) {
        if (!node->image()) continue;
        node->image()->layers = layers_;
        node->image()->layerCount = static_cast<int16_t>(layerCount_);
    }
}

void ImageList::belong(Image& image) {
    image.fromList = true;
    image.layers = layers_;
    image.layerCount = static_cast<int16_t>(layerCount_);
    if (layers_) image.layerIndex = 0;
    if (followsSkipping >= 0) image.followsSkipping = followsSkipping != 0;
    if (smooth >= 0) {
        image.smooth = static_cast<int8_t>(smooth);
        image.params.linear = smooth != 0;
    }
}

Image& ImageList::add() {
    autoLink();
    DrawNode& node = makeNode();
    node.owned_ = std::make_unique<Image>(services_);
    node.image_ = node.owned_.get();
    Image& image = *node.image_;
    image.init();
    image.asked.init = false;
    belong(image);
    return image;
}

ImageRef& ImageList::addRef() {
    autoLink();
    DrawNode& node = makeNode();
    auto made = std::make_unique<ImageRef>(services_);
    ImageRef& image = *made;
    node.owned_ = std::move(made);
    node.image_ = &image;
    belong(image);
    return image;
}

ImageRef& ImageList::add(const Image& other) {
    ImageRef& image = addRef();
    // The other one stays as it is, but this one asks it for its files.
    image.refer(const_cast<Image&>(other));
    belong(image);
    return image;
}

void ImageList::link(Image& image) {
    autoLink();
    makeNode().image_ = &image;
    image.fromList = true;
    image.layers = layers_;
    image.layerCount = static_cast<int16_t>(layerCount_);
}

void ImageList::remove(Image& image) {
    for (auto it = nodes_.begin(); it != nodes_.end(); ++it) {
        if ((*it)->image_ != &image) continue;
        image.drop();
        image.layers = nullptr;
        image.layerCount = 0;
        std::erase(later_, &image);
        nodes_.erase(it);
        return;
    }
}

// Until its files are there, the running task gives the frame back again and again. A list that belongs to no task does not
// wait: its picture stays asked for.
void ImageList::openWaiting(Image& image, int id) {
    if (image.open(id)) return;
    while (services_.files && services_.files->has(FileKind::Images, id) && services_.loader) {
        if (services_.loader->pictureLoaded(id) || !autoLinked_) return;  // there, but it cannot be opened
        services_.loader->requestPicture(id);
        if (Fiber::running()) Fiber::yield();
        else services_.loader->finish();
        if (image.open(id)) return;
    }
}

Image* ImageList::open(int id) {
    const bool file = services_.files && services_.files->has(FileKind::Images, id);
    if (!file && !(services_.canvas && services_.canvas->solid(id))) return nullptr;
    Image& image = add();
    openWaiting(image, id);
    // The exe says this last: the first picture may have changed it.
    if (smooth >= 0) {
        image.smooth = static_cast<int8_t>(smooth);
        image.params.linear = smooth != 0;
    }
    return &image;
}

Image* ImageList::open(std::string_view name) {
    const std::optional<int> id = services_.files ? services_.files->find(FileKind::Images, name) : std::nullopt;
    return id && *id >= 0 ? open(*id) : nullptr;
}

bool ImageList::loadNext() {
    if (later_.empty()) return false;
    Image& image = *later_.front();
    openWaiting(image, image.asked.picture);
    image.asked.picture = 0;
    if (!later_.empty() && later_.front() == &image) later_.pop_front();
    return true;
}

Layer* ImageList::makeLayers() {
    if (layers_) return nullptr;
    autoLink();
    ownLayers_ = std::make_unique<LayerArray>(services_);
    layers_ = ownLayers_->data;
    layerCount_ = kLayers;
    for (int i = 0; i < layerCount_; ++i) makeNode().layer_ = &layers_[i];
    for (const auto& node : nodes_) {
        if (!node->image_) continue;
        node->image_->layers = layers_;
        node->image_->layerCount = static_cast<int16_t>(layerCount_);
        node->image_->layerIndex = 0;
    }
    return layers_;
}

// ---- A frame --------------------------------------------------------------------------------------------------------

void ImageList::apply() {
    for (int i = 0; i < layerCount_; ++i) layers_[i].apply();
    for (const auto& node : nodes_)
        if (node->image_) node->image_->apply();
}

void ImageList::prepareDraw() {
    if (!updates) return;
    for (const auto& node : nodes_)
        if (node->layer_) node->layer_->prepare();
    for (const auto& node : nodes_) node->prepare();
}

bool ImageList::place(DrawNode& node, int number, bool& sorted) const {
    const ImageWorld& world = ImageWorld::of(services_);
    const auto hidden = [&](const Layer& layer) { return (layer.hiddenWithCg && world.lookingAtCg) || !layer.visible; };
    // Before each other goes, from the most important on: the layer's or group's number, a byte, the priority, the place in
    // the list.
    const auto key = [&](uint64_t high, uint8_t second, int16_t order) {
        const uint64_t k = ((high << 8 | second) << 28) | static_cast<uint64_t>(order + 0x8000) << 12;
        if (k != 0) sorted = true;
        return static_cast<int64_t>(k | static_cast<uint64_t>(number));
    };
    if (world.rules.early) {
        // LITBUS_WIN32.exe 0x460540: 256 buckets, a layer's number or a byte of the picture's or node's own; in a bucket the order of
        // the list, and after its pictures the layers' colours.
        sorted = true;
        uint64_t bucket = 0;
        bool colour = false;
        if (const Image* image = node.image_) {
            bucket = image->above;
            if (image->layers && image->layerIndex >= 0) {
                if (hidden(image->layers[image->layerIndex])) return false;
                if (layers_ && layers_[image->layerIndex].order >= 0) bucket = static_cast<uint64_t>(layers_[image->layerIndex].order);
            }
        } else if (const Layer* layer = node.layer_) {
            if (hidden(*layer)) return false;
            bucket = static_cast<uint64_t>(std::max(static_cast<int>(layer->order), 0));
            colour = true;
        } else if (const Task* task = node.task) {
            bucket = task->pictureGroup;
        }
        node.key = static_cast<int64_t>(bucket << 36 | (colour ? uint64_t{1} << 32 : 0) | static_cast<uint64_t>(number));
        return true;
    }
    if (Image* image = node.image_) {
        // What shows nothing yet goes along with the key it had.
        if (image->stateNow() == -1 || !image->visible) return true;
        if (image->alpha.state == Fader<int>::Rising && image->alpha.delay != 0.0f) return true;
        uint64_t high = image->group;
        if (image->layers && image->layerIndex >= 0) {
            if (hidden(image->layers[image->layerIndex])) return false;
            if (layers_ && layers_[image->layerIndex].order >= 0) high = static_cast<uint64_t>(layers_[image->layerIndex].order);
        }
        node.key = key(high, image->above, image->order);
        return true;
    }
    if (const Layer* layer = node.layer_) {
        if (hidden(*layer) || layer->order < 0 || layer->fill == 0) return false;
        // In front of all pictures with this number.
        node.key = static_cast<int64_t>(static_cast<uint64_t>(layer->order) << 36 | uint64_t{0xffffff000} | static_cast<uint64_t>(number));
        sorted = true;
        return true;
    }
    if (const Task* task = node.task) {
        if (!task->startedWithParents()) return false;
        node.key = key(task->pictureLayer, task->pictureGroup, task->pictureOrder);
        return true;
    }
    node.key = 0x8000000 | number;
    return true;
}

void ImageList::draw() {
    if (nodes_.empty()) return;
    if (ImageWorld::of(services_).prepareAgain)
        for (const auto& node : nodes_)
            if (node->layer_) node->layer_->prepare();
    std::vector<DrawNode*> drawn;
    drawn.reserve(nodes_.size());
    bool sorted = false;
    for (const auto& node : nodes_)
        if (place(*node, static_cast<int>(drawn.size()), sorted)) drawn.push_back(node.get());
    if (sorted) std::stable_sort(drawn.begin(), drawn.end(), [](const DrawNode* a, const DrawNode* b) { return a->key < b->key; });
    for (DrawNode* node : drawn) node->draw(oldPicture, 0xff);
    if (services_.canvas) services_.canvas->clipRectAgain(0, 0, 0, 0);
}

void ImageList::unlink() {
    for (const auto& node : nodes_)
        if (node->image_) node->image_->drop();
    // Pictures of others don't keep the way to layers that are gone.
    for (const auto& node : nodes_) {
        if (!node->image_ || node->owned_ || node->image_->layers != layers_) continue;
        node->image_->layers = nullptr;
        node->image_->layerCount = 0;
    }
    clearNodes();
    ownLayers_.reset();
    layers_ = nullptr;
    layerCount_ = 0;
    if (autoLinked_) removeFromList();
    autoLinked_ = false;
}

void ImageList::holdMovies() const {
    for (const auto& node : nodes_)
        if (node->image_ && node->image_->texture) node->image_->texture->holdMovie();
}

void ImageList::pause() {
    for (const auto& node : nodes_)
        if (node->image_) node->image_->pause();
}

void ImageList::resume() {
    for (const auto& node : nodes_)
        if (node->image_) node->image_->resume();
}

// ---- Questions ------------------------------------------------------------------------------------------------------

bool ImageList::filesReady() {
    // LITBUS_WIN32.exe 0x461e40, 0x461f80 begin anew each time and answer each time, also twice in a frame: a task that shows its picture
    // again and again while the player skips would else never see it stand.
    const bool early = ImageWorld::of(services_).rules.early;
    if (!waits_ || early) {
        waiting_.clear();
        for (const auto& node : nodes_)
            if (node->image_ && !dynamic_cast<ImageRef*>(node->image_) && node->image_->asked.picture != 0) {
                const int id = node->image_->asked.picture;
                const OwnPictures* own = services_.images ? services_.images->ownPictures : nullptr;
                if (!own || !own->has(id)) waiting_.push_back(id);
                else for (const int file : own->files(id)) waiting_.push_back(file);  // LITBUS_WIN32.exe 0x461f80
            }
        waits_ = true;
    }
    const double now = services_.motion.now;
    if (askedAt_ == now && !early) return false;
    askedAt_ = now;
    if (services_.loader) {
        bool all = true;
        for (const int id : waiting_) {
            if (services_.loader->pictureLoaded(id)) continue;
            services_.loader->requestPicture(id);
            all = false;
        }
        if (!all) return false;
    }
    waits_ = false;
    return true;
}

bool ImageList::pictureAsked() const {
    return std::any_of(nodes_.begin(), nodes_.end(), [](const auto& node) {
        const Image* image = node->image_;
        return image && (image->asked.picture != 0 || (image->stateNow() != -1 && image->asked.init));
    });
}

namespace {

bool turning(const ImageLayer& object) {
    return std::any_of(object.turn.begin(), object.turn.end(),
                       [](const Turn& t) { return t.frames != 0.0f || (t.swings > 0 && !t.keep); });
}

bool scaling(const Zoom& scale) { return scale.frames != 0.0f || scale.quake != 0.0f || scale.breath != 0.0f; }

bool circling(const std::array<Arc, 2>& arcs) {
    return std::any_of(arcs.begin(), arcs.end(), [](const Arc& a) { return a.frames != 0 || a.forEver; });
}

bool startsAgain(const MotionRules& rules, int kind) {
    return rules.moveKinds == MotionRules::MoveKinds::Decimal ? kind > 19 : (kind & 0x80) != 0;
}

bool moves(const Move& move) { return move.elapsed > 0.0f || move.frames != 0 || move.kind != 0; }

// Only the moves of slot 0 count, and what is asked for only if it never ends.
bool restlessLayer(const Layer& layer, const MotionRules& rules) {
    if (moves(layer.move[0])) return true;
    if (layer.askedMove[0].frames > 0.0f || startsAgain(rules, layer.askedMove[0].kind)) return true;
    if (circling(layer.arc) || layer.wave.state != 0 || scaling(layer.scale) || layer.shaking()) return true;
    return layer.shakeList.active || layer.hasCustom() || turning(layer);
}

bool restlessPicture(const Image& image, const MotionRules& rules) {
    const bool has = image.stateNow() != -1;
    for (size_t i = 0; i < 4; ++i) {
        if (moves(image.move[i]) || image.askedMove[i].frames > 0.0f) return true;
        if (rules.moveKinds == MotionRules::MoveKinds::Decimal && image.askedMove[i].kind > -1) return true;
    }
    if (has && circling(image.arc)) return true;
    if (image.pages.count != 0 || image.alpha.busy()) return true;
    if (image.frames.count != 0 || image.raster.on || image.wave.state != 0 || scaling(image.scale)) return true;
    if (has && image.shaking()) return true;
    if (image.shakeList.active || image.path.state != SplinePath::Off) return true;
    if (has && image.visible)
        for (const Place& place : image.place)
            if (place.x.busy() || place.y.busy()) return true;
    if (image.hasCustom() || turning(image) || image.list.again) return true;
    if (image.languages > 1 || image.curve != 0 || image.hasToneTable) return true;
    if (!has || !image.texture) return false;
    // A movie; or the picture behind it is one: that of a picture with parts.
    if (image.texture->moving()) return true;
    const std::less<const TextureRef*> before;
    return image.extras && !before(image.texture, image.extras) && before(image.texture + 1, image.extras + image.textures.size()) &&
           image.texture[1].moving();
}

// LITBUS_WIN32.exe 0x460c60: neither turns nor the places of slots count, and of a picture its first move alone.
bool restlessEarly(const Image& image, const MotionRules& rules) {
    const bool has = image.stateNow() != -1;
    if (moves(image.move[0]) || image.askedMove[0].frames > 0.0f || startsAgain(rules, image.askedMove[0].kind)) return true;
    if (has && circling(image.arc)) return true;
    if (image.pages.count != 0 || image.alpha.busy() || image.frames.count != 0) return true;
    if (image.raster.on || image.wave.state != 0 || scaling(image.scale)) return true;
    return (has && image.shaking()) || image.shakeList.active || image.path.state != SplinePath::Off;
}

bool restlessEarly(const Layer& layer, const MotionRules& rules) {
    return moves(layer.move[0]) || layer.askedMove[0].frames > 0.0f || startsAgain(rules, layer.askedMove[0].kind) ||
           circling(layer.arc) || layer.wave.state != 0 || scaling(layer.scale) || layer.shaking() || layer.shakeList.active;
}

}  // namespace

bool ImageList::restless() const {
    const MotionRules& rules = services_.motionRules;
    if (ImageWorld::of(services_).rules.early)
        return std::any_of(layers_, layers_ + layerCount_, [&](const Layer& layer) { return quakes || restlessEarly(layer, rules); }) ||
               std::any_of(nodes_.begin(), nodes_.end(),
                           [&](const auto& node) { return node->image_ && restlessEarly(*node->image_, rules); });
    for (int i = 0; i < layerCount_; ++i)
        if (restlessLayer(layers_[i], rules)) return true;
    if (layerCount_ > 0 && quakes) return true;
    return std::any_of(nodes_.begin(), nodes_.end(),
                       [&](const auto& node) { return node->image_ && restlessPicture(*node->image_, rules); });
}

}  // namespace nyan::luca

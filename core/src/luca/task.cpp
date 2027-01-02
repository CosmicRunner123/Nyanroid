#include "nyan/luca/task.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <utility>

#include "nyan/common/error.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/frame_clock.hpp"

namespace nyan::luca {

namespace {

// CreateFiber's size for a task (Kanon.exe 0x14015dd30, CARTAGRA.exe 0x1401bae50).
constexpr size_t kTaskStack = 0x20000;

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 0x20) : c; }

bool sameName(std::string_view a, std::string_view b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return lower(x) == lower(y); });
}

// Makes a task the current one for as long as a call lasts.
class Current {
public:
    Current(TaskList& tasks, FiberTask* task) : tasks_(tasks), saved_(tasks.current()) { tasks_.setCurrent(task); }
    ~Current() { tasks_.setCurrent(saved_); }
    Current(const Current&) = delete;
    Current& operator=(const Current&) = delete;

private:
    TaskList& tasks_;
    FiberTask* saved_;
};

FiberTask* after(FiberTask* task) { return static_cast<FiberTask*>(task->next()); }

}  // namespace

// ---- ObjectLink

ObjectLink::~ObjectLink() { removeFromList(); }

void ObjectLink::unlink() { removeFromList(); }

void ObjectLink::removeFromList() {
    if (list_ && linked_) {
        if (previous_) {
            previous_->next_ = next_;
        } else if (list_->first == this) {
            list_->first = next_;
        }
        if (next_) {
            next_->previous_ = previous_;
        } else if (list_->last == this) {
            list_->last = previous_;
        }
        previous_ = next_ = nullptr;
        linked_ = false;
    }
}

// ---- FileList

void FileList::complete(FileLoader& loader) {
    std::vector<Entry> all;
    for (const Entry& e : entries_)
        for (const int file : loader.filesOf(e.kind, e.id)) all.push_back({e.kind, file});
    entries_ = std::move(all);
}

void FileList::request(FileLoader& loader) {
    if (entries_.empty()) return;
    for (const Entry& e : entries_) loader.request(e.kind, e.id);
    asked_ = true;
    waiting_ = true;
}

bool FileList::wait(FileLoader& loader) {
    if (!asked_ || !waiting_) return waiting_;
    waiting_ = false;
    for (const Entry& e : entries_) {
        loader.request(e.kind, e.id);
        if (!loader.loaded(e.kind, e.id)) waiting_ = true;
    }
    if (!waiting_) {
        for (const Entry& e : entries_) loader.keep(e.kind, e.id);
    }
    checked_ = true;
    return waiting_;
}

bool FileList::requestOnly(FileLoader& loader) const {
    bool all = true;
    for (const Entry& e : entries_)
        for (const int file : loader.filesOf(e.kind, e.id)) all &= loader.request(e.kind, file);
    return all;
}

bool FileList::allLoaded(FileLoader& loader) const {
    for (const Entry& e : entries_)
        for (const int file : loader.filesOf(e.kind, e.id))
            if (!loader.loaded(e.kind, file)) return false;
    return true;
}

void FileList::clear(FileLoader& loader) {
    // As in the exe: they are let go once somebody has waited for them, even if that has not come to an end.
    if (checked_ && !entries_.empty()) {
        for (const Entry& e : entries_) loader.release(e.kind, e.id);
        asked_ = false;
    }
    entries_.clear();
    checked_ = false;
}

// ---- FiberTask

FiberTask::FiberTask(TaskList& tasks) : FiberTask(tasks, Kind::Fiber) {}

FiberTask::FiberTask(TaskList& tasks, Kind kind) : tasks_(tasks), kind_(kind) {
    list_ = &tasks.run_;
    width = tasks.screenWidth_;
    height = tasks.screenHeight_;
}

FiberTask::~FiberTask() {
    fiber_.destroy();
    for (List* list : {&parts, &lastingParts, &savedParts}) {
        while (ObjectLink* part = list->first) {
            part->removeFromList();
            part->list_ = nullptr;
        }
    }
    tasks_.forget(*this);
}

// Kanon.exe 0x1400c8d10, CARTAGRA.exe 0x14011f340.
void FiberTask::body() {
    while (!tasks_.running_) {
        if (bootState_ == 2) init();
        bootState_ = 1;
        Fiber::yield();
    }
    FileLoader& loader = tasks_.host_.files();
    for (;;) {
        // Only its own parent is asked here, not that one's.
        while (state_ == State::Started && (!parent_ || parent_->state_ == State::Started)) {
            if (asksOnce) {
                if (!files.allLoaded(loader)) {
                    files.requestOnly(loader);
                    Fiber::yield();
                    continue;
                }
            } else if (files.wait(loader)) {
                Fiber::yield();
                continue;
            }
            mainEntered_ = true;
            waitedOnce = false;
            main();
            afterMain();
            break;
        }
        state_ = State::Closed;
        close();
        Fiber::yield();
    }
}

// Kanon.exe 0x1400c55d0.
void FiberTask::close() {
    resetBase();
    resetFields();
    while (parts.first) {
        ObjectLink* part = parts.first;
        part->unlink();
        if (parts.first == part) fail("A part of the task " + name_ + " doesn't leave it");
    }
    for (const auto& call : closeCalls) call();
    files.clear(tasks_.host_.files());
    tasks_.settleParents();
    for (size_t i = 0; i < offsetsX.size(); ++i) {
        if (offsetsX[i]) offsetsX[i]->reset();
        if (offsetsY[i]) offsetsY[i]->reset();
    }
    if (drawnX) drawnX->reset();
    if (drawnY) drawnY->reset();
    paused_ = false;
    shownBeforeLoad = false;
}

bool FiberTask::startedWithParents() const {
    for (const FiberTask* t = this;; t = t->parent_) {
        if (t->state_ != State::Started) return false;
        if (!t->parent_ || t->ignoresParent) return true;
    }
}

bool FiberTask::ready() const {
    if (mainEntered_) return true;
    return (files.empty() || files.allLoaded(tasks_.host_.files())) && files.settled();
}

bool FiberTask::hasFocus() const {
    for (const FiberTask* t = this; t; t = t->parent_) {
        if (t->takesInput) return tasks_.active_ == t;
    }
    return false;
}

float FiberTask::x() const {
    float sum = 0.0f;
    for (Glide* offset : offsetsX) sum += offset ? offset->value() : 0.0f;
    return parent_ ? sum + parent_->x() : sum;
}

float FiberTask::y() const { return y(tasks_.host_.drawsIntoRender()); }

float FiberTask::y(bool firstOnly) const {
    if (fixedY) return 0.0f;
    float sum = 0.0f;
    for (Glide* offset : offsetsY) {
        sum += offset ? offset->value() : 0.0f;
        if (firstOnly) break;
    }
    return parent_ ? sum + parent_->y(firstOnly) : sum;
}

void FiberTask::pause() {
    if (!startedWithParents()) return;
    paused_ = true;
    for (ObjectLink* part = parts.first; part; part = part->next()) part->pause();
    for (FiberTask* child : children_) {
        if (child->kind_ == Kind::Fiber) child->pause();
    }
}

void FiberTask::resume() {
    if (!startedWithParents() || !paused_) return;
    paused_ = false;
    for (ObjectLink* part = parts.first; part; part = part->next()) part->resume();
    for (FiberTask* child : children_) {
        if (child->kind_ == Kind::Fiber) child->resume();
    }
}

void FiberTask::startWithMode(int mode) {
    mode_ = mode;
    start();
}

void FiberTask::start() {
    if (state_ != State::Closed) return;
    endAsked_ = false;
    state_ = State::Started;
    {
        const Current now(tasks_, this);
        mainEntered_ = false;
        width = ownWidth ? ownWidth : tasks_.screenWidth_;
        height = ownHeight ? ownHeight : tasks_.screenHeight_;
        onStart();
        listFiles(files);
        FileLoader& loader = tasks_.host_.files();
        files.complete(loader);
        if (asksOnce) {
            files.requestOnly(loader);
        } else {
            files.request(loader);
        }
        if (kind_ == Kind::Task) tasks_.settleParents();
    }
    tasks_.findActive();
}

void FiberTask::restart() {
    if (state_ == State::Closed) {
        start();
        return;
    }
    fiber_.create(stackSize, [this] { body(); });
}

void FiberTask::end() {
    if (state_ != State::Started) return;
    if (Fiber::running() == &fiber_) {
        endAsked_ = true;
        return;
    }
    {
        const Current now(tasks_, this);
        onEnd();
        visible = wasVisible = true;
        close();
    }
    fiber_.remake();
    state_ = State::Closed;
    endAsked_ = false;
    paused_ = false;
}

void FiberTask::endAndYield() {
    end();
    Fiber::yield();
}

void FiberTask::runNested() {
    if (state_ != State::Started) return;
    tasks_.current_ = this;
    fiber_.run();
    tasks_.current_ = nullptr;
    if (endAsked_) end();
}

void FiberTask::queueFiles() {
    FileList list;
    listFiles(list);
    list.complete(tasks_.host_.files());
    for (const FileList::Entry& e : list.entries()) tasks_.host_.files().queue(e.kind, e.id);
}

void FiberTask::requestFiles() {
    FileList list;
    listFiles(list);
    list.complete(tasks_.host_.files());
    list.requestOnly(tasks_.host_.files());
}

void FiberTask::releaseFiles() {
    FileList list;
    listFiles(list);
    list.complete(tasks_.host_.files());
    for (const FileList::Entry& e : list.entries()) tasks_.host_.files().release(e.kind, e.id);
}

bool FiberTask::filesLoaded() {
    FileList list;
    listFiles(list);
    list.complete(tasks_.host_.files());
    return list.allLoaded(tasks_.host_.files());
}

// ---- Task

Task::Task(TaskList& tasks) : FiberTask(tasks, Kind::Task) { stackSize = kTaskStack; }

void Task::start() {
    if (leaveWithPicture == 0) {
        if (!visible && tasks().host().scenarioHidden()) {
            showWithPicture = 1;
        } else {
            visible = true;
        }
        wasVisible = true;
    }
    if (!startedWithParents()) {
        FiberTask::start();
        phase_ = usesPhases ? Phase::Open : Phase::Run;
        step = holdsScript = 0;
    }
    startedInScript = true;
    if (startedWithParents() && drawsInPicture && !hasPictureDrawer) {
        tasks().host().makePictureDrawer(*this);
        hasPictureDrawer = true;
    }
}

void Task::main() {
    if (!usesPhases) return;
    runPhases();
    while (phase_ != Phase::None) {
        Fiber::yield();
        runPhases();
    }
}

void Task::runPhases() {
    usesPhases = true;
    stepPhases();
}

// Kanon.exe 0x14015deb0, CARTAGRA.exe 0x1401bafe0.
void Task::stepPhases() {
    const Current now(tasks(), this);
    straightOn_ = false;
    if (phase_ == Phase::Open) {
        if (onOpen()) return;
        phase_ = Phase::Run;
        if (!straightOn_) return;
    }
    if (phase_ == Phase::Run) {
        if (onContinue()) return;
        phase_ = Phase::Close;
        if (!straightOn_) return;
    }
    if (phase_ == Phase::Close) {
        if (onClose()) return;
        phase_ = Phase::None;
    }
}

void Task::draw(DrawStep step) {
    if (step == DrawStep::InPicture) drawInPicture();
}

void Task::resetBase() {
    if (!tasks().rebuilding()) startedInScript = false;
    afterWipe = 0;
    phase_ = Phase::None;
    step = holdsScript = 0;
    visible = wasVisible = true;
}

void Task::startFromScript(ScriptVm&) { start(); }

void Task::scriptCommand(ScriptVm&) { queueFiles(); }

bool Task::scriptMayGoOn() const {
    if (!startedWithParents()) return true;
    return (usesPhases || phase_ == Phase::Run) && scriptWaits && ready();
}

// ---- TaskList: making tasks

TaskRules taskRulesFor(LucaGame game) {
    switch (game) {
        case LucaGame::KousaiToshi:  // 0x14019a440, 0x14019a9a0, 0x1400fced0
        case LucaGame::SnowGlobe:    // 0x140167be0, 0x140168150, 0x1400ccf00
        case LucaGame::Cartagra: return TaskRules::cartagra();
        case LucaGame::SummerPocketsRB: return TaskRules::summerPockets();
        case LucaGame::Air: return TaskRules::air();
        case LucaGame::Harmonia:  // 0x14015aca0, 0x14015b260, 0x1400c4350
        case LucaGame::Lunaria: return TaskRules::lunaria();
        case LucaGame::Loopers: return TaskRules::loopers();
        case LucaGame::LittleBusters: return TaskRules::littleBusters();
        case LucaGame::Kanon:
        case LucaGame::Unknown: break;
    }
    return TaskRules::kanon();
}

TaskList::TaskList(TaskHost& host, int screenWidth, int screenHeight, TaskRules rules)
    : host_(host), rules_(rules), screenWidth_(screenWidth), screenHeight_(screenHeight) {
    forgetAnswers();
}

void TaskList::link(ObjectLink& object) {
    if (object.linked_ || object.noAutoLink) return;
    if (!object.list_) {
        if (!current_) return;
        object.list_ = running_ ? &current_->parts : &current_->lastingParts;
    }
    ObjectLink::List& list = *object.list_;
    for (const ObjectLink* o = list.first; o; o = o->next_) {
        if (o == &object) return;
    }
    object.previous_ = list.last;
    object.next_ = nullptr;
    if (list.last) list.last->next_ = &object;
    if (!list.first) list.first = &object;
    list.last = &object;
    object.linked_ = true;
}

void TaskList::link(ObjectLink& object, ObjectLink::List& list) {
    if (object.linked_) object.removeFromList();
    object.list_ = &list;
    link(object);
}

void TaskList::insert(ObjectLink& object, ObjectLink* before) {
    if (!before || !object.list_->first) {
        link(object);
    } else {
        object.previous_ = before->previous_;
        object.next_ = before;
        before->previous_ = &object;
        if (object.previous_) {
            object.previous_->next_ = &object;
        } else {
            object.list_->first = &object;
        }
    }
    object.linked_ = true;
}

void TaskList::registerTask(FiberTask& task, std::string_view name) {
    everything_.push_back(&task);
    if (current_) {
        current_->children_.push_back(&task);
    } else {
        link(task);
    }
    if (task.id_ != 0) {
        task.ignoresParent = true;
        return;
    }
    if (task.kind_ == FiberTask::Kind::Task || !current_) {
        task.id_ = ++idCounter_ * 0x10000;
        task.name_ = name;
    } else {
        if (++current_->childCounter_ > 0x10000) current_->childCounter_ = 1;
        task.id_ = current_->id_ | current_->childCounter_;
        task.name_ = current_->name_ + "::";
        if (name.empty()) {
            char number[16];
            std::snprintf(number, sizeof(number), "%03d", current_->childCounter_);
            task.name_ += number;
        } else {
            task.name_ += name;
        }
    }
    FiberTask* made = &task;
    task.fiber_.create(task.stackSize, [made] { made->body(); });
    task.state_ = FiberTask::State::Closed;
    task.parent_ = current_;
}

void TaskList::add(Task& task, std::string_view name) {
    tasks_.push_back(&task);
    registerTask(task, name);
    task.number_ = numberCounter_++;
}

void TaskList::addGameTask(Task& task, std::string_view name) {
    task.drawsInPicture = true;  // Kanon.exe 0x1402f62f0, CARTAGRA.exe 0x140358d90, LUNARiA.exe 0x1402e29a0, AIR.exe 0x1402f50b0
    gameTasks_.push_back(&task);
    registerTask(task, name);
    // Written in line behind each registration: Kanon.exe 0x1402f62f0, CARTAGRA.exe 0x140358d90 (+0xd30), LUNARiA.exe
    // 0x1402e29a0, AIR.exe 0x1402f50b0.
    task.drawsInPicture = true;
}

void TaskList::numberGameTasks(ByteSpan names) {
    for (Task* task : gameTasks_) {
        tasks_.push_back(task);
        task->number_ = numberCounter_++;
    }
    scriptTasks_.clear();
    if (names.empty()) return;
    for (size_t pos = 0; pos < names.size();) {
        size_t end = pos;
        while (end < names.size() && names[end] != 0) ++end;
        const std::string_view wanted(reinterpret_cast<const char*>(names.data()) + pos, end - pos);
        pos = end + 1;
        const size_t bracket = wanted.find('[');
        if (bracket == std::string_view::npos) {
            const auto found = std::find_if(gameTasks_.begin(), gameTasks_.end(),
                                            [&](const Task* task) { return sameName(task->name(), wanted); });
            scriptTasks_.push_back(found == gameTasks_.end() ? nullptr : *found);
            continue;
        }
        // "Name[n]": the task of this name whose own number is n.
        int index = 0;
        const char* digits = wanted.data() + bracket + 1;
        std::from_chars(digits, wanted.data() + wanted.size(), index);
        bool found = false;
        for (Task* task : gameTasks_) {
            const std::string_view own = std::string_view(task->name()).substr(0, task->name().find('['));
            if (sameName(own, wanted.substr(0, bracket)) && task->arrayIndex == index) {
                scriptTasks_.push_back(task);
                found = true;
            } else if (found) {
                break;
            }
        }
        if (!found) scriptTasks_.push_back(nullptr);
    }
    // Those the file doesn't name come behind the others.
    std::vector<Task*> rest;
    for (Task* task : gameTasks_) {
        if (std::find(scriptTasks_.begin(), scriptTasks_.end(), task) == scriptTasks_.end()) rest.push_back(task);
    }
    scriptTasks_.insert(scriptTasks_.end(), rest.begin(), rest.end());
}

Task* TaskList::byScriptNumber(int number) const {
    return number >= 1 && static_cast<size_t>(number) <= scriptTasks_.size() ? scriptTasks_[number - 1] : nullptr;
}

// The exe's tasks live as long as the program.
void TaskList::forget(FiberTask& task) {
    const auto isIt = [&](const FiberTask* other) { return other == &task; };
    std::erase_if(everything_, isIt);
    std::erase_if(tasks_, isIt);
    std::erase_if(gameTasks_, isIt);
    std::replace_if(scriptTasks_.begin(), scriptTasks_.end(), isIt, nullptr);
    for (FiberTask* other : everything_) {
        std::erase(other->children_, &task);
        if (other->parent_ == &task) other->parent_ = nullptr;
    }
    for (FiberTask** pointer : {&current_, &active_, &booting_}) {
        if (*pointer == &task) *pointer = nullptr;
    }
}

void TaskList::stop() {
    for (auto task = everything_.rbegin(); task != everything_.rend(); ++task) {
        current_ = *task;
        (*task)->fiber_.destroy();
    }
    current_ = nullptr;
}

// ---- TaskList: the run order

bool TaskList::bootStep() {
    if (!running_) {
        if (!booting_) booting_ = first();
        while (booting_) {
            FiberTask& task = *booting_;
            if (task.orderMark_ == 0) {
                task.bootState_ = 2;
                current_ = &task;
                task.width = task.ownWidth ? task.ownWidth : screenWidth_;
                task.height = task.ownHeight ? task.ownHeight : screenHeight_;
                task.fiber_.run();
                if (task.bootState_ == 2) return true;
                task.orderMark_ = 1;
                placeChildren(task);
            }
            booting_ = after(booting_);
        }
        running_ = true;
        for (FiberTask* task = first(); task; task = after(task)) {
            current_ = task;
            task->afterAllInits();
        }
    }
    current_ = nullptr;
    return false;
}

// Children are placed in front of the task that followed their parent, so they run right behind it. While the engine
// runs, a task that two parents share goes to the first open one, and moves behind a later one that takes the input
// (an open menu pulls it behind itself).
void TaskList::placeChildren(FiberTask& parent) {
    ObjectLink* const before = parent.next_;
    for (FiberTask* child : parent.children_) {
        if (!running_) {
            child->parent_ = &parent;
            if (!child->linked_) insert(*child, before);
            continue;
        }
        const bool open = parent.startedWithParents() && !parent.paused_;
        if (child->orderMark_ == 0) {
            if (&parent != run_.first) {
                if (open) {
                    child->orderMark_ = 1;
                    child->parent_ = &parent;
                } else {
                    child->parent_ = nullptr;
                }
            }
            if (!child->linked_) insert(*child, before);
        } else if (open && parent.takesInput) {
            child->parent_ = &parent;
            child->removeFromList();
            insert(*child, before);
        }
    }
}

void TaskList::sort() {
    if (!running_) return;
    ownKeys_ = 0;
    ObjectLink* const app = run_.first;
    for (ObjectLink* o = app; o;) {
        ObjectLink* const next = o->next_;
        o->previous_ = o->next_ = nullptr;
        o->linked_ = false;
        o->orderMark_ = 0;
        o->messageMark_ = o->parentMark_ = false;
        o = next;
    }
    run_ = {};
    if (app) link(*app);
    for (current_ = first(); current_; current_ = after(current_)) {
        if (current_->state_ != FiberTask::State::Started || current_->orderMark_ >= 2) continue;
        current_->orderMark_ = 2;
        placeChildren(*current_);
        // `active_` is still the last frame's.
        if (!current_->takesInput || active_ == current_) ownKeys_ |= current_->ownKeys;
    }
    findActive();
}

// Kanon.exe 0x1400c5b00.
void TaskList::settleChildren(FiberTask& parent) {
    for (FiberTask* child : parent.children_) {
        const bool open = &parent != run_.first && parent.startedWithParents() && !parent.paused_;
        if (!child->parentMark_) {
            if (open) {
                child->parentMark_ = true;
                child->parent_ = &parent;
            } else if (&parent != run_.first) {
                child->parent_ = nullptr;
            }
            settleChildren(*child);
        } else if (open && parent.takesInput) {
            child->parent_ = &parent;
        }
    }
}

void TaskList::settleParents() {
    if (!running_) return;
    if (run_.first) {
        for (ObjectLink* o = run_.first; o; o = o->next_) o->parentMark_ = false;
        link(*run_.first);
        for (FiberTask* task = first(); task; task = after(task)) settleChildren(*task);
    }
    findActive();
}

void TaskList::findActive() {
    const auto takes = [](const FiberTask& task) {
        return task.startedWithParents() && task.takesInput && !task.paused_;
    };
    active_ = nullptr;
    auto* task = static_cast<FiberTask*>(run_.last);
    while (task && !takes(*task)) task = static_cast<FiberTask*>(task->previous_);
    if (!task) return;
    active_ = task;
    if (!rules_.childTakesInput) return;
    for (FiberTask* child : task->children_) {
        if (takes(*child)) active_ = child;
    }
}

// ---- TaskList: the passes of a frame

template <typename F>
void TaskList::overParts(FiberTask& task, F call) {
    for (const ObjectLink::List* list : {&task.lastingParts, &task.parts}) {
        for (ObjectLink* part = list->first; part;) {
            ObjectLink* const next = part->next_;  // a part may leave during the call
            call(*part);
            part = next;
        }
    }
}

void TaskList::frameStart() {
    for (FiberTask* task : everything_) {
        current_ = task;
        task->frameStart();
    }
    for (FiberTask* task : everything_) {
        current_ = task;
        task->frameStartSecond();
    }
}

void TaskList::beforeFibers() {
    for (FiberTask* task = first(); task; task = after(task)) {
        if (task->state_ != FiberTask::State::Started) continue;
        current_ = task;
        overParts(*task, [](ObjectLink& part) { part.beforeFibers(); });
        for (const auto& call : task->beforeFibersCalls) call();
        task->beforeFibers();
    }
}

void TaskList::runFibers() {
    bool held = false;
    for (FiberTask* task = first(); task; task = after(task)) {
        if (task->state_ != FiberTask::State::Started) continue;
        current_ = task;
        task->fiber_.run();
        current_ = nullptr;
        if (task->endAsked_) task->end();
        current_ = task;
        overParts(*task, [](ObjectLink& part) { part.afterOwnerFiber(); });
        if (task->holdsLoader) held = true;
    }
    current_ = nullptr;
    loaderHeld_ = held;
}

void TaskList::afterFibers() {
    for (FiberTask* task = first(); task; task = after(task)) {
        if (task->state_ != FiberTask::State::Started) continue;
        current_ = task;
        for (const auto& call : task->afterFibersCalls) call();
        task->afterFibers();
    }
    for (FiberTask* task : everything_) {
        current_ = task;
        task->afterFibersAll();
    }
    current_ = nullptr;
}

void TaskList::prepareDraw() {
    const auto shown = [](const FiberTask& task) {
        return task.state_ == FiberTask::State::Started && task.ready() && !task.paused_ &&
               (task.visible || task.wasVisible);
    };
    for (FiberTask* task = first(); task; task = after(task)) {
        // Kanon.exe 0x1400c5f30, CARTAGRA.exe 0x14011fba0.
        if (!shown(*task)) continue;
        const Current now(*this, task);
        overParts(*task, [](ObjectLink& part) { part.prepareDraw(); });
        for (const auto& call : task->prepareDrawCalls) call();
        task->prepareDraw();
    }
    for (FiberTask* task = first(); task; task = after(task)) {
        if (!shown(*task)) continue;
        current_ = task;
        task->renderTextures();
    }
    current_ = nullptr;
}

void TaskList::afterCapture() {
    for (FiberTask* task = first(); task; task = after(task)) {
        if (task->state_ != FiberTask::State::Started || !task->ready() || task->paused_) continue;
        current_ = task;
        task->afterCapture();
    }
    current_ = nullptr;
}

void TaskList::draw(DrawStep step) {
    for (FiberTask* task = first(); task; task = after(task)) {
        if (task->state_ != FiberTask::State::Started) continue;
        if (step == DrawStep::Window && !task->drawsOverBars()) continue;
        if (!task->ready() || !task->visible) continue;
        const Current now(*this, task);
        host_.resetDrawState();
        if (step == task->capturedStep) {
            host_.drawCaptured(*task);
        } else if ((task->capturedStep != DrawStep::Covered || step > DrawStep::Covered) && !task->paused_) {
            task->draw(step);
        }
    }
}

void TaskList::afterScene() {
    for (FiberTask* task = first(); task; task = after(task)) {
        if (task->state_ != FiberTask::State::Started) continue;
        current_ = task;
        task->afterScene();
    }
    current_ = nullptr;
    if (!running_) return;
    for (FiberTask* task : everything_) {
        current_ = task;
        task->afterSceneAll();
    }
}

void TaskList::beforePresent() {
    if (!running_) return;
    for (FiberTask* task : everything_) {
        if (!task->startedWithParents()) continue;
        current_ = task;
        task->beforePresent();
    }
}

// ---- TaskList: questions and broadcasts

bool TaskList::anyTask(TaskRule rule) {
    const auto index = static_cast<size_t>(rule);
    const auto ask = [&] {
        return std::any_of(tasks_.begin(), tasks_.end(), [&](const Task* task) {
            return task->startedWithParents() && task->rules[index];
        });
    };
    if (rule == TaskRule::NoSaving || rule == TaskRule::Selection) return ask();
    if (answers_[index] < 0) answers_[index] = ask() ? 1 : 0;
    return answers_[index] == 1;
}

bool TaskList::scriptMayGoOn(const Task* except) const {
    return std::all_of(tasks_.begin(), tasks_.end(),
                       [&](const Task* task) { return task == except || task->scriptMayGoOn(); });
}

void TaskList::endAll() {
    for (Task* task : tasks_) {
        if (task->startedWithParents() && !task->survivesEndAll) task->end();
    }
    settleParents();
}
void TaskList::endGameTasks() {
    for (Task* task : gameTasks_) {
        if (task->startedWithParents() && !task->survivesEndAll) task->end();
    }
    settleParents();
}

void TaskList::pictureFrame() {
    for (Task* task : tasks_) {
        if (!task->startedWithParents() || host_.scenarioHidden()) continue;
        task->onPictureFrame();
        const bool leaves = task->leaveWithPicture == 2;
        if (leaves) task->leaveWithPicture = 0;
        if (leaves || task->showWithPicture == 2) {
            if (task->showWithPicture == 2) task->showWithPicture = 0;
            task->wasVisible = true;
        }
        if (task->afterWipe != 0) {
            // In the exe the 1 of "hide" is written and overwritten here, too.
            if (task->afterWipe == 2) task->end();
            task->visible = task->wasVisible = false;
            task->afterWipe = 0;
        }
    }
}

void TaskList::drawOldPicture(const Task* except) {
    const auto offset = host_.drawOffset();
    host_.setDrawOffset({0.0f, 0.0f});
    for (const DrawStep step : {DrawStep::Scene, DrawStep::Message}) {
        for (Task* task : tasks_) {
            // LITBUS_WIN32.exe doesn't ask whether they are paused.
            if (!task->startedWithParents() || (task->paused() && !rules_.oldPictureHasMessage) || !task->wasVisible || task == except) continue;
            const Current now(*this, task);
            host_.resetDrawState();
            task->drawForCapture(step);
        }
        if (!rules_.oldPictureHasMessage) break;
    }
    host_.setDrawOffset(offset);
}

void TaskList::drawOldBehind() {
    for (FiberTask* task = first(); task; task = after(task)) {
        if (task->state_ != FiberTask::State::Started || !task->ready() || !task->wasVisible || task->paused_) continue;
        const Current now(*this, task);
        host_.resetDrawState();
        task->drawForCapture(DrawStep::Behind);
    }
}

bool TaskList::rebuildAfterLoad() {
    bool more = false;
    rebuilding_ = true;
    for (Task* task : tasks_) {
        task->rebuilding = false;
        if (task->drawsInPicture && task->startedInScript && !task->filesLoaded()) {
            task->requestFiles();
            task->rebuilding = true;
            more = true;
            continue;
        }
        const bool wasLeaving = task->leaveWithPicture != 0;
        const bool shown = task->shownBeforeLoad;
        const bool started = task->startedInScript;
        if (task->hasNumbers && (started || !rules_.numbersOnlyIfStarted)) task->numbers = task->savedNumbers;
        {
            const Current now(*this, task);
            task->rebuilding = task->rebuild();
        }
        if (task->leaveWithPicture != 0 && !wasLeaving) more = true;
        if (task->rebuilding) more = true;
        task->startedInScript = started;
        task->shownBeforeLoad = shown;
    }
    rebuilding_ = false;
    return more;
}

// Kanon.exe in 0x1401f96a0 (rebuild step 1): as rebuildAfterLoad(), but only for the tasks that still have to, and a task that
// begins to leave with the picture does not count.
bool TaskList::rebuildUnfinished() {
    bool more = false;
    rebuilding_ = true;
    for (Task* task : tasks_) {
        if (!task->rebuilding) continue;
        if (task->drawsInPicture && task->startedInScript && !task->filesLoaded()) {
            task->requestFiles();
            task->rebuilding = true;
            more = true;
            continue;
        }
        if (task->hasNumbers) task->numbers = task->savedNumbers;
        const bool shown = task->shownBeforeLoad;
        const bool started = task->startedInScript;
        {
            const Current now(*this, task);
            task->rebuilding = task->rebuild();
        }
        if (task->rebuilding) more = true;
        task->startedInScript = started;
        task->shownBeforeLoad = shown;
    }
    rebuilding_ = false;
    return more;
}

bool TaskList::windowMessage(uint32_t message, uint64_t wParam, int64_t lParam) {
    for (ObjectLink* o = run_.first; o; o = o->next_) o->messageMark_ = false;
    return run_.first && offerMessage(*first(), message, wParam, lParam);
}

// Kanon.exe 0x1400c78f0.
bool TaskList::offerMessage(FiberTask& task, uint32_t message, uint64_t wParam, int64_t lParam) {
    if (task.state_ != FiberTask::State::Started || task.messageMark_) return false;
    bool used = task.windowMessage(message, wParam, lParam);
    task.messageMark_ = true;
    for (FiberTask* child : task.children_) {
        if (offerMessage(*child, message, wParam, lParam)) used = true;
    }
    return used;
}

void TaskList::forEach(const std::function<void(Task&)>& call) {
    for (Task* task : tasks_) {
        const Current now(*this, task);
        call(*task);
    }
}

void TaskList::forEachStarted(const std::function<void(Task&)>& call) {
    for (Task* task : tasks_) {
        if (!task->startedWithParents()) continue;
        const Current now(*this, task);
        call(*task);
    }
}

void TaskList::sleep() {
    forEachStarted([](Task& task) { task.onSleep(); });
}

void TaskList::wake() {
    forEachStarted([](Task& task) { task.onWake(); });
}

void TaskList::backToTitle() {
    forEach([this](Task& task) {
        task.onBackToTitle();
        if (rules_.afterBackToTitle) task.afterBackToTitle();
    });
}

void TaskList::languageChanged() {
    forEachStarted([](Task& task) { task.onLanguageChange(); });
}

void TaskList::minimisedChanged() {
    forEach([](Task& task) { task.onMinimisedChange(); });
}

void TaskList::layersSwapped(int a, int b, bool scriptLoading) {
    for (Task* task : gameTasks_) {
        if (!task->startedWithParents() && !(scriptLoading && task->startedInScript)) continue;
        const Current now(*this, task);
        task->onLayersSwapped(a, b);
    }
}

// ---- the frame

namespace {

DrawStep next(DrawStep step) { return static_cast<DrawStep>(static_cast<int>(step) + 1); }

// What moves the game on by a frame, up to the drawing.
void moveOn(TaskList& tasks, FrameHost& host, bool& minimised) {
    const bool wasMinimised = std::exchange(minimised, host.beginFrame());
    tasks.windowMinimised = minimised;
    if (minimised != wasMinimised) tasks.minimisedChanged();
    // The INITs get two turns a frame: here and below.
    tasks.bootStep();
    tasks.forgetAnswers();
    host.soundTick();
    host.readMouse();
    tasks.sort();
    tasks.setCurrent(nullptr);
    host.readKeysAndTouch(tasks.ownKeys());
    host.endSkipByInput();
    if (!tasks.bootStep()) {
        if (host.wentToSleep()) tasks.sleep();
        if (host.wokeUp()) tasks.wake();
        tasks.frameStart();
        tasks.beforeFibers();
        tasks.forgetAnswers();
        tasks.runFibers();
        tasks.afterFibers();
    }
    host.afterTasks();
    tasks.host().setDrawOffset({0.0f, 0.0f});
    tasks.prepareDraw();
}

}  // namespace

void runFrame(TaskList& tasks, FrameHost& host, FrameClock& clock, bool& minimised) {
    if (clock.due()) moveOn(tasks, host, minimised);
    const bool backdrop = tasks.rules().drawsBackdrop;
    DrawStep step = DrawStep::Scene;  // the ones before it are in the capture already
    if (const auto capture = host.captureAsked(); capture != FrameHost::Capture::None) {
        host.beginCapture();
        if (backdrop) tasks.draw(DrawStep::Backdrop);
        const DrawStep end = capture == FrameHost::Capture::SceneAndMessage ? DrawStep::MessageOver : DrawStep::Message;
        for (; step < end; step = next(step)) tasks.draw(step);
        host.endCapture();
    }
    tasks.afterCapture();
    host.soundTick();
    host.beginScene();
    if (!host.drawCapture() && backdrop) tasks.draw(DrawStep::Backdrop);
    for (; step <= DrawStep::Window; step = next(step)) {
        if (step == DrawStep::Message) tasks.host().setDrawOffset({0.0f, 0.0f});
        host.beforeStep(step);
        tasks.draw(step);
    }
    host.endScene();
    tasks.afterScene();
    host.housekeeping();
    tasks.beforePresent();
    host.present();
    clock.step(minimised);
}

}  // namespace nyan::luca

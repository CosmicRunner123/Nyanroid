// JNI entry points for dev.nyanroid.NativeBridge.

#include <android/log.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <jni.h>
#include <sys/system_properties.h>

#include <cerrno>
#include <chrono>
#include <ctime>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "aaudio_output.hpp"
#include "nyan/common/engine.hpp"
#include "nyan/cs2/asset_index.hpp"
#include "nyan/cs2/kif_seed_search.hpp"
#include "nyan/render/gl.hpp"
#include "nyan/render/luca_session.hpp"
#include "nyan/render/present_plan.hpp"
#include "nyan/render/session.hpp"
#include "saf_folder.hpp"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "nyanroid", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "nyanroid", __VA_ARGS__)

namespace {

struct Instance {
    nyan::audio::Mixer mixer{48000};
    std::unique_ptr<AAudioOutput> audio;
    std::unique_ptr<nyan::render::Session> session;
};

std::string g_lastError;

Instance* from(jlong h) {
    return reinterpret_cast<Instance*>(h);
}

std::string toStd(JNIEnv* env, jstring s) {
    const char* c = env->GetStringUTFChars(s, nullptr);
    std::string out(c);
    env->ReleaseStringUTFChars(s, c);
    return out;
}

// Newline-separated folders as a list.
std::vector<std::string> splitDirs(const std::string& dirs) {
    std::vector<std::string> out;
    for (size_t start = 0; start <= dirs.size();) {
        size_t nl = dirs.find('\n', start);
        std::string d = dirs.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
        if (!d.empty()) out.push_back(d);
        start = nl == std::string::npos ? dirs.size() + 1 : nl + 1;
    }
    return out;
}

using Time = nyan::render::PresentPlan::Time;  // steady_clock: CLOCK_MONOTONIC, as System.nanoTime and EGL's times

int64_t nanoseconds(Time t) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(t.time_since_epoch()).count();
}

// The display's refreshes as the UI thread sees them (VsyncWatch).
struct Refreshes {
    std::mutex mutex;
    nyan::render::RefreshBeat beat;
    double compose = 0;
};
Refreshes g_refreshes;

// Has each picture drawn for the refresh it will be shown at: waits until it is time to begin (PresentPlan), tells the
// session that refresh and the system not to show the picture before it, and learns from the system when the pictures
// were really finished and shown. What a device lacks of EGL's calls for it is done without.
//
// Off unless asked for (`setprop debug.nyan.plan 1` before the start), and only ever with smooth motion on: in every other
// case the calls below do nothing and the pictures are drawn and swapped as they come.
//
// `setprop debug.nyan.pace 1` before the start logs every picture (CSV): its number, when it was begun and when its calls
// were made, its game time, when it was on the display and when the graphics chip had finished it, and the refresh it was
// meant for, and when its buffer was free again.
class Pacer {
public:
    Pacer() {
        trace_ = property("debug.nyan.pace") == "1";
        planning_ = property("debug.nyan.plan") == "1";
    }

    // The view's surface was made anew. Its handle may be the old one's again, so the handles alone do not tell.
    void surfaceChanged() { renewed_ = true; }

    void begin(nyan::render::Session& session) {
        const bool plan = planning_ && session.smoothMotion();
        active_ = plan || trace_;
        if (!active_) {
            release(session);
            return;
        }
        held_ = true;
        surface();
        collect();
        meant_ = {};
        double period = 0;
        {
            std::lock_guard lock(g_refreshes.mutex);
            period = g_refreshes.beat.period();
            if (period > 0) plan_.display(g_refreshes.beat.last(), period, g_refreshes.compose);
        }
        if (period == 0) plan_.forget();
        // The rate alone where the system cannot be told when to show a picture.
        session.setDisplayPeriod(plan ? period : 0);
        begun_ = now();
        if (!plan || !presentAt_ || !plan_.known(begun_)) return;
        // No more than two pictures under way at the graphics chip: more only make each wait longer.
        if (rows_.size() >= 2) finished(rows_[rows_.size() - 2], 100'000'000);
        const Time wake = std::min(plan_.begin(), now() + std::chrono::milliseconds(50));
        if (wake > now()) {
            const int64_t ns = nanoseconds(wake);
            const timespec until{static_cast<time_t>(ns / 1'000'000'000), static_cast<long>(ns % 1'000'000'000)};
            while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &until, nullptr) == EINTR) {}
        }
        begun_ = now();
        const auto picture = plan_.next(begun_);
        meant_ = picture.shown;
        period_ = picture.period;
        session.showAt(picture.shown, picture.period);
    }

    // After the picture's calls, before the swap.
    void end(double shown) {
        if (!active_) return;
        const bool meant = meant_ != Time{};
        if (meant) {
            // Half a refresh before: the system shows a picture at the first refresh that is not before its time.
            const auto half = std::chrono::duration_cast<Time::duration>(std::chrono::duration<double>(0.5 * period_));
            presentAt_(display_, surface_, nanoseconds(meant_ - half));
        }
        if (!meant && !trace_) return;
        Row row{0, begun_, now(), meant_, shown, nullptr, {}};
        if (stamps_ && !nextId_(display_, surface_, &row.id)) return;
        if (meant) row.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        rows_.push_back(row);
    }

private:
    struct Row {
        EGLuint64KHR id;
        Time begun, called, meant;
        double shown;
        GLsync fence;
        Time drawn;  // when the fence was seen passed
    };

    static Time now() { return std::chrono::steady_clock::now(); }
    static std::string property(const char* name) {
        char v[PROP_VALUE_MAX] = {};
        return __system_property_get(name, v) > 0 ? v : "";
    }

    // Nothing of the plan stays once it is no longer wanted.
    void release(nyan::render::Session& session) {
        if (!held_) return;
        held_ = false;
        if (eglGetCurrentDisplay() == display_ && eglGetCurrentSurface(EGL_DRAW) == surface_ && !renewed_ && stamps_) {
            eglSurfaceAttrib(display_, surface_, EGL_TIMESTAMPS_ANDROID, EGL_FALSE);
        }
        for (Row& r : rows_)
            if (r.fence && eglGetCurrentContext() == context_) glDeleteSync(r.fence);
        rows_.clear();
        plan_.forget();
        meant_ = {};
        stamps_ = nullptr;
        presentAt_ = nullptr;
        renewed_ = true;  // (looked at anew when it is wanted again)
        session.setDisplayPeriod(0);
    }

    // A new surface (the app was away) knows nothing of the pictures before it.
    void surface() {
        const EGLDisplay d = eglGetCurrentDisplay();
        const EGLSurface s = eglGetCurrentSurface(EGL_DRAW);
        const EGLContext c = eglGetCurrentContext();
        if (!renewed_ && d == display_ && s == surface_ && c == context_) return;
        renewed_ = false;
        for (Row& r : rows_)
            if (r.fence && c == context_) glDeleteSync(r.fence);
        rows_.clear();
        display_ = d, surface_ = s, context_ = c;
        // (eglGetProcAddress may answer for calls the display does not have: its list decides.)
        const char* list = eglQueryString(d, EGL_EXTENSIONS);
        const std::string extensions = " " + std::string(list ? list : "") + " ";
        const auto has = [&](const char* name) { return extensions.find(" " + std::string(name) + " ") != std::string::npos; };
        presentAt_ = nullptr;
        stamps_ = nullptr;
        if (has("EGL_ANDROID_presentation_time")) {
            presentAt_ = reinterpret_cast<PFNEGLPRESENTATIONTIMEANDROIDPROC>(eglGetProcAddress("eglPresentationTimeANDROID"));
        }
        if (has("EGL_ANDROID_get_frame_timestamps")) {
            nextId_ = reinterpret_cast<PFNEGLGETNEXTFRAMEIDANDROIDPROC>(eglGetProcAddress("eglGetNextFrameIdANDROID"));
            const auto supported = reinterpret_cast<PFNEGLGETFRAMETIMESTAMPSUPPORTEDANDROIDPROC>(
                eglGetProcAddress("eglGetFrameTimestampSupportedANDROID"));
            const auto stamps =
                reinterpret_cast<PFNEGLGETFRAMETIMESTAMPSANDROIDPROC>(eglGetProcAddress("eglGetFrameTimestampsANDROID"));
            if (nextId_ && supported && stamps && supported(d, s, EGL_RENDERING_COMPLETE_TIME_ANDROID) &&
                eglSurfaceAttrib(d, s, EGL_TIMESTAMPS_ANDROID, EGL_TRUE)) {
                stamps_ = stamps;
                shownKnown_ = supported(d, s, EGL_DISPLAY_PRESENT_TIME_ANDROID);
                bufferKnown_ = supported(d, s, EGL_DEQUEUE_READY_TIME_ANDROID);
            }
        }
        LOGI("pictures planned: %s; their times: %s", planning_ && presentAt_ ? "yes" : "no",
             !stamps_ ? "not known" : shownKnown_ ? "known" : "drawn, not shown");
    }

    // Whether the graphics chip is done with a picture, after waiting up to `wait` ns for it.
    static bool finished(Row& r, GLuint64 wait) {
        if (!r.fence) return true;
        const GLenum e = glClientWaitSync(r.fence, 0, wait);
        if (e == GL_TIMEOUT_EXPIRED) return false;
        glDeleteSync(r.fence);
        r.fence = nullptr;
        r.drawn = now();
        return true;
    }

    void collect() {
        while (!rows_.empty()) {
            Row& r = rows_.front();
            nyan::render::PresentPlan::Report report{r.begun, r.meant, {}, {}, {}};
            EGLnsecsANDROID t[3] = {EGL_TIMESTAMP_INVALID_ANDROID, EGL_TIMESTAMP_INVALID_ANDROID, EGL_TIMESTAMP_INVALID_ANDROID};
            if (stamps_) {
                EGLint names[3] = {EGL_RENDERING_COMPLETE_TIME_ANDROID};
                int n = 1, shown = 0, buffer = 0;
                if (shownKnown_) names[shown = n++] = EGL_DISPLAY_PRESENT_TIME_ANDROID;
                if (bufferKnown_) names[buffer = n++] = EGL_DEQUEUE_READY_TIME_ANDROID;
                if (!stamps_(display_, surface_, r.id, n, names, t)) {
                    eglGetError();  // too old: the system keeps the last eight
                } else {
                    const bool pending = t[0] == EGL_TIMESTAMP_PENDING_ANDROID || (shown && t[shown] == EGL_TIMESTAMP_PENDING_ANDROID);
                    if (pending && rows_.size() < 8) return;
                    if (t[0] > 0) report.done = Time(std::chrono::nanoseconds(t[0]));
                    if (shown && t[shown] > 0) report.shown = Time(std::chrono::nanoseconds(t[shown]));
                    // (t[buffer] is when the picture's own buffer was free again, after it was shown. It is not when the
                    // picture got its buffer, which Report::buffer asks for and EGL does not say.)
                }
                if (trace_) {
                    __android_log_print(ANDROID_LOG_INFO, "nyanpace", "%llu,%lld,%lld,%.4f,%lld,%lld,%lld,%lld",
                                        static_cast<unsigned long long>(r.id), static_cast<long long>(nanoseconds(r.begun)),
                                        static_cast<long long>(nanoseconds(r.called)), r.shown,
                                        static_cast<long long>(shown ? t[shown] : EGL_TIMESTAMP_INVALID_ANDROID),
                                        static_cast<long long>(t[0]), static_cast<long long>(nanoseconds(r.meant)),
                                        static_cast<long long>(buffer ? t[buffer] : EGL_TIMESTAMP_INVALID_ANDROID));
                }
            } else {
                // Seen finished now: a little later than it was.
                if (!finished(r, 0) && rows_.size() < 8) return;
                if (r.drawn != Time{}) report.done = r.drawn;
            }
            if (r.fence) glDeleteSync(r.fence);
            if (r.meant != Time{}) plan_.report(report);
            rows_.pop_front();
        }
    }

    bool trace_ = false, planning_ = false, renewed_ = false;
    bool active_ = false;  // this picture is planned or traced
    bool held_ = false;    // something is there to release
    nyan::render::PresentPlan plan_;
    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLSurface surface_ = EGL_NO_SURFACE;
    EGLContext context_ = EGL_NO_CONTEXT;
    PFNEGLPRESENTATIONTIMEANDROIDPROC presentAt_ = nullptr;
    PFNEGLGETNEXTFRAMEIDANDROIDPROC nextId_ = nullptr;
    PFNEGLGETFRAMETIMESTAMPSANDROIDPROC stamps_ = nullptr;
    bool shownKnown_ = false, bufferKnown_ = false;
    std::deque<Row> rows_;
    Time begun_{}, meant_{};
    double period_ = 0;
};

// The render thread's (there is one).
Pacer& pacer() {
    static Pacer p;
    return p;
}

}  // namespace

extern "C" {

JNIEXPORT jlong JNICALL Java_dev_nyanroid_NativeBridge_create(JNIEnv* env, jobject, jobject folder, jstring fontPath,
                                                            jstring saveDir, jstring userFontDir) {
    auto inst = std::make_unique<Instance>();
    try {
        nyan::render::Session::Options opt;
        // As on desktop: an animated event CG alone holds up to 61 full-screen frames (214 MB).
        opt.textureBudgetBytes = 384u * 1024 * 1024;
        opt.saveDirectory = toStd(env, saveDir);
        // Bundled fonts and the user's extra fonts, newline-separated.
        opt.fontDirectories = splitDirs(toStd(env, userFontDir));
        opt.fallbackFontFile = toStd(env, fontPath);
        inst->session = nyan::render::createSession(std::make_unique<SafGameFolder>(env, folder), &inst->mixer,
                                                    std::move(opt));
        inst->session->setLog([](const std::string& m) { LOGI("%s", m.c_str()); });
        LOGI("loaded %s (%dx%d)", inst->session->title().c_str(), inst->session->screenWidth(),
             inst->session->screenHeight());
    } catch (const std::exception& e) {
        g_lastError = e.what();
        LOGE("create failed: %s", e.what());
        return 0;
    }
    inst->audio = std::make_unique<AAudioOutput>(inst->mixer);
    return reinterpret_cast<jlong>(inst.release());
}

JNIEXPORT jstring JNICALL Java_dev_nyanroid_NativeBridge_lastError(JNIEnv* env, jobject) {
    return env->NewStringUTF(g_lastError.c_str());
}

// The engine of the game in a folder ("CatSystem2"), or null if Nyanroid knows none: the library
// checks folders with this before adding them.
JNIEXPORT jstring JNICALL Java_dev_nyanroid_NativeBridge_detectEngine(JNIEnv* env, jobject, jobject folder) {
    try {
        SafGameFolder f(env, folder);
        if (auto engine = nyan::detectEngine(f)) return env->NewStringUTF(nyan::engineName(*engine));
    } catch (const std::exception& e) {
        LOGE("detectEngine: %s", e.what());
    }
    return nullptr;
}

// Where the engine keeps what it works out once per game: the archive key a protected exe hides.
JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_setDataDirectory(JNIEnv* env, jobject, jstring dir) {
    nyan::cs2::setKifSeedCacheDirectory(toStd(env, dir));
}

// Whether starting the game in a folder first works out its archives' key (its exe hides it, and
// it was not found before): seconds, so the library says so and calls findArchiveKey first.
JNIEXPORT jboolean JNICALL Java_dev_nyanroid_NativeBridge_needsArchiveKeySearch(JNIEnv* env, jobject, jobject folder) {
    try {
        SafGameFolder f(env, folder);
        if (nyan::detectEngine(f) != nyan::Engine::CatSystem2) return JNI_FALSE;
        return nyan::cs2::AssetIndex::needsSeedSearch(f) ? JNI_TRUE : JNI_FALSE;
    } catch (const std::exception& e) {
        LOGE("needsArchiveKeySearch: %s", e.what());
    }
    return JNI_FALSE;
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_findArchiveKey(JNIEnv* env, jobject, jobject folder) {
    try {
        SafGameFolder f(env, folder);
        const auto index = nyan::cs2::AssetIndex::load(f);  // works the key out and keeps it
        if (index.tocSeed()) LOGI("archive key found: %08x", static_cast<unsigned>(*index.tocSeed()));
    } catch (const std::exception& e) {
        LOGE("findArchiveKey: %s", e.what());
    }
}

// The fonts the game names that neither it nor the font folders (newline-separated) have, which
// Android's font would stand in for; empty if none (or on any error, so the game still starts).
JNIEXPORT jobjectArray JNICALL Java_dev_nyanroid_NativeBridge_missingFonts(JNIEnv* env, jobject, jobject folder, jstring fontDirs) {
    std::vector<std::string> missing;
    try {
        SafGameFolder f(env, folder);
        missing = nyan::render::missingFonts(f, splitDirs(toStd(env, fontDirs)));
    } catch (const std::exception& e) {
        LOGE("missingFonts: %s", e.what());
    }
    jobjectArray out = env->NewObjectArray(static_cast<jsize>(missing.size()), env->FindClass("java/lang/String"), nullptr);
    for (size_t i = 0; i < missing.size(); ++i) {
        env->SetObjectArrayElement(out, static_cast<jsize>(i), env->NewStringUTF(missing[i].c_str()));
    }
    return out;
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_vsync(JNIEnv*, jobject, jlong refresh, jlong spacing, jlong compose) {
    std::lock_guard lock(g_refreshes.mutex);
    if (refresh == 0) {
        g_refreshes.beat = {};
        return;
    }
    g_refreshes.beat.add(Time(std::chrono::nanoseconds(refresh)), static_cast<double>(spacing) * 1e-9);
    g_refreshes.compose = static_cast<double>(compose) * 1e-9;
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_surfaceChanged(JNIEnv*, jobject) {
    pacer().surfaceChanged();
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_frame(JNIEnv*, jobject, jlong h, jint w, jint hgt) {
    try {
        pacer().begin(*from(h)->session);
        from(h)->session->frame(w, hgt);
        pacer().end(from(h)->session->shownFrame());
    } catch (const std::exception& e) {
        LOGE("frame: %s", e.what());
    }
}

JNIEXPORT jboolean JNICALL Java_dev_nyanroid_NativeBridge_quitRequested(JNIEnv*, jobject, jlong h) {
    return from(h)->session->quitRequested() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_destroy(JNIEnv*, jobject, jlong h) {
    std::unique_ptr<Instance> inst(from(h));
    inst->audio.reset();  // stop callbacks before the mixer goes away
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_pointer(JNIEnv*, jobject, jlong h, jfloat x, jfloat y) {
    from(h)->session->pointerMove(x, y);
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_mouseButton(JNIEnv*, jobject, jlong h, jint button,
                                                                 jboolean down, jfloat x, jfloat y) {
    from(h)->session->mouseButton(button, down, x, y);
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_cancelPress(JNIEnv*, jobject, jlong h) {
    from(h)->session->cancelPress();
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_wheel(JNIEnv*, jobject, jlong h, jint steps) {
    from(h)->session->wheel(steps);
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_key(JNIEnv*, jobject, jlong h, jint vk, jboolean down) {
    from(h)->session->key(vk, down);
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_setSkip(JNIEnv*, jobject, jlong h, jboolean on) {
    from(h)->session->setSkip(on);
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_setAuto(JNIEnv*, jobject, jlong h, jboolean on) {
    from(h)->session->setAuto(on);
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_flush(JNIEnv*, jobject, jlong h) {
    from(h)->session->suspend();
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_pauseAudio(JNIEnv*, jobject, jlong h, jboolean paused) {
    if (auto& a = from(h)->audio) a->setPaused(paused);
}

// Smooth motion: pictures between the game's frames at the display's own rate (presentation only).
JNIEXPORT jboolean JNICALL Java_dev_nyanroid_NativeBridge_supportsSmoothMotion(JNIEnv*, jobject, jlong h) {
    try {
        return from(h)->session->supportsSmoothMotion() ? JNI_TRUE : JNI_FALSE;
    } catch (const std::exception& e) {
        LOGE("supportsSmoothMotion: %s", e.what());
    }
    return JNI_FALSE;
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_setSmoothMotion(JNIEnv*, jobject, jlong h, jboolean on) {
    try {
        from(h)->session->setSmoothMotion(on);
        LOGI("smooth motion %s", on ? "on" : "off");
    } catch (const std::exception& e) {
        LOGE("setSmoothMotion: %s", e.what());
    }
}

// ---- Luca System: the display's rate and the kind of pointer (nothing for the other engines) ----

namespace {
bool isLuca(jlong h) { return from(h)->session->engine() == nyan::Engine::Luca; }
}  // namespace

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_setDisplayRate(JNIEnv*, jobject, jlong h, jfloat hertz) {
    if (isLuca(h)) nyan::render::lucaSetRefreshRate(*from(h)->session, hertz);
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_setMousePointer(JNIEnv*, jobject, jlong h, jboolean mouse) {
    if (isLuca(h)) nyan::render::lucaSetPointer(*from(h)->session, mouse ? nyan::render::LucaPointer::Mouse : nyan::render::LucaPointer::Finger);
}

// Where the game has put its pointer since the last call, x and y in surface pixels, or null.
JNIEXPORT jintArray JNICALL Java_dev_nyanroid_NativeBridge_takePointerWarp(JNIEnv* env, jobject, jlong h) {
    if (!isLuca(h)) return nullptr;
    const auto warp = nyan::render::lucaTakePointerWarp(*from(h)->session);
    if (!warp) return nullptr;
    const jint place[2] = {warp->first, warp->second};
    jintArray out = env->NewIntArray(2);
    env->SetIntArrayRegion(out, 0, 2, place);
    return out;
}

// ---- The app's menu (Back) ----

JNIEXPORT jboolean JNICALL Java_dev_nyanroid_NativeBridge_inStory(JNIEnv*, jobject, jlong h) {
    return from(h)->session->inStory();
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_releaseHeld(JNIEnv*, jobject, jlong h) {
    from(h)->session->releaseHeld();
    from(h)->session->cancelPress();
}

JNIEXPORT jboolean JNICALL Java_dev_nyanroid_NativeBridge_returnToTitle(JNIEnv*, jobject, jlong h) {
    bool ok = from(h)->session->returnToTitle();
    LOGI("menu: return to title %s", ok ? "done" : "unavailable");
    return ok;
}

JNIEXPORT jboolean JNICALL Java_dev_nyanroid_NativeBridge_openSettings(JNIEnv*, jobject, jlong h) {
    bool ok = from(h)->session->openSettings();
    LOGI("menu: settings %s", ok ? "opened" : "unavailable");
    return ok;
}

JNIEXPORT jobjectArray JNICALL Java_dev_nyanroid_NativeBridge_languages(JNIEnv* env, jobject, jlong h) {
    const std::vector<std::string> langs = from(h)->session->languages();
    jobjectArray out = env->NewObjectArray(static_cast<jsize>(langs.size()), env->FindClass("java/lang/String"), nullptr);
    for (size_t i = 0; i < langs.size(); ++i) {
        env->SetObjectArrayElement(out, static_cast<jsize>(i), env->NewStringUTF(langs[i].c_str()));
    }
    return out;
}

JNIEXPORT jint JNICALL Java_dev_nyanroid_NativeBridge_language(JNIEnv*, jobject, jlong h) {
    return from(h)->session->language();
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_setLanguage(JNIEnv*, jobject, jlong h, jint index) {
    from(h)->session->setLanguage(index);
}

// A dialog the game waits on (PC: a window of its own): [serial, input 1/0, title, message, value,
// max characters, type, cancel 1/0], or null.
JNIEXPORT jobjectArray JNICALL Java_dev_nyanroid_NativeBridge_dialog(JNIEnv* env, jobject, jlong h) {
    const auto d = from(h)->session->dialog();
    if (!d) return nullptr;
    std::string fields[] = {std::to_string(d->serial), d->input ? "1" : "0", d->title, d->message, d->value,
                            std::to_string(d->maxChars), std::to_string(d->type), d->cancel ? "1" : "0"};
    jobjectArray out = env->NewObjectArray(8, env->FindClass("java/lang/String"), nullptr);
    for (jsize i = 0; i < 8; ++i) env->SetObjectArrayElement(out, i, env->NewStringUTF(fields[i].c_str()));
    return out;
}

JNIEXPORT void JNICALL Java_dev_nyanroid_NativeBridge_answerDialog(JNIEnv* env, jobject, jlong h, jboolean ok, jstring text) {
    from(h)->session->answerDialog(ok, toStd(env, text));
}

// The game's virtual screen size: [width, height].
JNIEXPORT jintArray JNICALL Java_dev_nyanroid_NativeBridge_screenSize(JNIEnv* env, jobject, jlong h) {
    const jint size[2] = {from(h)->session->screenWidth(), from(h)->session->screenHeight()};
    jintArray out = env->NewIntArray(2);
    env->SetIntArrayRegion(out, 0, 2, size);
    return out;
}

// The game's mouse cursor for the virtual cursor: [serial, width, height, hotX, hotY, ARGB pixels...],
// [0] for the system's arrow, or null while it is still the one with serial `seen`.
JNIEXPORT jintArray JNICALL Java_dev_nyanroid_NativeBridge_cursor(JNIEnv* env, jobject, jlong h, jint seen) {
    const nyan::render::Session::Cursor* c = from(h)->session->cursor();
    const jint serial = c ? static_cast<jint>(c->serial) : 0;
    if (serial == seen) return nullptr;
    if (!c) {
        jintArray out = env->NewIntArray(1);
        env->SetIntArrayRegion(out, 0, 1, &serial);
        return out;
    }
    const jint head[5] = {serial, c->width, c->height, c->hotX, c->hotY};
    jintArray out = env->NewIntArray(static_cast<jsize>(5 + c->argb.size()));
    env->SetIntArrayRegion(out, 0, 5, head);
    env->SetIntArrayRegion(out, 5, static_cast<jsize>(c->argb.size()), reinterpret_cast<const jint*>(c->argb.data()));
    return out;
}

}  // extern "C"

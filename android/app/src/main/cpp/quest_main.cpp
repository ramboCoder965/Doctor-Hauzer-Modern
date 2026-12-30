#include "hauzer_prefs.h"
#include "hauzer_session.h"
#include "xr_presenter.h"

#include <aaudio/AAudio.h>
#include <android/log.h>
#include <android_native_app_glue.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace fs = std::filesystem;

namespace {

constexpr const char* kLogTag = "DoctorHauzerVR";

// Redirect stdout/stderr into Android logcat so 3dokit diagnostics are always visible.
void start_stdio_logcat_redirect() {
    static bool started = false;
    if (started) return;
    started = true;

    static int pfd[2];
    if (pipe(pfd) != 0) return;
    dup2(pfd[1], STDOUT_FILENO);
    dup2(pfd[1], STDERR_FILENO);
    setvbuf(stdout, nullptr, _IOLBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);

    std::thread([] {
        char buf[512];
        ssize_t n = 0;
        while ((n = read(pfd[0], buf, sizeof(buf) - 1)) > 0) {
            buf[n] = '\0';
            __android_log_print(ANDROID_LOG_INFO, "DoctorHauzerStdio", "%s", buf);
        }
    }).detach();

    std::atexit([] {
        __android_log_print(ANDROID_LOG_WARN, kLogTag, "Process exiting via std::exit()");
    });
}

class QuestAudioOut {
public:
    ~QuestAudioOut() { close(); }

    bool open() {
        std::lock_guard<std::mutex> lock(mutex_);
        return open_locked();
    }

    void write(const int16_t* lr, size_t frames) {
        if (!lr || frames == 0) return;
        std::lock_guard<std::mutex> lock(mutex_);
        if (!stream_) return;
        aaudio_result_t r = AAudioStream_write(stream_, lr, static_cast<int32_t>(frames), 0);
        if (r == AAUDIO_ERROR_DISCONNECTED) {
            close_locked();
            open_locked();
        }
    }

    void close() {
        std::lock_guard<std::mutex> lock(mutex_);
        close_locked();
    }

private:
    bool open_locked() {
        AAudioStreamBuilder* builder = nullptr;
        if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK || !builder) return false;
        AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
        AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
        AAudioStreamBuilder_setSampleRate(builder, 44100);
        AAudioStreamBuilder_setChannelCount(builder, 2);
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
        AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        aaudio_result_t r = AAudioStreamBuilder_openStream(builder, &stream_);
        AAudioStreamBuilder_delete(builder);
        if (r != AAUDIO_OK || !stream_) {
            stream_ = nullptr;
            return false;
        }
        AAudioStream_requestStart(stream_);
        return true;
    }

    void close_locked() {
        if (stream_) {
            AAudioStream_requestStop(stream_);
            AAudioStream_close(stream_);
            stream_ = nullptr;
        }
    }

    std::mutex mutex_;
    AAudioStream* stream_ = nullptr;
};

struct QuestAppState {
    hauzer::HostSession session;
    hauzer::xr::XrPresenter presenter;
    QuestAudioOut audio;
    bool resumed = false;
    bool window_ready = false;
    bool destroy_requested = false;
};

void handle_app_cmd(android_app* app, int32_t cmd) {
    auto* state = static_cast<QuestAppState*>(app->userData);
    if (!state) return;
    switch (cmd) {
        case APP_CMD_INIT_WINDOW:
            state->window_ready = (app->window != nullptr);
            break;
        case APP_CMD_TERM_WINDOW:
            state->window_ready = false;
            break;
        case APP_CMD_RESUME:
            state->resumed = true;
            break;
        case APP_CMD_PAUSE:
            state->resumed = false;
            state->session.pause();
            break;
        case APP_CMD_DESTROY:
            state->destroy_requested = true;
            break;
        default:
            break;
    }
}

}  // namespace

void android_main(android_app* app) {
    start_stdio_logcat_redirect();

    // Heap-allocate app state to keep android_main's pthread stack small.
    auto state = std::make_unique<QuestAppState>();
    app->userData = state.get();
    app->onAppCmd = handle_app_cmd;

    // Pump NativeActivity events until the activity has resumed or been destroyed,
    // avoiding ActivityTaskManager resume/pause timeouts before OpenXR init.
    while (!state->resumed && !state->destroy_requested && app->destroyRequested == 0) {
        int events = 0;
        android_poll_source* source = nullptr;
        if (ALooper_pollOnce(10, nullptr, &events, reinterpret_cast<void**>(&source)) >= 0) {
            if (source) source->process(app, source);
        }
    }
    if (state->destroy_requested || app->destroyRequested != 0) {
        return;
    }

    std::string internal_dir = app->activity->internalDataPath
                                   ? app->activity->internalDataPath
                                   : "/data/local/tmp/doctorhauzer";
    std::string external_dir = app->activity->externalDataPath
                                   ? app->activity->externalDataPath
                                   : internal_dir;

    fs::path disc_dir = fs::path(external_dir) / "disc";
    fs::path saves_dir = fs::path(internal_dir) / "saves";
    fs::path prefs_dir = fs::path(internal_dir) / "prefs";
    std::error_code ec;
    fs::create_directories(saves_dir, ec);
    fs::create_directories(prefs_dir, ec);

    if (state->audio.open()) {
        state->session.set_audio_callback([s = state.get()](const int16_t* lr, size_t frames) {
            s->audio.write(lr, frames);
        });
    }

    hauzer::SessionConfig session_cfg;
    session_cfg.nvram_dir = saves_dir.string();
    session_cfg.trace_level = 0;
    session_cfg.wait_forever = true;
    session_cfg.realtime_pacing = true;

    if (fs::exists(disc_dir / "launchme")) {
        session_cfg.disc_root = disc_dir.string();
        session_cfg.boot_disc = true;
        session_cfg.synthetic_test_pattern = false;
        __android_log_print(ANDROID_LOG_INFO, kLogTag, "Found imported disc at %s",
                            session_cfg.disc_root.c_str());
    } else {
        session_cfg.synthetic_test_pattern = true;
        __android_log_print(ANDROID_LOG_WARN, kLogTag,
                            "No imported disc in %s; launching synthetic XR test pattern",
                            disc_dir.c_str());
    }

    hauzer::xr::PresenterConfig xr_cfg;
    xr_cfg.app_name = "DoctorHauzerVR";
    xr_cfg.prefs_dir = prefs_dir.string();
    xr_cfg.android_vm = app->activity->vm;
    xr_cfg.android_activity = app->activity->clazz;

    if (state->presenter.init(xr_cfg)) {
        state->presenter.run(state->session, session_cfg, [app, s = state.get()]() -> bool {
            int events = 0;
            android_poll_source* source = nullptr;
            while (ALooper_pollOnce(0, nullptr, &events, reinterpret_cast<void**>(&source)) >= 0) {
                if (source) source->process(app, source);
                if (app->destroyRequested != 0) {
                    s->destroy_requested = true;
                    return false;
                }
            }
            return !s->destroy_requested;
        });
        state->presenter.shutdown();
    } else {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag,
                            "OpenXR presenter initialization failed");
    }
    state->session.stop();
    state->audio.close();
}

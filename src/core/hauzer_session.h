#pragma once

#include "hauzer_3d_scene.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace hauzer {

// Standard 3DO Control Pad button bits (event.h ControlPadEventData).
enum PadBit : uint32_t {
    PAD_DOWN  = 0x80000000u,
    PAD_UP    = 0x40000000u,
    PAD_RIGHT = 0x20000000u,
    PAD_LEFT  = 0x10000000u,
    PAD_A     = 0x08000000u,
    PAD_B     = 0x04000000u,
    PAD_C     = 0x02000000u,
    PAD_P     = 0x01000000u,  // Start / Pause
    PAD_X     = 0x00800000u,  // Stop / Select
    PAD_R     = 0x00400000u,
    PAD_L     = 0x00200000u,
};

struct SessionConfig {
    std::string disc_root;
    std::string program_path;         // Used when boot_disc == false
    bool boot_disc = true;            // Boot via ^/system/scripts/startopera
    std::string nvram_dir;            // Per-user NVRAM directory (empty => in-memory)
    bool nvram_keep_blank = false;
    int trace_level = 0;
    bool lenient = false;
    uint64_t max_calls = 0;
    bool wait_forever = true;
    bool realtime_pacing = true;
    bool synthetic_test_pattern = false;  // Disc-free moving pattern for XR bring-up
    std::string record_pad_path;
};

using AudioCallback = std::function<void(const int16_t* stereo_lr, size_t frames)>;

// Reusable, cooperatively lifecycle-managed Doctor Hauzer host session.
// Wraps the 3dokit Portfolio runtime without relying on process exit on close.
class HostSession {
public:
    HostSession();
    ~HostSession();

    HostSession(const HostSession&) = delete;
    HostSession& operator=(const HostSession&) = delete;

    // Configure audio output before start(). Safe to leave unset for muted/headless runs.
    void set_audio_callback(AudioCallback cb);

    // Start the guest (or synthetic test pattern) on a managed background worker thread.
    bool start(const SessionConfig& cfg);

    // Cooperative pause and resume. Pauses the guest at the next VBL boundary and
    // resets the host/guest pacing anchor on resume so headset refresh never skews guest time.
    void pause();
    void resume();
    bool is_paused() const { return paused_.load(std::memory_order_acquire); }

    // Cooperative shutdown: releases controller state, flushes NVRAM, signals the guest
    // worker to exit cleanly via PfExit, and joins the worker thread.
    void stop();

    bool is_running() const { return running_.load(std::memory_order_acquire); }
    int exit_code() const { return exit_code_.load(std::memory_order_acquire); }

    // Live pad input from desktop keyboard/gamepad or OpenXR controllers.
    void set_pad_bits(uint32_t bits);

    // Thread-safe polling of the latest guest video field (RGB24, width=320, height=lines).
    // Returns true only if a newer field than `in_out_seq` is available.
    bool poll_frame(std::vector<uint8_t>& out_rgb, int& out_width, int& out_height, uint64_t& in_out_seq);

    // Thread-safe polling of the latest captured 3D room polygon list from launchme.
    bool poll_scene_3d(GuestScene3D& out_scene, uint64_t& in_out_seq);

    // Synchronous headless execution (useful for automated tests and CLI replays).
    int run_sync(const SessionConfig& cfg);

private:
    void worker_main(SessionConfig cfg);
    void synthetic_worker_main();
    void on_vbl(uint64_t guest_ns);
    void on_audio(const int16_t* lr, size_t frames);

    static void static_vbl(uint64_t when);
    static void static_audio(const int16_t* lr, size_t frames);
    static int static_run_program(const std::string& path, const std::string& cmdline);

    std::mutex frame_mutex_;
    std::vector<uint8_t> frame_rgb_;
    int frame_width_ = 320;
    int frame_height_ = 240;
    uint64_t frame_seq_ = 0;
    GuestScene3D scene_3d_;
    uint64_t scene_3d_seq_ = 0;

    std::mutex state_mutex_;
    std::condition_variable state_cv_;
    std::atomic<bool> running_{false};
    std::atomic<bool> paused_{false};
    std::atomic<bool> stop_requested_{false};
    std::atomic<int> exit_code_{0};

    std::mutex audio_mutex_;
    AudioCallback audio_cb_;

    std::thread worker_;
    std::thread::id worker_tid_;
    bool realtime_pacing_ = true;
    bool clock_started_ = false;
    uint64_t guest0_ns_ = 0;
    int64_t host0_ns_ = 0;
};

}  // namespace hauzer

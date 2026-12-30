#include "hauzer_session.h"

#include "pf.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace fs = std::filesystem;

namespace hauzer {

namespace {

HostSession* g_active_session = nullptr;

uint32_t be32(const std::vector<uint8_t>& d, size_t o) {
    return (static_cast<uint32_t>(d[o]) << 24) |
           (static_cast<uint32_t>(d[o + 1]) << 16) |
           (static_cast<uint32_t>(d[o + 2]) << 8) |
           static_cast<uint32_t>(d[o + 3]);
}

uint32_t bl_target(const std::vector<uint8_t>& d, uint32_t at) {
    uint32_t w = be32(d, at);
    if ((w >> 24) != 0xEBu) return 0;
    int32_t off = static_cast<int32_t>(w << 8) >> 8;
    return at + 8u + static_cast<uint32_t>(off) * 4u;
}

int64_t steady_now_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

int run_aif_file(const std::string& path, const std::string& cmdline) {
    std::ifstream f(path, std::ios::binary);
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (d.size() < 0x100 || be32(d, 0x10) != 0xEF000011u) {
        std::fprintf(stderr, "hauzer_core: %s is not a valid AIF image\n", path.c_str());
        return 2;
    }
    uint32_t ro = be32(d, 0x14);
    uint32_t rw = be32(d, 0x18);
    uint32_t bss = be32(d, 0x20);
    uint32_t stub = bl_target(d, 0x04);
    if (!stub) stub = ro + rw;
    uint32_t entry = bl_target(d, 0x0C);
    int r = pf_run(d.data(), stub, ro + rw + bss, entry, d.size(),
                   cmdline.empty() ? nullptr : cmdline.c_str());
    if (g_pf_boot_failed) return 2;
    return r;
}

}  // namespace

HostSession::HostSession() = default;

HostSession::~HostSession() {
    stop();
}

void HostSession::set_audio_callback(AudioCallback cb) {
    std::lock_guard<std::mutex> lock(audio_mutex_);
    audio_cb_ = std::move(cb);
}

void HostSession::static_vbl(uint64_t when) {
    if (g_active_session) g_active_session->on_vbl(when);
}

void HostSession::static_audio(const int16_t* lr, size_t frames) {
    if (g_active_session) g_active_session->on_audio(lr, frames);
}

int HostSession::static_run_program(const std::string& path, const std::string& cmdline) {
    if (g_active_session && g_active_session->stop_requested_.load(std::memory_order_acquire)) {
        return 0;
    }
    return run_aif_file(path, cmdline);
}

void HostSession::on_audio(const int16_t* lr, size_t frames) {
    if (paused_.load(std::memory_order_acquire) || stop_requested_.load(std::memory_order_acquire)) {
        return;
    }
    std::lock_guard<std::mutex> lock(audio_mutex_);
    if (audio_cb_) audio_cb_(lr, frames);
}

void HostSession::on_vbl(uint64_t guest_ns) {
    // Cooperative stop: flush NVRAM and unwind the main guest worker cleanly.
    if (stop_requested_.load(std::memory_order_acquire)) {
        pf_pad_live(0);
        pf_nvram_written();
        if (std::this_thread::get_id() == worker_tid_) {
            throw PfExit{0};
        }
        return;
    }

    // Cooperative pause: wait until resumed or stopped, then re-anchor host clock.
    if (paused_.load(std::memory_order_acquire)) {
        pf_pad_live(0);
        pf_nvram_written();
        std::unique_lock<std::mutex> lock(state_mutex_);
        state_cv_.wait(lock, [this] {
            return !paused_.load(std::memory_order_acquire) ||
                   stop_requested_.load(std::memory_order_acquire);
        });
        clock_started_ = false;
        if (stop_requested_.load(std::memory_order_acquire)) {
            if (std::this_thread::get_id() == worker_tid_) {
                throw PfExit{0};
            }
            return;
        }
    }

    // Publish latest guest video field and live 3D room geometry snapshot.
    std::vector<uint8_t> rgb;
    int lines = 0;
    if (pf_display_field(rgb, lines) && lines > 0) {
        GuestScene3D captured;
        bool has_3d = capture_guest_3d_scene(captured);
        std::lock_guard<std::mutex> lock(frame_mutex_);
        frame_rgb_.swap(rgb);
        frame_width_ = 320;
        frame_height_ = lines;
        ++frame_seq_;
        if (has_3d) {
            scene_3d_.polys.swap(captured.polys);
            scene_3d_.seq = ++scene_3d_seq_;
        } else if (!scene_3d_.polys.empty()) {
            scene_3d_.polys.clear();
            scene_3d_.seq = ++scene_3d_seq_;
        }
    }

    if (!realtime_pacing_) return;

    int64_t now = steady_now_ns();
    if (!clock_started_) {
        clock_started_ = true;
        host0_ns_ = now;
        guest0_ns_ = guest_ns;
        return;
    }
    int64_t due = host0_ns_ + static_cast<int64_t>(guest_ns - guest0_ns_);
    if (due > now) {
        std::unique_lock<std::mutex> lock(state_mutex_);
        state_cv_.wait_until(lock,
                             std::chrono::steady_clock::time_point(std::chrono::nanoseconds(due)),
                             [this] {
                                 return stop_requested_.load(std::memory_order_acquire) ||
                                        paused_.load(std::memory_order_acquire);
                             });
    } else if (now - due > 100'000'000LL) {
        host0_ns_ = now;
        guest0_ns_ = guest_ns;
    }
}

void HostSession::synthetic_worker_main() {
    uint64_t tick = 0;
    const int w = 320;
    const int h = 240;
    std::vector<uint8_t> rgb(static_cast<size_t>(w * h * 3), 0);

    while (!stop_requested_.load(std::memory_order_acquire)) {
        if (paused_.load(std::memory_order_acquire)) {
            std::unique_lock<std::mutex> lock(state_mutex_);
            state_cv_.wait(lock, [this] {
                return !paused_.load(std::memory_order_acquire) ||
                       stop_requested_.load(std::memory_order_acquire);
            });
            continue;
        }

        // Moving 4:3 color-bar + sweeping reticle test pattern for XR/desktop bring-up.
        int bar_x = static_cast<int>((tick * 3) % w);
        int bar_y = static_cast<int>((tick * 2) % h);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                size_t idx = static_cast<size_t>(y * w + x) * 3;
                uint8_t r = static_cast<uint8_t>((x * 255) / w);
                uint8_t g = static_cast<uint8_t>((y * 255) / h);
                uint8_t b = static_cast<uint8_t>(((x + y + tick * 2) & 0xFF));
                if (std::abs(x - bar_x) < 4 || std::abs(y - bar_y) < 4) {
                    r = 255; g = 255; b = 255;
                }
                if (x < 4 || x >= w - 4 || y < 4 || y >= h - 4) {
                    r = 230; g = 180; b = 60;
                }
                rgb[idx + 0] = r;
                rgb[idx + 1] = g;
                rgb[idx + 2] = b;
            }
        }
        {
            std::lock_guard<std::mutex> lock(frame_mutex_);
            frame_rgb_ = rgb;
            frame_width_ = w;
            frame_height_ = h;
            ++frame_seq_;
        }
        ++tick;

        std::unique_lock<std::mutex> lock(state_mutex_);
        state_cv_.wait_for(lock, std::chrono::milliseconds(16), [this] {
            return stop_requested_.load(std::memory_order_acquire) ||
                   paused_.load(std::memory_order_acquire);
        });
    }
    exit_code_.store(0, std::memory_order_release);
    running_.store(false, std::memory_order_release);
}

void HostSession::worker_main(SessionConfig cfg) {
    worker_tid_ = std::this_thread::get_id();
    realtime_pacing_ = cfg.realtime_pacing;
    clock_started_ = false;

    g_active_session = this;
    g_pf_trace = cfg.trace_level;
    g_pf_lenient = cfg.lenient;
    g_pf_max_calls = cfg.max_calls;
    g_pf_wait_forever = cfg.wait_forever;
    g_pf_nvram_keep_blank = cfg.nvram_keep_blank;
    g_pf_display_vbl = &HostSession::static_vbl;
    g_pf_audio_out = &HostSession::static_audio;

    if (!cfg.nvram_dir.empty()) {
        std::error_code ec;
        fs::create_directories(cfg.nvram_dir, ec);
        pf_nvram_dir(cfg.nvram_dir.c_str());
    }
    if (!cfg.record_pad_path.empty()) {
        pf_pad_record_open(cfg.record_pad_path.c_str());
    }

    int rc = 0;
    try {
        if (cfg.boot_disc) {
            g_pf_disc_root = cfg.disc_root;
            rc = pf_shell_boot(&HostSession::static_run_program);
        } else {
            g_pf_disc_root = cfg.disc_root.empty()
                                 ? fs::path(cfg.program_path).parent_path().string()
                                 : cfg.disc_root;
            rc = run_aif_file(cfg.program_path, "");
        }
    } catch (const PfExit& e) {
        rc = e.code;
    }

    pf_pad_live(0);
    pf_pad_record_close();
    pf_nvram_written();
    g_pf_display_vbl = nullptr;
    g_pf_audio_out = nullptr;
    g_active_session = nullptr;

    exit_code_.store(rc, std::memory_order_release);
    running_.store(false, std::memory_order_release);
}

bool HostSession::start(const SessionConfig& cfg) {
    if (running_.load(std::memory_order_acquire)) return false;
    if (worker_.joinable()) {
        worker_.join();
    }
    stop_requested_.store(false, std::memory_order_release);
    paused_.store(false, std::memory_order_release);
    exit_code_.store(0, std::memory_order_release);
    running_.store(true, std::memory_order_release);

    if (cfg.synthetic_test_pattern) {
        worker_ = std::thread(&HostSession::synthetic_worker_main, this);
    } else {
        worker_ = std::thread(&HostSession::worker_main, this, cfg);
    }
    return true;
}

void HostSession::pause() {
    paused_.store(true, std::memory_order_release);
    state_cv_.notify_all();
}

void HostSession::resume() {
    paused_.store(false, std::memory_order_release);
    state_cv_.notify_all();
}

void HostSession::stop() {
    stop_requested_.store(true, std::memory_order_release);
    paused_.store(false, std::memory_order_release);
    state_cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
    running_.store(false, std::memory_order_release);
}

void HostSession::set_pad_bits(uint32_t bits) {
    if (!stop_requested_.load(std::memory_order_acquire) &&
        !paused_.load(std::memory_order_acquire)) {
        pf_pad_live(bits);
    }
}

bool HostSession::poll_frame(std::vector<uint8_t>& out_rgb, int& out_width, int& out_height, uint64_t& in_out_seq) {
    std::lock_guard<std::mutex> lock(frame_mutex_);
    if (frame_seq_ == in_out_seq || frame_rgb_.empty()) return false;
    out_rgb = frame_rgb_;
    out_width = frame_width_;
    out_height = frame_height_;
    in_out_seq = frame_seq_;
    return true;
}

bool HostSession::poll_scene_3d(GuestScene3D& out_scene, uint64_t& in_out_seq) {
    std::lock_guard<std::mutex> lock(frame_mutex_);
    if (scene_3d_seq_ == in_out_seq) return false;
    out_scene = scene_3d_;
    in_out_seq = scene_3d_seq_;
    return true;
}

int HostSession::run_sync(const SessionConfig& cfg) {
    if (!start(cfg)) return 2;
    if (worker_.joinable()) worker_.join();
    return exit_code();
}

}  // namespace hauzer

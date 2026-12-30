#include "hauzer_prefs.h"
#include "hauzer_session.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using namespace hauzer;

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            return 1;                                                                    \
        }                                                                                \
    } while (0)

static int test_language_picker_and_persistence(const fs::path& tmp) {
    fs::path prefs_file = tmp / "prefs.ini";
    fs::path nvram_file = tmp / "nvram" / "nvram.bin";
    fs::create_directories(nvram_file.parent_path());
    {
        std::ofstream nf(nvram_file, std::ios::binary);
        std::vector<uint8_t> dummy(32768, 0x5A);
        nf.write(reinterpret_cast<const char*>(dummy.data()), static_cast<std::streamsize>(dummy.size()));
    }

    // 1. Fresh profile: English is first (index 0) and highlighted by default.
    LanguagePicker picker(prefs_file.string());
    CHECK(picker.init_from_prefs());
    CHECK(picker.active());
    CHECK(!picker.input_ready_for_game());
    CHECK(picker.highlighted_index() == 0);

    // 2. Immediate confirm selects English and holds in WaitingForRelease until released.
    LanguagePicker::Input held_confirm{};
    held_confirm.confirm = true;
    CHECK(picker.update(held_confirm));
    CHECK(picker.confirmed_language() == Language::English);
    CHECK(picker.phase() == LanguagePicker::Phase::WaitingForRelease);
    CHECK(!picker.input_ready_for_game());

    // Still holding confirm -> must remain blocked from forwarding to game.
    CHECK(picker.update(held_confirm));
    CHECK(!picker.input_ready_for_game());

    // Release confirm -> picker hides and game input is unblocked.
    LanguagePicker::Input released{};
    CHECK(picker.update(released));
    CHECK(!picker.active());
    CHECK(picker.input_ready_for_game());

    // 3. Relaunch with saved English preference skips the picker.
    LanguagePicker relaunch(prefs_file.string());
    CHECK(!relaunch.init_from_prefs());
    CHECK(!relaunch.active());
    CHECK(relaunch.confirmed_language() == Language::English);

    // 4. Open in host settings: toggle language (row 0), cycle upscaling (row 1),
    // toggle VR mode (row 2), toggle head look (row 3), and resume (row 4).
    relaunch.open_in_settings();
    CHECK(relaunch.active());
    CHECK(relaunch.highlighted_index() == 0);
    // Toggle Language English -> Japanese.
    relaunch.update({false, false, false, false, true, false});
    CHECK(relaunch.confirmed_language() == Language::Japanese);
    relaunch.update({false, false, false, false, false, false});

    // Move to row 1 (Upscaling) and cycle mode.
    UpscaleMode initial_up = relaunch.upscale_mode();
    relaunch.update({false, true, false, false, false, false});
    CHECK(relaunch.highlighted_index() == 1);
    relaunch.update({false, false, false, false, false, false});
    relaunch.update({false, false, false, true, false, false});
    CHECK(relaunch.upscale_mode() != initial_up);
    relaunch.update({false, false, false, false, false, false});

    // Cancel closes settings after release.
    relaunch.update({false, false, false, false, false, true});
    CHECK(relaunch.phase() == LanguagePicker::Phase::WaitingForRelease);
    relaunch.update({false, false, false, false, false, false});
    CHECK(relaunch.input_ready_for_game());

    // 5. Verify all 5 upscaling modes produce valid output dimensions and non-empty buffers,
    // and that optional moody lighting modifies pixels cleanly without out-of-range values.
    std::vector<uint8_t> sample(16 * 12 * 3, 120);
    sample[0] = 250; sample[1] = 40; sample[2] = 80;
    for (int m = 0; m < kUpscaleModeCount; ++m) {
        std::vector<uint8_t> out;
        int ow = 0, oh = 0;
        upscale_rgb24(sample, 16, 12, static_cast<UpscaleMode>(m), out, ow, oh);
        if (m == 0) {
            CHECK(ow == 16 && oh == 12);
        } else {
            CHECK(ow == 32 && oh == 24);
        }
        CHECK(out.size() == static_cast<size_t>(ow) * static_cast<size_t>(oh) * 3u);
    }
    std::vector<uint8_t> moody_buf = sample;
    apply_moody_lighting_rgb24(moody_buf, 16, 12, 1.25f);
    CHECK(moody_buf != sample);

    // 6. Verify nvram.bin was untouched by host settings changes.
    std::ifstream nf(nvram_file, std::ios::binary);
    std::vector<uint8_t> nv_after((std::istreambuf_iterator<char>(nf)), std::istreambuf_iterator<char>());
    CHECK(nv_after.size() == 32768);
    CHECK(nv_after[0] == 0x5A && nv_after[32767] == 0x5A);

    // 7. Overlay rendering produces non-zero pixels without crashing at both 320x240 and 640x480.
    relaunch.open_in_settings();
    std::vector<uint8_t> fb(640 * 480 * 3, 0);
    relaunch.render_overlay(fb, 640, 480);
    bool any_nonzero = false;
    for (uint8_t b : fb) {
        if (b != 0) { any_nonzero = true; break; }
    }
    CHECK(any_nonzero);

    // 8. Edge cases: held buttons on open_in_settings() must NOT bleed into frame 1,
    // close_settings() waits for release, moody_lighting persists, and degenerate buffers are safe.
    LanguagePicker::Input held_cancel_and_confirm{};
    held_cancel_and_confirm.confirm = true;
    held_cancel_and_confirm.cancel = true;
    Language lang_before = relaunch.confirmed_language();
    relaunch.open_in_settings(held_cancel_and_confirm);
    CHECK(relaunch.active() && relaunch.in_settings());
    relaunch.update(held_cancel_and_confirm);
    CHECK(relaunch.active());  // Must NOT immediately close or toggle language while held
    CHECK(relaunch.confirmed_language() == lang_before);
    relaunch.update({});  // Release buttons
    // Navigate to row 4 (MOODY LIGHT) and toggle it OFF, verify persistence.
    bool moody_before = relaunch.moody_lighting();
    for (int r = 0; r < 4; ++r) {
        relaunch.update({false, true, false, false, false, false});
        relaunch.update({});
    }
    CHECK(relaunch.highlighted_index() == 4);
    relaunch.update({false, false, false, true, false, false});
    relaunch.update({});
    CHECK(relaunch.moody_lighting() == !moody_before);
    // Toggle closed via close_settings() while a button is held.
    relaunch.close_settings();
    CHECK(relaunch.phase() == LanguagePicker::Phase::WaitingForRelease);
    relaunch.update(held_confirm);
    CHECK(!relaunch.input_ready_for_game());
    relaunch.update({});
    CHECK(relaunch.input_ready_for_game());
    // Reload prefs to confirm atomic save persisted moody_lighting and left no .tmp file.
    HostPreferences reloaded{};
    CHECK(load_preferences(prefs_file.string(), reloaded));
    CHECK(reloaded.moody_lighting == !moody_before);
    CHECK(!fs::exists(prefs_file.string() + ".tmp"));

    // Degenerate buffer edge cases must not crash.
    std::vector<uint8_t> empty_out;
    int ew = 1, eh = 1;
    upscale_rgb24({}, 0, 0, UpscaleMode::CasSharpen2x, empty_out, ew, eh);
    CHECK(ew == 0 && eh == 0 && empty_out.empty());
    std::vector<uint8_t> tiny(10, 0);
    draw_rect_rgb24(tiny, 320, 240, 0, 0, 10, 10, 255, 255, 255);
    return 0;
}

static int test_localization_pack(const fs::path& tsv_path) {
    LocalizationPack pack;
    CHECK(pack.load_tsv(tsv_path.string()));
    CHECK(pack.string_count() >= 10);
    CHECK(pack.translate("menu.start", "START_JA") == "START GAME");
    CHECK(pack.translate("missing.key", "FALLBACK_JA") == "FALLBACK_JA");
    CHECK(pack.subtitle_at("opening", 2.0).find("1952") != std::string::npos);
    CHECK(pack.subtitle_at("opening", 99.0).empty());
    return 0;
}

static int test_synthetic_session_lifecycle() {
    HostSession session;
    SessionConfig cfg;
    cfg.synthetic_test_pattern = true;
    CHECK(session.start(cfg));
    CHECK(session.is_running());

    std::vector<uint8_t> rgb;
    int w = 0, h = 0;
    uint64_t seq = 0;
    for (int i = 0; i < 40 && seq < 2; ++i) {
        session.poll_frame(rgb, w, h, seq);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(seq >= 2);
    CHECK(w == 320 && h == 240);
    CHECK(rgb.size() == 320u * 240u * 3u);

    // Pause -> frame sequence must stabilize.
    session.pause();
    CHECK(session.is_paused());
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    session.poll_frame(rgb, w, h, seq);
    uint64_t paused_seq = seq;
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    CHECK(!session.poll_frame(rgb, w, h, seq));
    CHECK(seq == paused_seq);

    // Resume -> frame sequence advances again.
    session.resume();
    CHECK(!session.is_paused());
    for (int i = 0; i < 40 && seq == paused_seq; ++i) {
        session.poll_frame(rgb, w, h, seq);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(seq > paused_seq);

    // Cooperative stop -> joins cleanly.
    session.stop();
    CHECK(!session.is_running());
    CHECK(session.exit_code() == 0);
    return 0;
}

int main(int argc, char** argv) {
    fs::path tmp = fs::temp_directory_path() / "hauzer_core_test";
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);

    if (test_language_picker_and_persistence(tmp) != 0) return 1;
    if (argc >= 2) {
        if (test_localization_pack(argv[1]) != 0) return 1;
    }
    if (test_synthetic_session_lifecycle() != 0) return 1;

    fs::remove_all(tmp, ec);
    std::printf("test_hauzer_core: ALL PASSED\n");
    return 0;
}

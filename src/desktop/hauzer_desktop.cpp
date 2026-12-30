#include "hauzer_prefs.h"
#include "hauzer_session.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

using namespace hauzer;

uint32_t keyboard_pad() {
    static const struct { SDL_Scancode key; uint32_t bit; } kKeys[] = {
        {SDL_SCANCODE_UP, PAD_UP}, {SDL_SCANCODE_DOWN, PAD_DOWN},
        {SDL_SCANCODE_LEFT, PAD_LEFT}, {SDL_SCANCODE_RIGHT, PAD_RIGHT},
        {SDL_SCANCODE_Z, PAD_A}, {SDL_SCANCODE_X, PAD_B},
        {SDL_SCANCODE_C, PAD_C}, {SDL_SCANCODE_RETURN, PAD_P},
        {SDL_SCANCODE_BACKSPACE, PAD_X}, {SDL_SCANCODE_Q, PAD_L},
        {SDL_SCANCODE_W, PAD_R},
    };
    const bool* k = SDL_GetKeyboardState(nullptr);
    uint32_t bits = 0;
    for (const auto& m : kKeys) {
        if (k[m.key]) bits |= m.bit;
    }
    return bits;
}

uint32_t gamepad_pad(SDL_Gamepad* g) {
    if (!g) return 0;
    static const struct { SDL_GamepadButton button; uint32_t bit; } kButtons[] = {
        {SDL_GAMEPAD_BUTTON_DPAD_UP, PAD_UP},
        {SDL_GAMEPAD_BUTTON_DPAD_DOWN, PAD_DOWN},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, PAD_LEFT},
        {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PAD_RIGHT},
        {SDL_GAMEPAD_BUTTON_SOUTH, PAD_A},
        {SDL_GAMEPAD_BUTTON_EAST, PAD_B},
        {SDL_GAMEPAD_BUTTON_WEST, PAD_C},
        {SDL_GAMEPAD_BUTTON_START, PAD_P},
        {SDL_GAMEPAD_BUTTON_BACK, PAD_X},
        {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PAD_L},
        {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_R},
    };
    uint32_t bits = 0;
    for (const auto& m : kButtons) {
        if (SDL_GetGamepadButton(g, m.button)) bits |= m.bit;
    }
    const int kDead = 16000;
    int x = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX);
    int y = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY);
    if (x < -kDead) bits |= PAD_LEFT;
    if (x > kDead) bits |= PAD_RIGHT;
    if (y < -kDead) bits |= PAD_UP;
    if (y > kDead) bits |= PAD_DOWN;
    return bits;
}

}  // namespace

int main(int argc, char** argv) {
    SessionConfig cfg;
    cfg.boot_disc = true;
    cfg.trace_level = 0;
    cfg.wait_forever = true;
    cfg.realtime_pacing = true;

    std::string prefs_override_dir;
    std::string nvram_override_dir;
    std::string localization_path;
    int smoke_frames = 0;

    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--disc") && i + 1 < argc) {
            cfg.disc_root = argv[++i];
            cfg.boot_disc = true;
        } else if (!std::strcmp(argv[i], "--program") && i + 1 < argc) {
            cfg.program_path = argv[++i];
            cfg.boot_disc = false;
        } else if (!std::strcmp(argv[i], "--nvram") && i + 1 < argc) {
            nvram_override_dir = argv[++i];
        } else if (!std::strcmp(argv[i], "--prefs") && i + 1 < argc) {
            prefs_override_dir = argv[++i];
        } else if (!std::strcmp(argv[i], "--record") && i + 1 < argc) {
            cfg.record_pad_path = argv[++i];
        } else if (!std::strcmp(argv[i], "--trace") && i + 1 < argc) {
            cfg.trace_level = std::atoi(argv[++i]);
        } else if (!std::strcmp(argv[i], "--max-calls") && i + 1 < argc) {
            cfg.max_calls = std::strtoull(argv[++i], nullptr, 0);
        } else if (!std::strcmp(argv[i], "--synthetic")) {
            cfg.synthetic_test_pattern = true;
        } else if (!std::strcmp(argv[i], "--smoke-frames") && i + 1 < argc) {
            smoke_frames = std::atoi(argv[++i]);
        } else if (!std::strcmp(argv[i], "--localization") && i + 1 < argc) {
            localization_path = argv[++i];
        } else if (!std::strcmp(argv[i], "--help") || !std::strcmp(argv[i], "-h")) {
            std::printf("usage: hauzer_desktop [--disc DIR | --program AIF | --synthetic]\n"
                        "                      [--nvram DIR] [--prefs DIR] [--localization TSV]\n"
                        "                      [--record FILE] [--trace N] [--max-calls N]\n"
                        "                      [--smoke-frames N]\n");
            return 0;
        }
    }

    if (!cfg.synthetic_test_pattern && cfg.disc_root.empty() && cfg.program_path.empty()) {
        std::fprintf(stderr, "hauzer_desktop: pass --disc DIR, --program AIF, or --synthetic\n");
        return 2;
    }

    cfg.nvram_dir = default_nvram_dir(nvram_override_dir);
    std::string prefs_path = default_prefs_path(prefs_override_dir);

    LanguagePicker picker(prefs_path);
    picker.init_from_prefs();

    LocalizationPack loc_pack;
    if (!localization_path.empty()) {
        loc_pack.load_tsv(localization_path);
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        std::fprintf(stderr, "hauzer_desktop: SDL_Init failed: %s\n", SDL_GetError());
        return 2;
    }

    SDL_AudioStream* audio = nullptr;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        const SDL_AudioSpec spec = {SDL_AUDIO_S16, 2, 44100};
        audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (audio) {
            SDL_ResumeAudioStreamDevice(audio);
        }
    }

    SDL_Window* win = nullptr;
    SDL_Renderer* ren = nullptr;
    if (!SDL_CreateWindowAndRenderer("Doctor Hauzer", 960, 720, SDL_WINDOW_RESIZABLE, &win, &ren)) {
        std::fprintf(stderr, "hauzer_desktop: window failed: %s\n", SDL_GetError());
        if (audio) SDL_DestroyAudioStream(audio);
        SDL_Quit();
        return 2;
    }

    HostSession session;
    if (audio) {
        bool primed = false;
        session.set_audio_callback([audio, primed](const int16_t* lr, size_t frames) mutable {
            if (!primed) {
                primed = true;
                static const int16_t quiet[2 * 2646] = {};
                SDL_PutAudioStreamData(audio, quiet, sizeof(quiet));
            }
            if (SDL_GetAudioStreamQueued(audio) > 44100 * 4 / 2) {
                SDL_ClearAudioStream(audio);
            }
            SDL_PutAudioStreamData(audio, lr, static_cast<int>(frames * 4));
        });
    }

    // Start the guest only after first-launch language selection finishes, or immediately
    // if a language preference is already saved.
    bool session_started = false;
    if (!picker.active()) {
        session.start(cfg);
        session_started = true;
    }

    SDL_Texture* tex = nullptr;
    int tex_w = 0, tex_h = 0;
    uint64_t shown_seq = 0;
    SDL_Gamepad* pad = nullptr;

    std::vector<uint8_t> guest_rgb(320 * 240 * 3, 0);
    int guest_w = 320, guest_h = 240;
    std::vector<uint8_t> display_rgb;

    bool quit = false;
    bool prev_f2 = false;
    bool prev_picker_active = picker.active();
    UpscaleMode last_upscale = picker.upscale_mode();
    bool last_moody = picker.moody_lighting();
    int presented_frames = 0;

    while (!quit) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) {
                quit = true;
            } else if (e.type == SDL_EVENT_GAMEPAD_ADDED && !pad) {
                pad = SDL_OpenGamepad(e.gdevice.which);
            } else if (e.type == SDL_EVENT_GAMEPAD_REMOVED && pad &&
                       SDL_GetGamepadID(pad) == e.gdevice.which) {
                SDL_CloseGamepad(pad);
                pad = nullptr;
            }
        }

        const bool* keys = SDL_GetKeyboardState(nullptr);
        bool gamepad_l3_r3 = pad &&
            SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_LEFT_STICK) &&
            SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_STICK);
        uint32_t raw_bits = keyboard_pad() | gamepad_pad(pad);

        LanguagePicker::Input picker_in;
        picker_in.up = (raw_bits & PAD_UP) != 0;
        picker_in.down = (raw_bits & PAD_DOWN) != 0;
        picker_in.left = (raw_bits & PAD_LEFT) != 0;
        picker_in.right = (raw_bits & PAD_RIGHT) != 0;
        picker_in.confirm = (raw_bits & (PAD_A | PAD_P)) != 0;
        picker_in.cancel = (raw_bits & (PAD_B | PAD_X)) != 0;

        bool menu_chord = keys[SDL_SCANCODE_F2] || gamepad_l3_r3;
        if (menu_chord && !prev_f2) {
            if (!picker.active()) {
                picker.open_in_settings(picker_in);
                if (session_started) session.pause();
            } else if (picker.in_settings()) {
                picker.close_settings();
            }
        }
        prev_f2 = menu_chord;

        if (picker.active()) {
            picker.update(picker_in);

            if (session_started) session.set_pad_bits(0);

            if (picker.input_ready_for_game()) {
                if (!session_started) {
                    session.start(cfg);
                    session_started = true;
                } else if (session.is_paused()) {
                    session.resume();
                }
            }
        } else {
            if (session_started) {
                session.set_pad_bits(raw_bits);
                if (!session.is_running()) quit = true;
            }
        }

        bool dirty = (picker.active() != prev_picker_active) ||
                     (picker.upscale_mode() != last_upscale) ||
                     (picker.moody_lighting() != last_moody);
        prev_picker_active = picker.active();
        last_upscale = picker.upscale_mode();
        last_moody = picker.moody_lighting();

        if (session_started && session.poll_frame(guest_rgb, guest_w, guest_h, shown_seq)) {
            dirty = true;
        }
        if (picker.active()) {
            dirty = true;
        }

        if (dirty || !tex) {
            int out_w = guest_w, out_h = guest_h;
            upscale_rgb24(guest_rgb, guest_w, guest_h, picker.upscale_mode(), display_rgb, out_w, out_h);
            if (out_w > 0 && out_h > 0 && !display_rgb.empty()) {
                if (picker.moody_lighting() && !picker.active()) {
                    apply_moody_lighting_rgb24(display_rgb, out_w, out_h,
                                               static_cast<float>(SDL_GetTicks()) * 0.001f);
                }
                if (picker.active()) {
                    picker.render_overlay(display_rgb, out_w, out_h);
                }
                if (out_w != tex_w || out_h != tex_h || !tex) {
                    if (tex) SDL_DestroyTexture(tex);
                    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB24, SDL_TEXTUREACCESS_STREAMING,
                                            out_w, out_h);
                    if (tex) {
                        SDL_SetTextureScaleMode(tex, picker.upscale_mode() == UpscaleMode::Off
                                                         ? SDL_SCALEMODE_NEAREST
                                                         : SDL_SCALEMODE_LINEAR);
                        SDL_SetRenderLogicalPresentation(ren, out_w, out_h,
                                                         SDL_LOGICAL_PRESENTATION_LETTERBOX);
                        tex_w = out_w;
                        tex_h = out_h;
                    }
                }
                if (tex) {
                    SDL_UpdateTexture(tex, nullptr, display_rgb.data(), out_w * 3);
                    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
                    SDL_RenderClear(ren);
                    SDL_RenderTexture(ren, tex, nullptr, nullptr);
                    SDL_RenderPresent(ren);
                    ++presented_frames;
                }
            }
        }

        if (smoke_frames > 0 && presented_frames >= smoke_frames) {
            quit = true;
        }
        SDL_WaitEventTimeout(nullptr, 4);
    }

    if (session_started) {
        session.stop();
    }
    if (pad) SDL_CloseGamepad(pad);
    if (tex) SDL_DestroyTexture(tex);
    if (audio) SDL_DestroyAudioStream(audio);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return session.exit_code();
}

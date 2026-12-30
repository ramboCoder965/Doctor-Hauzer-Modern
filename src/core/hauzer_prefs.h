#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace hauzer {

enum class Language {
    Unset = 0,
    English = 1,
    Japanese = 2,
};

struct HostPreferences {
    Language language = Language::Unset;
    bool quad_layer_preferred = true;
};

// Platform-appropriate default paths (overridable by CLI or Android Activity).
std::string default_prefs_path(const std::string& override_dir = "");
std::string default_nvram_dir(const std::string& override_dir = "");

bool load_preferences(const std::string& path, HostPreferences& out);
bool save_preferences(const std::string& path, const HostPreferences& prefs);

// First-launch and in-settings language picker state machine.
// Rules:
// - Lists English first (index 0) and highlights it by default, with Japanese (index 1) second.
// - An immediate confirm selects English.
// - Consumes the confirm input and waits for all picker buttons to be released before
//   forwarding controls to the guest game.
// - Saves the choice in host preferences independently of game saves (nvram.bin).
class LanguagePicker {
public:
    enum class Phase {
        Hidden,
        Selecting,
        WaitingForRelease,
    };

    struct Input {
        bool up = false;
        bool down = false;
        bool confirm = false;
        bool cancel = false;
    };

    explicit LanguagePicker(const std::string& prefs_path);

    // Returns true if the first-launch picker was activated (no saved preference yet).
    bool init_from_prefs();
    void open_in_settings();

    // Advance one host frame. Returns true if the picker consumed input (do NOT forward to game).
    bool update(const Input& in);

    Phase phase() const { return phase_; }
    bool active() const { return phase_ != Phase::Hidden; }
    bool input_ready_for_game() const { return phase_ == Phase::Hidden; }
    int highlighted_index() const { return selected_index_; }
    Language confirmed_language() const { return prefs_.language; }
    const HostPreferences& prefs() const { return prefs_; }

    // Render the picker overlay directly onto an RGB24 framebuffer (e.g. 320x240).
    void render_overlay(std::vector<uint8_t>& rgb, int width, int height) const;

private:
    std::string prefs_path_;
    HostPreferences prefs_;
    Phase phase_ = Phase::Hidden;
    int selected_index_ = 0;  // 0 = English (default), 1 = Japanese
    bool prev_up_ = false;
    bool prev_down_ = false;
    bool prev_confirm_ = false;
    bool prev_cancel_ = false;
    bool in_settings_ = false;
};

struct TimedSubtitle {
    double start_sec = 0.0;
    double end_sec = 0.0;
    std::string text;
};

// Optional English localization resource pack with Japanese fallback.
class LocalizationPack {
public:
    bool load_tsv(const std::string& path);
    std::string translate(const std::string& key, const std::string& japanese_fallback) const;
    std::string subtitle_at(const std::string& stream_id, double elapsed_sec) const;
    size_t string_count() const { return strings_.size(); }
    size_t subtitle_count() const { return subtitles_.size(); }

private:
    std::map<std::string, std::string> strings_;
    std::map<std::string, std::vector<TimedSubtitle>> subtitles_;
};

// Crisp 8x8 ASCII bitmap renderer for overlays on RGB24 virtual screen buffers.
void draw_rect_rgb24(std::vector<uint8_t>& rgb, int width, int height,
                     int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b);
void draw_text_rgb24(std::vector<uint8_t>& rgb, int width, int height,
                     int x, int y, const std::string& text,
                     uint8_t r, uint8_t g, uint8_t b, int scale = 1);

}  // namespace hauzer

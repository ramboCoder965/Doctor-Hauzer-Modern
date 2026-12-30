#include "hauzer_prefs.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace hauzer {

namespace {

std::string env_or_empty(const char* name) {
    const char* v = std::getenv(name);
    return v ? std::string(v) : std::string();
}

// Compact 8x8 monochrome bitmap font for printable ASCII (0x20..0x7E) plus a
// small set of stylized glyph markers for the Japanese option label.
struct Glyph8x8 {
    uint8_t rows[8];
};

Glyph8x8 ascii_glyph(char ch) {
    switch (ch) {
        case 'A': case 'a': return {{0x18,0x3C,0x66,0x66,0x7E,0x66,0x66,0x00}};
        case 'B': case 'b': return {{0x7C,0x66,0x66,0x7C,0x66,0x66,0x7C,0x00}};
        case 'C': case 'c': return {{0x3C,0x66,0x60,0x60,0x60,0x66,0x3C,0x00}};
        case 'D': case 'd': return {{0x78,0x6C,0x66,0x66,0x66,0x6C,0x78,0x00}};
        case 'E': case 'e': return {{0x7E,0x60,0x60,0x78,0x60,0x60,0x7E,0x00}};
        case 'F': case 'f': return {{0x7E,0x60,0x60,0x78,0x60,0x60,0x60,0x00}};
        case 'G': case 'g': return {{0x3C,0x66,0x60,0x6E,0x66,0x66,0x3E,0x00}};
        case 'H': case 'h': return {{0x66,0x66,0x66,0x7E,0x66,0x66,0x66,0x00}};
        case 'I': case 'i': return {{0x3C,0x18,0x18,0x18,0x18,0x18,0x3C,0x00}};
        case 'J': case 'j': return {{0x1E,0x0C,0x0C,0x0C,0x6C,0x6C,0x38,0x00}};
        case 'K': case 'k': return {{0x66,0x6C,0x78,0x70,0x78,0x6C,0x66,0x00}};
        case 'L': case 'l': return {{0x60,0x60,0x60,0x60,0x60,0x60,0x7E,0x00}};
        case 'M': case 'm': return {{0x63,0x77,0x7F,0x6B,0x63,0x63,0x63,0x00}};
        case 'N': case 'n': return {{0x66,0x76,0x7E,0x7E,0x6E,0x66,0x66,0x00}};
        case 'O': case 'o': return {{0x3C,0x66,0x66,0x66,0x66,0x66,0x3C,0x00}};
        case 'P': case 'p': return {{0x7C,0x66,0x66,0x7C,0x60,0x60,0x60,0x00}};
        case 'Q': case 'q': return {{0x3C,0x66,0x66,0x66,0x6A,0x6C,0x36,0x00}};
        case 'R': case 'r': return {{0x7C,0x66,0x66,0x7C,0x6C,0x66,0x66,0x00}};
        case 'S': case 's': return {{0x3C,0x66,0x60,0x3C,0x06,0x66,0x3C,0x00}};
        case 'T': case 't': return {{0x7E,0x18,0x18,0x18,0x18,0x18,0x18,0x00}};
        case 'U': case 'u': return {{0x66,0x66,0x66,0x66,0x66,0x66,0x3C,0x00}};
        case 'V': case 'v': return {{0x66,0x66,0x66,0x66,0x66,0x3C,0x18,0x00}};
        case 'W': case 'w': return {{0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00}};
        case 'X': case 'x': return {{0x66,0x66,0x3C,0x18,0x3C,0x66,0x66,0x00}};
        case 'Y': case 'y': return {{0x66,0x66,0x66,0x3C,0x18,0x18,0x18,0x00}};
        case 'Z': case 'z': return {{0x7E,0x06,0x0C,0x18,0x30,0x60,0x7E,0x00}};
        case '0': return {{0x3C,0x66,0x6E,0x76,0x66,0x66,0x3C,0x00}};
        case '1': return {{0x18,0x38,0x18,0x18,0x18,0x18,0x7E,0x00}};
        case '2': return {{0x3C,0x66,0x06,0x1C,0x30,0x60,0x7E,0x00}};
        case '3': return {{0x3C,0x66,0x06,0x1C,0x06,0x66,0x3C,0x00}};
        case '4': return {{0x0C,0x1C,0x3C,0x6C,0x7E,0x0C,0x0C,0x00}};
        case '5': return {{0x7E,0x60,0x7C,0x06,0x06,0x66,0x3C,0x00}};
        case '6': return {{0x3C,0x60,0x7C,0x66,0x66,0x66,0x3C,0x00}};
        case '7': return {{0x7E,0x06,0x0C,0x18,0x18,0x18,0x18,0x00}};
        case '8': return {{0x3C,0x66,0x66,0x3C,0x66,0x66,0x3C,0x00}};
        case '9': return {{0x3C,0x66,0x66,0x3E,0x06,0x0C,0x38,0x00}};
        case '>': return {{0x60,0x30,0x18,0x0C,0x18,0x30,0x60,0x00}};
        case '<': return {{0x0C,0x18,0x30,0x60,0x30,0x18,0x0C,0x00}};
        case ':': return {{0x00,0x18,0x18,0x00,0x18,0x18,0x00,0x00}};
        case '.': return {{0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00}};
        case ',': return {{0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x30}};
        case '-': return {{0x00,0x00,0x00,0x7E,0x00,0x00,0x00,0x00}};
        case '/': return {{0x02,0x06,0x0C,0x18,0x30,0x60,0x40,0x00}};
        case '(': return {{0x0C,0x18,0x30,0x30,0x30,0x18,0x0C,0x00}};
        case ')': return {{0x30,0x18,0x0C,0x0C,0x0C,0x18,0x30,0x00}};
        case '[': return {{0x3C,0x30,0x30,0x30,0x30,0x30,0x3C,0x00}};
        case ']': return {{0x3C,0x0C,0x0C,0x0C,0x0C,0x0C,0x3C,0x00}};
        case '!': return {{0x18,0x18,0x18,0x18,0x18,0x00,0x18,0x00}};
        case '?': return {{0x3C,0x66,0x06,0x1C,0x18,0x00,0x18,0x00}};
        default:  return {{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}};
    }
}

}  // namespace

std::string default_prefs_path(const std::string& override_dir) {
    if (!override_dir.empty()) {
        return (fs::path(override_dir) / "prefs.ini").string();
    }
#ifdef _WIN32
    std::string base = env_or_empty("APPDATA");
    if (base.empty()) base = ".";
    return (fs::path(base) / "DoctorHauzer" / "prefs.ini").string();
#else
    std::string base = env_or_empty("XDG_CONFIG_HOME");
    if (base.empty()) {
        std::string home = env_or_empty("HOME");
        base = home.empty() ? "." : (fs::path(home) / ".config").string();
    }
    return (fs::path(base) / "DoctorHauzer" / "prefs.ini").string();
#endif
}

std::string default_nvram_dir(const std::string& override_dir) {
    if (!override_dir.empty()) return override_dir;
#ifdef _WIN32
    std::string base = env_or_empty("APPDATA");
    if (base.empty()) base = ".";
    return (fs::path(base) / "DoctorHauzer" / "nvram").string();
#else
    std::string base = env_or_empty("XDG_DATA_HOME");
    if (base.empty()) {
        std::string home = env_or_empty("HOME");
        base = home.empty() ? "." : (fs::path(home) / ".local" / "share").string();
    }
    return (fs::path(base) / "DoctorHauzer" / "nvram").string();
#endif
}

bool load_preferences(const std::string& path, HostPreferences& out) {
    std::ifstream in(path);
    if (!in) return false;
    std::string line;
    while (std::getline(in, line)) {
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        while (!v.empty() && (v.back() == '\r' || v.back() == '\n')) v.pop_back();
        if (k == "language") {
            if (v == "en") out.language = Language::English;
            else if (v == "ja") out.language = Language::Japanese;
            else out.language = Language::Unset;
        } else if (k == "upscale_mode") {
            out.upscale_mode = upscale_mode_from_id(v);
        } else if (k == "vr_mode") {
            if (v == "quad") out.vr_mode = VrDisplayMode::CinemaQuad;
            else if (v == "curved" || v == "immersive") out.vr_mode = VrDisplayMode::ImmersiveCurved;
            else out.vr_mode = VrDisplayMode::Stereo3D;
        } else if (k == "vr_head_look") {
            out.vr_head_look = (v != "0" && v != "false");
        } else if (k == "moody_lighting" || k == "dynamic_lighting") {
            out.moody_lighting = (v != "0" && v != "false");
        } else if (k == "quad_layer_preferred") {
            out.quad_layer_preferred = (v != "0" && v != "false");
        }
    }
    return true;
}

bool save_preferences(const std::string& path, const HostPreferences& prefs) {
    fs::path p(path);
    if (p.has_parent_path()) {
        std::error_code ec;
        fs::create_directories(p.parent_path(), ec);
    }
    const char* lang = "unset";
    if (prefs.language == Language::English) lang = "en";
    else if (prefs.language == Language::Japanese) lang = "ja";
    const char* vrm = "stereo3d";
    if (prefs.vr_mode == VrDisplayMode::ImmersiveCurved) vrm = "curved";
    else if (prefs.vr_mode == VrDisplayMode::CinemaQuad) vrm = "quad";

    std::string tmp_path = path + ".tmp";
    {
        std::ofstream out(tmp_path, std::ios::trunc);
        if (!out) return false;
        out << "language=" << lang << "\n";
        out << "upscale_mode=" << upscale_mode_id(prefs.upscale_mode) << "\n";
        out << "vr_mode=" << vrm << "\n";
        out << "vr_head_look=" << (prefs.vr_head_look ? "1" : "0") << "\n";
        out << "moody_lighting=" << (prefs.moody_lighting ? "1" : "0") << "\n";
        out << "quad_layer_preferred=" << (prefs.quad_layer_preferred ? "1" : "0") << "\n";
        out.flush();
        if (!out) return false;
    }
    std::error_code ec;
    fs::rename(tmp_path, path, ec);
    if (ec) {
        // Fallback for filesystems where rename over existing fails.
        std::ofstream out(path, std::ios::trunc);
        if (!out) return false;
        out << "language=" << lang << "\n";
        out << "upscale_mode=" << upscale_mode_id(prefs.upscale_mode) << "\n";
        out << "vr_mode=" << vrm << "\n";
        out << "vr_head_look=" << (prefs.vr_head_look ? "1" : "0") << "\n";
        out << "moody_lighting=" << (prefs.moody_lighting ? "1" : "0") << "\n";
        out << "quad_layer_preferred=" << (prefs.quad_layer_preferred ? "1" : "0") << "\n";
        fs::remove(tmp_path, ec);
        return static_cast<bool>(out);
    }
    return true;
}

LanguagePicker::LanguagePicker(const std::string& prefs_path) : prefs_path_(prefs_path) {}

bool LanguagePicker::init_from_prefs() {
    load_preferences(prefs_path_, prefs_);
    if (prefs_.language == Language::Unset) {
        selected_index_ = 0;  // English first and highlighted by default.
        in_settings_ = false;
        phase_ = Phase::Selecting;
        return true;
    }
    selected_index_ = (prefs_.language == Language::Japanese) ? 1 : 0;
    phase_ = Phase::Hidden;
    return false;
}

void LanguagePicker::open_in_settings() {
    open_in_settings(Input{});
}

void LanguagePicker::open_in_settings(const Input& current_held) {
    selected_index_ = 0;
    in_settings_ = true;
    phase_ = Phase::Selecting;
    prev_up_ = current_held.up;
    prev_down_ = current_held.down;
    prev_left_ = current_held.left;
    prev_right_ = current_held.right;
    prev_confirm_ = current_held.confirm;
    prev_cancel_ = current_held.cancel;
}

void LanguagePicker::close_settings() {
    if (phase_ == Phase::Selecting && in_settings_) {
        phase_ = Phase::WaitingForRelease;
    }
}

bool LanguagePicker::update(const Input& in) {
    bool up_edge = in.up && !prev_up_;
    bool down_edge = in.down && !prev_down_;
    bool left_edge = in.left && !prev_left_;
    bool right_edge = in.right && !prev_right_;
    bool confirm_edge = in.confirm && !prev_confirm_;
    bool cancel_edge = in.cancel && !prev_cancel_;
    prev_up_ = in.up;
    prev_down_ = in.down;
    prev_left_ = in.left;
    prev_right_ = in.right;
    prev_confirm_ = in.confirm;
    prev_cancel_ = in.cancel;

    if (phase_ == Phase::Hidden) return false;

    if (phase_ == Phase::Selecting) {
        if (!in_settings_) {
            // First-launch language picker: 0 = English (default), 1 = Japanese.
            if (up_edge || down_edge) {
                selected_index_ = 1 - selected_index_;
            } else if (confirm_edge) {
                prefs_.language = (selected_index_ == 0) ? Language::English : Language::Japanese;
                save_preferences(prefs_path_, prefs_);
                phase_ = Phase::WaitingForRelease;
            }
            return true;
        }

        // In-session Host Settings menu:
        // 0: Language, 1: Upscaling, 2: VR Mode, 3: VR Head Look, 4: Dynamic Lighting, 5: Resume Game
        constexpr int kSettingsRows = 6;
        if (up_edge) {
            selected_index_ = (selected_index_ + kSettingsRows - 1) % kSettingsRows;
        } else if (down_edge) {
            selected_index_ = (selected_index_ + 1) % kSettingsRows;
        } else if (left_edge || right_edge || confirm_edge) {
            int dir = left_edge ? -1 : 1;
            if (selected_index_ == 0) {
                prefs_.language = (prefs_.language == Language::Japanese) ? Language::English : Language::Japanese;
                save_preferences(prefs_path_, prefs_);
            } else if (selected_index_ == 1) {
                int idx = (static_cast<int>(prefs_.upscale_mode) + kUpscaleModeCount + dir) % kUpscaleModeCount;
                prefs_.upscale_mode = static_cast<UpscaleMode>(idx);
                save_preferences(prefs_path_, prefs_);
            } else if (selected_index_ == 2) {
                int idx = (static_cast<int>(prefs_.vr_mode) + kVrDisplayModeCount + dir) % kVrDisplayModeCount;
                prefs_.vr_mode = static_cast<VrDisplayMode>(idx);
                save_preferences(prefs_path_, prefs_);
            } else if (selected_index_ == 3) {
                prefs_.vr_head_look = !prefs_.vr_head_look;
                save_preferences(prefs_path_, prefs_);
            } else if (selected_index_ == 4) {
                prefs_.moody_lighting = !prefs_.moody_lighting;
                save_preferences(prefs_path_, prefs_);
            } else if (selected_index_ == 5 && confirm_edge) {
                phase_ = Phase::WaitingForRelease;
            }
        } else if (cancel_edge) {
            phase_ = Phase::WaitingForRelease;
        }
        return true;
    }

    // WaitingForRelease: consume input until all buttons are released.
    if (!in.up && !in.down && !in.left && !in.right && !in.confirm && !in.cancel) {
        phase_ = Phase::Hidden;
        in_settings_ = false;
    }
    return true;
}

void draw_rect_rgb24(std::vector<uint8_t>& rgb, int width, int height,
                     int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    if (width <= 0 || height <= 0) return;
    if (rgb.size() < static_cast<size_t>(width) * static_cast<size_t>(height) * 3u) return;
    int x0 = std::max(0, x);
    int y0 = std::max(0, y);
    int x1 = std::min(width, x + w);
    int y1 = std::min(height, y + h);
    for (int py = y0; py < y1; ++py) {
        uint8_t* row = rgb.data() + static_cast<size_t>(py * width + x0) * 3;
        for (int px = x0; px < x1; ++px) {
            row[0] = r;
            row[1] = g;
            row[2] = b;
            row += 3;
        }
    }
}

void draw_text_rgb24(std::vector<uint8_t>& rgb, int width, int height,
                     int x, int y, const std::string& text,
                     uint8_t r, uint8_t g, uint8_t b, int scale) {
    if (scale < 1) scale = 1;
    int cx = x;
    for (char ch : text) {
        Glyph8x8 gl = ascii_glyph(ch);
        for (int row = 0; row < 8; ++row) {
            uint8_t bits = gl.rows[row];
            for (int col = 0; col < 8; ++col) {
                if (bits & (0x80u >> col)) {
                    draw_rect_rgb24(rgb, width, height,
                                    cx + col * scale, y + row * scale,
                                    scale, scale, r, g, b);
                }
            }
        }
        cx += 8 * scale;
    }
}

void LanguagePicker::render_overlay(std::vector<uint8_t>& rgb, int width, int height) const {
    if (phase_ == Phase::Hidden || width < 160 || height < 120) return;
    if (rgb.size() < static_cast<size_t>(width * height * 3)) {
        rgb.assign(static_cast<size_t>(width * height * 3), 0);
    }

    int scale = (width >= 600) ? 2 : 1;
    if (!in_settings_) {
        int box_w = 240 * scale;
        int box_h = 116 * scale;
        int bx = (width - box_w) / 2;
        int by = (height - box_h) / 2;

        draw_rect_rgb24(rgb, width, height, bx - 2 * scale, by - 2 * scale,
                        box_w + 4 * scale, box_h + 4 * scale, 210, 190, 140);
        draw_rect_rgb24(rgb, width, height, bx, by, box_w, box_h, 16, 20, 32);

        draw_text_rgb24(rgb, width, height, bx + 20 * scale, by + 14 * scale,
                        "SELECT LANGUAGE", 240, 230, 200, scale);

        if (selected_index_ == 0) {
            draw_rect_rgb24(rgb, width, height, bx + 16 * scale, by + 38 * scale,
                            box_w - 32 * scale, 20 * scale, 50, 90, 150);
        }
        draw_text_rgb24(rgb, width, height, bx + 24 * scale, by + 44 * scale,
                        selected_index_ == 0 ? "> ENGLISH" : "  ENGLISH",
                        255, 255, 255, scale);

        if (selected_index_ == 1) {
            draw_rect_rgb24(rgb, width, height, bx + 16 * scale, by + 62 * scale,
                            box_w - 32 * scale, 20 * scale, 50, 90, 150);
        }
        draw_text_rgb24(rgb, width, height, bx + 24 * scale, by + 68 * scale,
                        selected_index_ == 1 ? "> JAPANESE (NIHONGO)" : "  JAPANESE (NIHONGO)",
                        255, 255, 255, scale);

        draw_text_rgb24(rgb, width, height, bx + 16 * scale, by + 94 * scale,
                        phase_ == Phase::WaitingForRelease ? "RELEASE TO CONTINUE" : "CONFIRM: ENTER / A",
                        180, 190, 210, scale);
        return;
    }

    // In-session Host Settings menu.
    int box_w = 296 * scale;
    int box_h = 188 * scale;
    int bx = (width - box_w) / 2;
    int by = (height - box_h) / 2;

    draw_rect_rgb24(rgb, width, height, bx - 2 * scale, by - 2 * scale,
                    box_w + 4 * scale, box_h + 4 * scale, 210, 190, 140);
    draw_rect_rgb24(rgb, width, height, bx, by, box_w, box_h, 14, 18, 30);

    draw_text_rgb24(rgb, width, height, bx + 16 * scale, by + 10 * scale,
                    "HOST SETTINGS", 240, 230, 200, scale);

    const char* vr_label = "STEREO 3D VR";
    if (prefs_.vr_mode == VrDisplayMode::ImmersiveCurved) vr_label = "CURVED CYLINDER";
    else if (prefs_.vr_mode == VrDisplayMode::CinemaQuad) vr_label = "CINEMA QUAD";

    std::string rows[6] = {
        std::string("LANG: ") + (prefs_.language == Language::Japanese ? "JAPANESE" : "ENGLISH"),
        std::string("UPSCALE: ") + upscale_mode_label(prefs_.upscale_mode),
        std::string("VR: ") + vr_label,
        std::string("HEAD LOOK: ") + (prefs_.vr_head_look ? "ON" : "OFF"),
        std::string("MOODY LIGHT: ") + (prefs_.moody_lighting ? "ON" : "OFF"),
        "RESUME GAME",
    };

    for (int i = 0; i < 6; ++i) {
        int ry = by + (30 + i * 22) * scale;
        if (selected_index_ == i) {
            draw_rect_rgb24(rgb, width, height, bx + 10 * scale, ry - 3 * scale,
                            box_w - 20 * scale, 18 * scale, 50, 90, 150);
        }
        std::string line = (selected_index_ == i ? "> " : "  ") + rows[i];
        draw_text_rgb24(rgb, width, height, bx + 14 * scale, ry + 2 * scale,
                        line, 255, 255, 255, scale);
    }

    draw_text_rgb24(rgb, width, height, bx + 14 * scale, by + 168 * scale,
                    "L/R CHANGE  A/ENTER SELECT  B BACK", 170, 185, 210, scale);
}

bool LocalizationPack::load_tsv(const std::string& path) {
    std::ifstream in(path);
    if (!in) return false;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> cols;
        std::stringstream ss(line);
        std::string item;
        while (std::getline(ss, item, '\t')) cols.push_back(item);
        if (cols.size() >= 3 && cols[0] == "STR") {
            strings_[cols[1]] = cols[2];
        } else if (cols.size() >= 5 && cols[0] == "SUB") {
            TimedSubtitle sub;
            sub.start_sec = std::strtod(cols[2].c_str(), nullptr);
            sub.end_sec = std::strtod(cols[3].c_str(), nullptr);
            sub.text = cols[4];
            subtitles_[cols[1]].push_back(std::move(sub));
        }
    }
    return true;
}

std::string LocalizationPack::translate(const std::string& key, const std::string& japanese_fallback) const {
    auto it = strings_.find(key);
    if (it != strings_.end() && !it->second.empty()) return it->second;
    return japanese_fallback;
}

std::string LocalizationPack::subtitle_at(const std::string& stream_id, double elapsed_sec) const {
    auto it = subtitles_.find(stream_id);
    if (it == subtitles_.end()) return {};
    for (const auto& sub : it->second) {
        if (elapsed_sec >= sub.start_sec && elapsed_sec <= sub.end_sec) {
            return sub.text;
        }
    }
    return {};
}

}  // namespace hauzer

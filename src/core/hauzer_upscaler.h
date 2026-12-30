#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hauzer {

enum class UpscaleMode {
    Off = 0,            // 1x Sharp Nearest (320x240)
    Bilinear2x = 1,     // 2x Smooth Bilinear (640x480)
    Scale2x = 2,        // 2x EPX / Scale2x edge-directed pixel-art scaler (640x480)
    CasSharpen2x = 3,   // 2x Bilinear + Contrast Adaptive Sharpening (640x480)
    CrtScanline2x = 4,  // 2x Bilinear + subtle CRT scanlines & phosphor warmth (640x480)
};

constexpr int kUpscaleModeCount = 5;

const char* upscale_mode_id(UpscaleMode mode);
const char* upscale_mode_label(UpscaleMode mode);
UpscaleMode upscale_mode_from_id(const std::string& id);

// Upscale an RGB24 frame according to `mode`.
// When mode == UpscaleMode::Off, copies input at 1x resolution.
// Otherwise outputs a 2x resolution RGB24 image (width*2 x height*2).
void upscale_rgb24(const std::vector<uint8_t>& src, int src_w, int src_h,
                   UpscaleMode mode,
                   std::vector<uint8_t>& dst, int& dst_w, int& dst_h);

// Optional Doctor Hauzer gothic moody lighting pass for desktop RGB24 frames:
// warm lantern center pool, cool moonlight shadow fill, soft highlight bloom, and subtle vignette.
void apply_moody_lighting_rgb24(std::vector<uint8_t>& rgb, int width, int height, float time_sec);

}  // namespace hauzer

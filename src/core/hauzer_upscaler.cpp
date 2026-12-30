#include "hauzer_upscaler.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace hauzer {

namespace {

inline uint8_t clamp_u8(int v) {
    return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

inline const uint8_t* px_at(const std::vector<uint8_t>& img, int w, int h, int x, int y) {
    x = std::clamp(x, 0, w - 1);
    y = std::clamp(y, 0, h - 1);
    return img.data() + static_cast<size_t>(y * w + x) * 3u;
}

inline bool rgb_eq(const uint8_t* a, const uint8_t* b) {
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2];
}

void upscale_bilinear_2x(const std::vector<uint8_t>& src, int sw, int sh,
                         std::vector<uint8_t>& dst) {
    const int dw = sw * 2;
    const int dh = sh * 2;
    dst.resize(static_cast<size_t>(dw) * static_cast<size_t>(dh) * 3u);
    const size_t src_stride = static_cast<size_t>(sw) * 3u;
    const size_t dst_stride = static_cast<size_t>(dw) * 3u;

    for (int y = 0; y < dh; ++y) {
        const int sy0 = y >> 1;
        const int sy1 = (sy0 + 1 < sh) ? (sy0 + 1) : (sh - 1);
        const int wy0 = (y & 1) ? 1 : 3;
        const int wy1 = 4 - wy0;

        const uint8_t* r0 = src.data() + static_cast<size_t>(sy0) * src_stride;
        const uint8_t* r1 = src.data() + static_cast<size_t>(sy1) * src_stride;
        uint8_t* out = dst.data() + static_cast<size_t>(y) * dst_stride;

        for (int sx0 = 0; sx0 < sw; ++sx0) {
            const int sx1 = (sx0 + 1 < sw) ? (sx0 + 1) : (sw - 1);
            const uint8_t* p00 = r0 + static_cast<size_t>(sx0) * 3u;
            const uint8_t* p10 = r0 + static_cast<size_t>(sx1) * 3u;
            const uint8_t* p01 = r1 + static_cast<size_t>(sx0) * 3u;
            const uint8_t* p11 = r1 + static_cast<size_t>(sx1) * 3u;

            // Even output pixel (wx0=3, wx1=1) and odd output pixel (wx0=1, wx1=3).
            const int w00_e = 3 * wy0, w10_e = 1 * wy0, w01_e = 3 * wy1, w11_e = 1 * wy1;
            const int w00_o = 1 * wy0, w10_o = 3 * wy0, w01_o = 1 * wy1, w11_o = 3 * wy1;
            for (int c = 0; c < 3; ++c) {
                out[c] = static_cast<uint8_t>(
                    (p00[c] * w00_e + p10[c] * w10_e + p01[c] * w01_e + p11[c] * w11_e + 8) >> 4);
                out[3 + c] = static_cast<uint8_t>(
                    (p00[c] * w00_o + p10[c] * w10_o + p01[c] * w01_o + p11[c] * w11_o + 8) >> 4);
            }
            out += 6;
        }
    }
}

void upscale_scale2x(const std::vector<uint8_t>& src, int sw, int sh,
                     std::vector<uint8_t>& dst) {
    const int dw = sw * 2;
    const int dh = sh * 2;
    dst.resize(static_cast<size_t>(dw) * static_cast<size_t>(dh) * 3u);

    for (int y = 0; y < sh; ++y) {
        for (int x = 0; x < sw; ++x) {
            const uint8_t* e = px_at(src, sw, sh, x, y);
            const uint8_t* b = px_at(src, sw, sh, x, y - 1);
            const uint8_t* h = px_at(src, sw, sh, x, y + 1);
            const uint8_t* d = px_at(src, sw, sh, x - 1, y);
            const uint8_t* f = px_at(src, sw, sh, x + 1, y);

            const uint8_t* e0 = e;
            const uint8_t* e1 = e;
            const uint8_t* e2 = e;
            const uint8_t* e3 = e;

            if (!rgb_eq(b, h) && !rgb_eq(d, f)) {
                e0 = rgb_eq(d, b) ? d : e;
                e1 = rgb_eq(b, f) ? f : e;
                e2 = rgb_eq(d, h) ? d : e;
                e3 = rgb_eq(h, f) ? f : e;
            }

            uint8_t* r0 = dst.data() + static_cast<size_t>((y * 2) * dw + (x * 2)) * 3u;
            uint8_t* r1 = dst.data() + static_cast<size_t>((y * 2 + 1) * dw + (x * 2)) * 3u;
            std::memcpy(r0, e0, 3);
            std::memcpy(r0 + 3, e1, 3);
            std::memcpy(r1, e2, 3);
            std::memcpy(r1 + 3, e3, 3);
        }
    }
}

struct CasTables {
    uint16_t recip[256];
    uint8_t gain_q8[256];
    CasTables() {
        recip[0] = 255 * 256;
        for (int i = 1; i < 256; ++i) {
            recip[i] = static_cast<uint16_t>((255 * 256) / i);
        }
        constexpr float kSharpness = 0.65f;
        for (int i = 0; i < 256; ++i) {
            float amp = std::sqrt(static_cast<float>(i) / 255.0f);
            float w = amp * (kSharpness * 0.22f);
            float gain = w / (1.0f - 4.0f * w);
            int g = static_cast<int>(gain * 256.0f + 0.5f);
            gain_q8[i] = static_cast<uint8_t>(g > 255 ? 255 : g);
        }
    }
};

// Contrast Adaptive Sharpening (5-tap CAS-inspired filter) over a 2x bilinear base.
// Sharpens low-contrast details strongly while clamping against ringing on high-contrast edges.
void upscale_cas_2x(const std::vector<uint8_t>& src, int sw, int sh,
                    std::vector<uint8_t>& dst) {
    static const CasTables kTables;
    std::vector<uint8_t> base;
    upscale_bilinear_2x(src, sw, sh, base);
    const int dw = sw * 2;
    const int dh = sh * 2;
    const size_t stride = static_cast<size_t>(dw) * 3u;
    dst.resize(base.size());

    for (int y = 0; y < dh; ++y) {
        const uint8_t* row_c = base.data() + static_cast<size_t>(y) * stride;
        const uint8_t* row_n = base.data() + static_cast<size_t>(y > 0 ? y - 1 : 0) * stride;
        const uint8_t* row_s = base.data() + static_cast<size_t>(y + 1 < dh ? y + 1 : dh - 1) * stride;
        uint8_t* out = dst.data() + static_cast<size_t>(y) * stride;

        for (int x = 0; x < dw; ++x) {
            const size_t oc = static_cast<size_t>(x) * 3u;
            const size_t ow = static_cast<size_t>(x > 0 ? x - 1 : 0) * 3u;
            const size_t oe = static_cast<size_t>(x + 1 < dw ? x + 1 : dw - 1) * 3u;

            for (int ch = 0; ch < 3; ++ch) {
                const int vc = row_c[oc + ch];
                const int vn = row_n[oc + ch];
                const int vs = row_s[oc + ch];
                const int vw = row_c[ow + ch];
                const int ve = row_c[oe + ch];

                int mn = vc;
                if (vn < mn) mn = vn;
                if (vs < mn) mn = vs;
                if (vw < mn) mn = vw;
                if (ve < mn) mn = ve;

                int mx = vc;
                if (vn > mx) mx = vn;
                if (vs > mx) mx = vs;
                if (vw > mx) mx = vw;
                if (ve > mx) mx = ve;

                const int headroom = (mn < (255 - mx)) ? mn : (255 - mx);
                const int denom = (mx > 0) ? mx : 1;
                int amp_idx = (headroom * static_cast<int>(kTables.recip[denom])) >> 8;
                if (amp_idx > 255) amp_idx = 255;

                const int gain = kTables.gain_q8[amp_idx];
                const int lap = (vc << 2) - (vn + vs + vw + ve);
                int val = vc + ((lap * gain + 128) >> 8);
                if (val < mn) val = mn;
                if (val > mx) val = mx;
                out[oc + ch] = static_cast<uint8_t>(val);
            }
        }
    }
}

void upscale_crt_2x(const std::vector<uint8_t>& src, int sw, int sh,
                    std::vector<uint8_t>& dst) {
    upscale_bilinear_2x(src, sw, sh, dst);
    const int dw = sw * 2;
    const int dh = sh * 2;

    for (int y = 0; y < dh; ++y) {
        // Subtle 74% luminance on odd scanlines with a slight warm phosphor lift on even lines.
        const bool odd = (y & 1) != 0;
        uint8_t* row = dst.data() + static_cast<size_t>(y * dw) * 3u;
        for (int x = 0; x < dw; ++x) {
            if (odd) {
                row[0] = static_cast<uint8_t>((row[0] * 188) >> 8);
                row[1] = static_cast<uint8_t>((row[1] * 188) >> 8);
                row[2] = static_cast<uint8_t>((row[2] * 194) >> 8);
            } else {
                row[0] = clamp_u8((row[0] * 268) >> 8);
                row[1] = clamp_u8((row[1] * 264) >> 8);
                row[2] = clamp_u8((row[2] * 256) >> 8);
            }
            row += 3;
        }
    }
}

}  // namespace

const char* upscale_mode_id(UpscaleMode mode) {
    switch (mode) {
        case UpscaleMode::Off:           return "off";
        case UpscaleMode::Bilinear2x:    return "bilinear2x";
        case UpscaleMode::Scale2x:       return "scale2x";
        case UpscaleMode::CasSharpen2x:  return "cas2x";
        case UpscaleMode::CrtScanline2x: return "crt2x";
    }
    return "off";
}

const char* upscale_mode_label(UpscaleMode mode) {
    switch (mode) {
        case UpscaleMode::Off:           return "OFF (SHARP 1X)";
        case UpscaleMode::Bilinear2x:    return "BILINEAR 2X";
        case UpscaleMode::Scale2x:       return "SCALE2X (PIXEL)";
        case UpscaleMode::CasSharpen2x:  return "CAS SHARPEN 2X";
        case UpscaleMode::CrtScanline2x: return "CRT SCANLINE 2X";
    }
    return "OFF (SHARP 1X)";
}

UpscaleMode upscale_mode_from_id(const std::string& id) {
    if (id == "bilinear2x") return UpscaleMode::Bilinear2x;
    if (id == "scale2x") return UpscaleMode::Scale2x;
    if (id == "cas2x") return UpscaleMode::CasSharpen2x;
    if (id == "crt2x") return UpscaleMode::CrtScanline2x;
    return UpscaleMode::Off;
}

void upscale_rgb24(const std::vector<uint8_t>& src, int src_w, int src_h,
                   UpscaleMode mode,
                   std::vector<uint8_t>& dst, int& dst_w, int& dst_h) {
    if (src_w <= 0 || src_h <= 0 ||
        src.size() < static_cast<size_t>(src_w) * static_cast<size_t>(src_h) * 3u) {
        dst.clear();
        dst_w = 0;
        dst_h = 0;
        return;
    }

    if (mode == UpscaleMode::Off) {
        dst = src;
        dst_w = src_w;
        dst_h = src_h;
        return;
    }

    dst_w = src_w * 2;
    dst_h = src_h * 2;
    switch (mode) {
        case UpscaleMode::Bilinear2x:
            upscale_bilinear_2x(src, src_w, src_h, dst);
            break;
        case UpscaleMode::Scale2x:
            upscale_scale2x(src, src_w, src_h, dst);
            break;
        case UpscaleMode::CasSharpen2x:
            upscale_cas_2x(src, src_w, src_h, dst);
            break;
        case UpscaleMode::CrtScanline2x:
            upscale_crt_2x(src, src_w, src_h, dst);
            break;
        case UpscaleMode::Off:
            break;
    }
}

void apply_moody_lighting_rgb24(std::vector<uint8_t>& rgb, int width, int height, float time_sec) {
    if (width <= 0 || height <= 0 ||
        rgb.size() < static_cast<size_t>(width) * static_cast<size_t>(height) * 3u) {
        return;
    }
    const float flicker = 0.96f + 0.04f * std::sin(time_sec * 6.7f) * std::cos(time_sec * 10.9f);
    const float inv_w = 1.0f / static_cast<float>(width);
    const float inv_h = 1.0f / static_cast<float>(height);

    for (int y = 0; y < height; ++y) {
        float ny = (static_cast<float>(y) * inv_h - 0.5f) * 2.0f;
        uint8_t* row = rgb.data() + static_cast<size_t>(y * width) * 3u;
        for (int x = 0; x < width; ++x) {
            float nx = (static_cast<float>(x) * inv_w - 0.5f) * 2.0f;
            float r2 = nx * nx + ny * ny;

            // Warm lantern pool near center + gentle horror vignette toward edges.
            float vignette = std::clamp(1.06f - 0.30f * r2, 0.52f, 1.06f);
            float lantern = std::clamp(1.10f - 0.24f * r2, 0.78f, 1.10f) * flicker;

            float r = static_cast<float>(row[0]) * (1.0f / 255.0f);
            float g = static_cast<float>(row[1]) * (1.0f / 255.0f);
            float b = static_cast<float>(row[2]) * (1.0f / 255.0f);

            float luma = 0.299f * r + 0.587f * g + 0.114f * b;
            // Subtle cool moonlight fill in deep shadows, warm amber lantern in midtones/highlights.
            float shadow_w = std::clamp((0.28f - luma) * 2.5f, 0.0f, 1.0f);
            float bloom = std::max(0.0f, luma - 0.68f) * 0.42f;

            r = (r * 1.06f * lantern + bloom * 1.05f) * vignette + shadow_w * 0.015f;
            g = (g * 0.99f * lantern + bloom * 0.92f) * vignette + shadow_w * 0.022f;
            b = (b * 0.90f * lantern + bloom * 0.70f) * vignette + shadow_w * 0.040f;

            row[0] = clamp_u8(static_cast<int>(r * 255.0f + 0.5f));
            row[1] = clamp_u8(static_cast<int>(g * 255.0f + 0.5f));
            row[2] = clamp_u8(static_cast<int>(b * 255.0f + 0.5f));
            row += 3;
        }
    }
}

}  // namespace hauzer

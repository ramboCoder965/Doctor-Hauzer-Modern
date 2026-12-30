#pragma once

#include "hauzer_session.h"

#include <cmath>
#include <cstdint>
#include <vector>

namespace hauzer::xr {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Quat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
};

struct Pose {
    Quat orientation{};
    Vec3 position{};
};

// Seated, recenterable virtual screen geometry preserving original 4:3 aspect ratio.
struct VirtualScreen {
    static constexpr float kAspectRatio = 4.0f / 3.0f;
    float width_meters = 2.0f;
    float height_meters = 2.0f / kAspectRatio;  // 1.5m
    float distance_meters = 2.2f;
    Pose pose{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -2.2f}};

    // Recenter the virtual screen directly in front of the user's current seated head pose.
    // Keeps the screen upright (zero pitch and roll) facing the viewer.
    void recenter(const Vec3& head_pos, float head_yaw_rad) {
        float sin_y = std::sin(head_yaw_rad);
        float cos_y = std::cos(head_yaw_rad);
        // Forward direction in OpenXR right-handed coordinates (-Z is forward at yaw=0).
        pose.position.x = head_pos.x - sin_y * distance_meters;
        pose.position.y = head_pos.y;
        pose.position.z = head_pos.z - cos_y * distance_meters;

        float half = head_yaw_rad * 0.5f;
        pose.orientation.x = 0.0f;
        pose.orientation.y = std::sin(half);
        pose.orientation.z = 0.0f;
        pose.orientation.w = std::cos(half);
    }

    static float extract_yaw(const Quat& q) {
        if (!std::isfinite(q.x) || !std::isfinite(q.y) ||
            !std::isfinite(q.z) || !std::isfinite(q.w)) {
            return 0.0f;
        }
        float n2 = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
        if (n2 < 1e-8f) return 0.0f;
        float inv_n = 1.0f / std::sqrt(n2);
        float x = q.x * inv_n, y = q.y * inv_n, z = q.z * inv_n, w = q.w * inv_n;
        // OpenXR right-handed Y-up: forward (0,0,-1) rotated by q has
        // -fx = 2*(w*y + x*z) = sin(yaw)*cos(pitch), -fz = 1 - 2*(x*x + y*y) = cos(yaw)*cos(pitch).
        float siny_cosp = 2.0f * (w * y + x * z);
        float cosy_cosp = 1.0f - 2.0f * (x * x + y * y);
        return std::atan2(siny_cosp, cosy_cosp);
    }
};

// Tracks guest field sequence numbers so GPU texture uploads happen only when a new
// 3DO field arrives (~59.94 Hz), reusing the last texture across 72/90/120 Hz XR frames.
class TextureUploadTracker {
public:
    bool update_from_rgb24(const std::vector<uint8_t>& rgb, int width, int height, uint64_t seq) {
        if (seq == last_seq_ || width <= 0 || height <= 0) return false;
        size_t expected = static_cast<size_t>(width) * static_cast<size_t>(height) * 3u;
        if (rgb.size() < expected) return false;

        width_ = width;
        height_ = height;
        last_seq_ = seq;
        rgba_.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);

        const uint8_t* src = rgb.data();
        uint8_t* dst = rgba_.data();
        size_t pixels = static_cast<size_t>(width) * static_cast<size_t>(height);
        for (size_t i = 0; i < pixels; ++i) {
            dst[0] = src[0];
            dst[1] = src[1];
            dst[2] = src[2];
            dst[3] = 255;
            src += 3;
            dst += 4;
        }
        ++upload_count_;
        return true;
    }

    int width() const { return width_; }
    int height() const { return height_; }
    uint64_t last_seq() const { return last_seq_; }
    uint64_t upload_count() const { return upload_count_; }
    const std::vector<uint8_t>& rgba() const { return rgba_; }

private:
    int width_ = 0;
    int height_ = 0;
    uint64_t last_seq_ = 0;
    uint64_t upload_count_ = 0;
    std::vector<uint8_t> rgba_;
};

// Unified dual-controller XR input state (Quest 3 Touch Plus & Steam Frame / Index).
struct XrControllerState {
    float left_stick_x = 0.0f;
    float left_stick_y = 0.0f;
    bool btn_a = false;            // Right A / South -> 3DO A
    bool btn_b = false;            // Right B / East  -> 3DO B
    bool btn_x = false;            // Left X / West   -> 3DO C
    bool btn_y = false;            // Left Y / North  -> 3DO X (Stop/Select)
    bool left_trigger = false;     // Left Trigger    -> 3DO L
    bool right_trigger = false;    // Right Trigger   -> 3DO R
    bool left_grip = false;        // Hold both grips or thumbstick click -> Recenter
    bool right_grip = false;
    bool menu_button = false;             // Left Menu            -> 3DO P (Start/Pause)
    bool left_thumbstick_click = false;   // L3 (with R3 -> Host Settings menu)
    bool right_thumbstick_click = false;  // R3 (with L3 -> Host Settings menu)
};

struct MappedXrInput {
    uint32_t pad_bits = 0;
    bool recenter_requested = false;
    bool host_menu_requested = false;
};

inline MappedXrInput map_xr_controllers(const XrControllerState& st, float deadzone = 0.35f) {
    MappedXrInput out{};
    if (st.left_stick_x < -deadzone) out.pad_bits |= PAD_LEFT;
    if (st.left_stick_x > deadzone)  out.pad_bits |= PAD_RIGHT;
    if (st.left_stick_y > deadzone)  out.pad_bits |= PAD_UP;
    if (st.left_stick_y < -deadzone) out.pad_bits |= PAD_DOWN;

    if (st.btn_a) out.pad_bits |= PAD_A;
    if (st.btn_b) out.pad_bits |= PAD_B;
    if (st.btn_x) out.pad_bits |= PAD_C;
    if (st.btn_y) out.pad_bits |= PAD_X;
    if (st.menu_button) out.pad_bits |= PAD_P;
    if (st.left_trigger) out.pad_bits |= PAD_L;
    if (st.right_trigger) out.pad_bits |= PAD_R;

    out.recenter_requested = (st.left_grip && st.right_grip);
    out.host_menu_requested = (st.left_thumbstick_click && st.right_thumbstick_click);
    return out;
}

// 6DoF VR Head-Look steering: translates tracked headset yaw relative to the user's
// seated forward direction into smooth in-game turning (ideal for First-Person VR).
class HeadLookTracker {
public:
    void recenter(float current_yaw_rad) {
        if (!std::isfinite(current_yaw_rad)) return;
        ref_yaw_ = current_yaw_rad;
        initialized_ = true;
    }

    // Returns PAD_LEFT or PAD_RIGHT when head yaw exceeds deadzone_rad (~12 deg).
    uint32_t update(float current_yaw_rad, bool enabled, float deadzone_rad = 0.21f) {
        if (!std::isfinite(current_yaw_rad)) return 0;
        if (!initialized_) {
            recenter(current_yaw_rad);
            return 0;
        }
        if (!enabled) return 0;

        float delta = current_yaw_rad - ref_yaw_;
        const float kPi = 3.14159265358979323846f;
        while (delta > kPi) delta -= 2.0f * kPi;
        while (delta < -kPi) delta += 2.0f * kPi;

        if (delta > deadzone_rad) {
            return PAD_LEFT;   // Positive yaw in OpenXR is counter-clockwise (turn left).
        }
        if (delta < -deadzone_rad) {
            return PAD_RIGHT;  // Negative yaw is clockwise (turn right).
        }
        return 0;
    }

    float reference_yaw() const { return ref_yaw_; }

private:
    float ref_yaw_ = 0.0f;
    bool initialized_ = false;
};

// Curved immersive VR cylinder geometry parameters (for XR_KHR_composition_layer_cylinder).
struct ImmersiveCylinder {
    float radius_meters = 1.85f;
    float central_angle_rad = 1.25f;  // ~71.6 deg horizontal FOV arc
    float aspect_ratio = 4.0f / 3.0f;
    Pose pose{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};

    void recenter(const Vec3& head_pos, float head_yaw_rad) {
        pose.position = head_pos;
        float half = head_yaw_rad * 0.5f;
        pose.orientation = {0.0f, std::sin(half), 0.0f, std::cos(half)};
    }
};

}  // namespace hauzer::xr

#pragma once

#include "hauzer_3d_scene.h"
#include "xr_screen_math.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace hauzer::xr {

struct Mat4 {
    float m[16] = {
        1, 0, 0, 0,
        0, 1, 0, 0,
        0, 0, 1, 0,
        0, 0, 0, 1,
    };
};

inline Mat4 mat4_mul(const Mat4& a, const Mat4& b) {
    Mat4 out{};
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a.m[k * 4 + row] * b.m[col * 4 + k];
            }
            out.m[col * 4 + row] = sum;
        }
    }
    return out;
}

// OpenXR asymmetric Vulkan projection matrix (right-handed, Vulkan Y-down, depth [0, 1]).
inline Mat4 make_vulkan_fov_projection(float angle_left, float angle_right,
                                       float angle_up, float angle_down,
                                       float near_z = 0.05f, float far_z = 50.0f) {
    if (!std::isfinite(angle_left) || !std::isfinite(angle_right) ||
        !std::isfinite(angle_up) || !std::isfinite(angle_down) ||
        !std::isfinite(near_z) || !std::isfinite(far_z) ||
        near_z <= 1e-4f || far_z <= near_z + 1e-4f) {
        angle_left = -0.8f; angle_right = 0.8f;
        angle_up = 0.7f; angle_down = -0.7f;
        near_z = 0.05f; far_z = 50.0f;
    }
    const float tan_l = std::tan(angle_left);
    const float tan_r = std::tan(angle_right);
    const float tan_u = std::tan(angle_up);
    const float tan_d = std::tan(angle_down);

    const float tan_w = tan_r - tan_l;
    const float tan_h = tan_d - tan_u;  // Inverted Y for Vulkan NDC
    if (std::fabs(tan_w) < 1e-5f || std::fabs(tan_h) < 1e-5f) {
        return make_vulkan_fov_projection(-0.8f, 0.8f, 0.7f, -0.7f, 0.05f, 50.0f);
    }

    Mat4 p{};
    for (float& v : p.m) v = 0.0f;
    p.m[0]  = 2.0f / tan_w;
    p.m[5]  = 2.0f / tan_h;
    p.m[8]  = (tan_r + tan_l) / tan_w;
    p.m[9]  = (tan_u + tan_d) / tan_h;
    p.m[10] = -far_z / (far_z - near_z);
    p.m[11] = -1.0f;
    p.m[14] = -(far_z * near_z) / (far_z - near_z);
    return p;
}

// Rigid-body inverse of an OpenXR Pose (eye world pose -> view matrix).
inline Mat4 make_view_matrix(const Pose& pose) {
    float x = pose.orientation.x;
    float y = pose.orientation.y;
    float z = pose.orientation.z;
    float w = pose.orientation.w;
    float n2 = x * x + y * y + z * z + w * w;
    if (!std::isfinite(n2) || n2 < 1e-8f) {
        x = 0.0f; y = 0.0f; z = 0.0f; w = 1.0f;
    } else {
        float inv_n = 1.0f / std::sqrt(n2);
        x *= inv_n; y *= inv_n; z *= inv_n; w *= inv_n;
    }

    const float xx = x * x, yy = y * y, zz = z * z;
    const float xy = x * y, xz = x * z, yz = y * z;
    const float wx = w * x, wy = w * y, wz = w * z;

    // Rotation matrix R (column-major), inverse is R^T.
    float r00 = 1.0f - 2.0f * (yy + zz);
    float r01 = 2.0f * (xy - wz);
    float r02 = 2.0f * (xz + wy);
    float r10 = 2.0f * (xy + wz);
    float r11 = 1.0f - 2.0f * (xx + zz);
    float r12 = 2.0f * (yz - wx);
    float r20 = 2.0f * (xz - wy);
    float r21 = 2.0f * (yz + wx);
    float r22 = 1.0f - 2.0f * (xx + yy);

    const float px = std::isfinite(pose.position.x) ? pose.position.x : 0.0f;
    const float py = std::isfinite(pose.position.y) ? pose.position.y : 0.0f;
    const float pz = std::isfinite(pose.position.z) ? pose.position.z : 0.0f;

    Mat4 v{};
    // Column 0 (row 0 of R^T = col 0 of R)
    v.m[0] = r00; v.m[1] = r01; v.m[2] = r02; v.m[3] = 0.0f;
    // Column 1
    v.m[4] = r10; v.m[5] = r11; v.m[6] = r12; v.m[7] = 0.0f;
    // Column 2
    v.m[8] = r20; v.m[9] = r21; v.m[10] = r22; v.m[11] = 0.0f;
    // Column 3 (-R^T * p)
    v.m[12] = -(r00 * px + r10 * py + r20 * pz);
    v.m[13] = -(r01 * px + r11 * py + r21 * pz);
    v.m[14] = -(r02 * px + r12 * py + r22 * pz);
    v.m[15] = 1.0f;
    return v;
}

struct VrVertex {
    float pos[3];
    float normal[3];
    float uv[2];
    float material;  // 0.0 = curved game portal, 1.0 = 3D gothic mansion environment
};

struct VrPushConstants {
    Mat4 mvp;
    float light_pos_and_intensity[4];
    float time_and_params[4];
};

// Generates the 3D VR scene: a curved 4:3 game portal + 3D gothic mansion floor and pillars
// centered around the viewer's seated pose so recentering moves the entire 3D environment.
inline void build_vr_scene_mesh(const Vec3& center, float yaw_rad,
                                std::vector<VrVertex>& verts,
                                std::vector<uint16_t>& indices) {
    verts.clear();
    indices.clear();

    const float c = std::cos(yaw_rad);
    const float s = std::sin(yaw_rad);
    auto xform_pos = [&](float lx, float ly, float lz, float out[3]) {
        out[0] = center.x + c * lx + s * lz;
        out[1] = center.y + ly;
        out[2] = center.z - s * lx + c * lz;
    };
    auto xform_nrm = [&](float nx, float ny, float nz, float out[3]) {
        out[0] = c * nx + s * nz;
        out[1] = ny;
        out[2] = -s * nx + c * nz;
    };

    // 1. Curved 3D game portal (32 segments, ~74 deg horizontal arc, 4:3 aspect ratio).
    constexpr int kSegs = 32;
    constexpr float kRadius = 1.95f;
    constexpr float kArc = 1.28f;  // radians (~73.3 deg)
    const float arc_width = kRadius * kArc;
    const float half_h = (arc_width / (4.0f / 3.0f)) * 0.5f;

    for (int i = 0; i <= kSegs; ++i) {
        float u = static_cast<float>(i) / static_cast<float>(kSegs);
        float theta = (u - 0.5f) * kArc;
        float lx = std::sin(theta) * kRadius;
        float lz = -std::cos(theta) * kRadius;
        float nx = -std::sin(theta);
        float nz = std::cos(theta);

        VrVertex top{}, bot{};
        xform_pos(lx, half_h, lz, top.pos);
        xform_nrm(nx, 0.0f, nz, top.normal);
        top.uv[0] = u;
        top.uv[1] = 0.0f;
        top.material = 0.0f;

        xform_pos(lx, -half_h, lz, bot.pos);
        xform_nrm(nx, 0.0f, nz, bot.normal);
        bot.uv[0] = u;
        bot.uv[1] = 1.0f;
        bot.material = 0.0f;

        verts.push_back(top);
        verts.push_back(bot);
    }
    for (int i = 0; i < kSegs; ++i) {
        uint16_t base = static_cast<uint16_t>(i * 2);
        indices.push_back(base + 0);
        indices.push_back(base + 1);
        indices.push_back(base + 2);
        indices.push_back(base + 2);
        indices.push_back(base + 1);
        indices.push_back(base + 3);
    }

    // 2. 3D Gothic Mansion stone floor (10m x 10m below seated eye height).
    auto add_quad = [&](float p0[3], float p1[3], float p2[3], float p3[3],
                        float n[3], float u_scale, float v_scale) {
        uint16_t base = static_cast<uint16_t>(verts.size());
        float* pts[4] = {p0, p1, p2, p3};
        float uvs[4][2] = {{0, 0}, {u_scale, 0}, {u_scale, v_scale}, {0, v_scale}};
        for (int k = 0; k < 4; ++k) {
            VrVertex v{};
            xform_pos(pts[k][0], pts[k][1], pts[k][2], v.pos);
            xform_nrm(n[0], n[1], n[2], v.normal);
            v.uv[0] = uvs[k][0];
            v.uv[1] = uvs[k][1];
            v.material = 1.0f;
            verts.push_back(v);
        }
        indices.push_back(base + 0);
        indices.push_back(base + 1);
        indices.push_back(base + 2);
        indices.push_back(base + 0);
        indices.push_back(base + 2);
        indices.push_back(base + 3);
    };

    float floor_y = -1.35f;
    float f0[3] = {-5.0f, floor_y, -5.0f};
    float f1[3] = { 5.0f, floor_y, -5.0f};
    float f2[3] = { 5.0f, floor_y,  5.0f};
    float f3[3] = {-5.0f, floor_y,  5.0f};
    float up[3] = {0.0f, 1.0f, 0.0f};
    add_quad(f0, f1, f2, f3, up, 4.0f, 4.0f);

    // 3. Four gothic stone pillars framing the 3D VR space.
    const float pillar_coords[4][2] = {
        {-2.3f, -2.5f}, {2.3f, -2.5f},
        {-2.8f,  0.5f}, {2.8f,  0.5f},
    };
    const float r = 0.18f;
    const float top_y = 2.4f;
    for (int p = 0; p < 4; ++p) {
        float cx = pillar_coords[p][0];
        float cz = pillar_coords[p][1];
        // Front face (+Z)
        float a0[3] = {cx - r, top_y, cz + r}, a1[3] = {cx + r, top_y, cz + r};
        float a2[3] = {cx + r, floor_y, cz + r}, a3[3] = {cx - r, floor_y, cz + r};
        float nz_p[3] = {0, 0, 1};
        add_quad(a0, a1, a2, a3, nz_p, 0.5f, 2.0f);
        // Inner face toward X=0
        float nx = (cx < 0) ? 1.0f : -1.0f;
        float ix = cx + nx * r;
        float b0[3] = {ix, top_y, cz - r}, b1[3] = {ix, top_y, cz + r};
        float b2[3] = {ix, floor_y, cz + r}, b3[3] = {ix, floor_y, cz - r};
        float n_in[3] = {nx, 0, 0};
        add_quad(b0, b1, b2, b3, n_in, 0.5f, 2.0f);
    }
}

// Reconstructs true 3D room geometry from launchme's live 3D polygon array (sx, sy, sz)
// for dual-eye stereoscopic 6DoF Vulkan rendering with real depth and dynamic lighting.
inline void build_live_3d_room_mesh(const GuestScene3D& scene,
                                    const Vec3& center, float yaw_rad,
                                    std::vector<VrVertex>& verts,
                                    std::vector<uint16_t>& indices) {
    verts.clear();
    indices.clear();

    const float c = std::cos(yaw_rad);
    const float s = std::sin(yaw_rad);
    auto xform_pos = [&](float lx, float ly, float lz, float out[3]) {
        out[0] = center.x + c * lx + s * lz;
        out[1] = center.y + ly;
        out[2] = center.z - s * lx + c * lz;
    };
    auto xform_nrm = [&](float nx, float ny, float nz, float out[3]) {
        out[0] = c * nx + s * nz;
        out[1] = ny;
        out[2] = -s * nx + c * nz;
    };

    constexpr float kFocalPx = 220.0f;
    constexpr float kDepthScale = 0.0045f;
    constexpr size_t kMaxVerts = 8000;
    constexpr size_t kMaxIndices = 16000;

    for (const auto& poly : scene.polys) {
        if (poly.n_verts < 3 || poly.n_verts > 4) continue;
        const size_t needed_indices = (poly.n_verts == 4) ? 6u : 3u;
        if (verts.size() + poly.n_verts > kMaxVerts ||
            indices.size() + needed_indices > kMaxIndices) {
            break;
        }

        float lpos[4][3]{};
        float uvs[4][2]{};
        for (int k = 0; k < poly.n_verts; ++k) {
            float z_m = std::clamp(static_cast<float>(poly.sz[k]) * kDepthScale, 0.35f, 24.0f);
            float lx = ((static_cast<float>(poly.sx[k]) - 160.0f) / kFocalPx) * z_m;
            float ly = ((120.0f - static_cast<float>(poly.sy[k])) / kFocalPx) * z_m;
            float lz = -z_m;
            lpos[k][0] = lx;
            lpos[k][1] = ly;
            lpos[k][2] = lz;
            uvs[k][0] = std::clamp(static_cast<float>(poly.sx[k]) / 320.0f, 0.002f, 0.998f);
            uvs[k][1] = std::clamp(static_cast<float>(poly.sy[k]) / 240.0f, 0.002f, 0.998f);
        }

        // Compute true 3D surface normal for real-time dynamic lantern lighting.
        float e1[3] = {lpos[1][0] - lpos[0][0], lpos[1][1] - lpos[0][1], lpos[1][2] - lpos[0][2]};
        float e2[3] = {lpos[2][0] - lpos[0][0], lpos[2][1] - lpos[0][1], lpos[2][2] - lpos[0][2]};
        float nx = e1[1] * e2[2] - e1[2] * e2[1];
        float ny = e1[2] * e2[0] - e1[0] * e2[2];
        float nz = e1[0] * e2[1] - e1[1] * e2[0];
        float nlen = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (nlen > 1e-5f) {
            nx /= nlen; ny /= nlen; nz /= nlen;
            // Ensure normal faces toward the viewer at local origin.
            if (nx * lpos[0][0] + ny * lpos[0][1] + nz * lpos[0][2] > 0.0f) {
                nx = -nx; ny = -ny; nz = -nz;
            }
        } else {
            nx = 0.0f; ny = 0.0f; nz = 1.0f;
        }

        uint16_t base = static_cast<uint16_t>(verts.size());
        for (int k = 0; k < poly.n_verts; ++k) {
            VrVertex v{};
            xform_pos(lpos[k][0], lpos[k][1], lpos[k][2], v.pos);
            xform_nrm(nx, ny, nz, v.normal);
            v.uv[0] = uvs[k][0];
            v.uv[1] = uvs[k][1];
            v.material = 0.0f;
            verts.push_back(v);
        }
        indices.push_back(base + 0);
        indices.push_back(base + 1);
        indices.push_back(base + 2);
        if (poly.n_verts == 4) {
            indices.push_back(base + 0);
            indices.push_back(base + 2);
            indices.push_back(base + 3);
        }
    }
}

}  // namespace hauzer::xr

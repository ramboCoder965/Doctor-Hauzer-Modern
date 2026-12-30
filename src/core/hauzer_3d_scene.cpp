#include "hauzer_3d_scene.h"

#include "pf.h"

#include <algorithm>
#include <cmath>

namespace hauzer {

namespace {

// Verified guest RAM addresses from launchme (f_00013C50 / L_00013FA8):
constexpr uint32_t kEngineStructBase = 0x00036698u;
constexpr uint32_t kPolyCountAddr    = kEngineStructBase + 0x2ECu;  // 0x00036984
constexpr uint32_t kPolyArrayAddr    = 0x0005F2D8u;
constexpr uint32_t kPolyStride       = 0x50u;  // 80 bytes per polygon
constexpr uint32_t kMaxCapturedPolys = 1024u;

}  // namespace

bool capture_guest_3d_scene(GuestScene3D& out) {
    out.polys.clear();

    // Guard against synthetic OPTEST or non-launchme modules (whose BSS is much smaller).
    if (kPolyCountAddr + 4u > ARM_MEM_SIZE) return false;

    uint32_t count = pf_r32(kPolyCountAddr);
    if (count < 4u || count > kMaxCapturedPolys) return false;
    if (kPolyArrayAddr + count * kPolyStride > ARM_MEM_SIZE) return false;

    out.polys.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t base = kPolyArrayAddr + i * kPolyStride;
        uint32_t n_verts = pf_r32(base + 0x48u);
        if (n_verts != 3u && n_verts != 4u) continue;

        GuestPoly3D p{};
        p.n_verts = static_cast<uint8_t>(n_verts);
        p.mat_type = static_cast<uint8_t>(pf_r32(base + 0x4Cu) & 0xFFu);
        p.rgb555 = static_cast<uint16_t>((pf_r8(base + 0x44u) << 8) | pf_r8(base + 0x45u));

        bool valid = true;
        int positive_z = 0;
        for (uint32_t k = 0; k < n_verts; ++k) {
            int32_t sx = static_cast<int32_t>(pf_r32(base + k * 12u + 0u));
            int32_t sy = static_cast<int32_t>(pf_r32(base + k * 12u + 4u));
            int32_t sz = static_cast<int32_t>(pf_r32(base + k * 12u + 8u));
            // Sanity-reject uninitialized garbage coordinates.
            if (sx < -2048 || sx > 2368 || sy < -2048 || sy > 2288 || sz < -65536 || sz > 65536) {
                valid = false;
                break;
            }
            if (sz > 0) ++positive_z;
            p.sx[k] = sx;
            p.sy[k] = sy;
            p.sz[k] = sz;
        }
        if (valid && positive_z >= 3) {
            out.polys.push_back(p);
        }
    }
    return !out.polys.empty();
}

}  // namespace hauzer

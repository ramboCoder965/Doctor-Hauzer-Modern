#pragma once

#include <cstdint>
#include <vector>

namespace hauzer {

// A single 3D polygon captured directly from Doctor Hauzer's launchme 3D engine
// (polygon table at guest RAM 0x0005F2D8, count at 0x00036984).
struct GuestPoly3D {
    int32_t sx[4] = {};   // Projected screen X (0..320)
    int32_t sy[4] = {};   // Projected screen Y (0..240)
    int32_t sz[4] = {};   // True 3D view-space depth Z
    uint16_t rgb555 = 0;  // Solid 16-bit color when mat_type == 0
    uint8_t n_verts = 0;  // 3 (triangle) or 4 (quad)
    uint8_t mat_type = 0; // 0 = solid color, >=1 = textured cel
};

struct GuestScene3D {
    uint64_t seq = 0;
    std::vector<GuestPoly3D> polys;
};

// Reads the active frame's 3D polygon list from guest DRAM when launchme is running
// in a 3D room. Returns true if valid 3D room geometry was captured (> 0 polygons).
bool capture_guest_3d_scene(GuestScene3D& out);

}  // namespace hauzer

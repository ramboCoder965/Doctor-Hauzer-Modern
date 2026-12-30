#include "vr_stereo_math.h"
#include "xr_screen_math.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace hauzer;
using namespace hauzer::xr;

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            return 1;                                                                    \
        }                                                                                \
    } while (0)

int main() {
    // 1. Virtual screen preserves 4:3 aspect ratio and recenters upright at viewer yaw.
    VirtualScreen screen;
    CHECK(std::fabs((screen.width_meters / screen.height_meters) - (4.0f / 3.0f)) < 1e-4f);

    screen.recenter({1.0f, 1.4f, 0.5f}, 0.0f);
    CHECK(std::fabs(screen.pose.position.x - 1.0f) < 1e-4f);
    CHECK(std::fabs(screen.pose.position.y - 1.4f) < 1e-4f);
    CHECK(std::fabs(screen.pose.position.z - (0.5f - screen.distance_meters)) < 1e-4f);
    CHECK(std::fabs(screen.pose.orientation.x) < 1e-4f);
    CHECK(std::fabs(screen.pose.orientation.z) < 1e-4f);

    // 90 degrees left yaw -> screen sits at -X from head position.
    const float half_pi = 1.57079632679f;
    screen.recenter({0.0f, 1.2f, 0.0f}, half_pi);
    CHECK(std::fabs(screen.pose.position.x - (-screen.distance_meters)) < 1e-3f);
    CHECK(std::fabs(screen.pose.position.y - 1.2f) < 1e-3f);
    CHECK(std::fabs(screen.pose.position.z) < 1e-3f);

    // 2. TextureUploadTracker uploads only on new sequence numbers (reuses texture across XR refresh).
    TextureUploadTracker tracker;
    std::vector<uint8_t> rgb(320 * 240 * 3, 0);
    rgb[0] = 10; rgb[1] = 20; rgb[2] = 30;

    CHECK(tracker.update_from_rgb24(rgb, 320, 240, 1));
    CHECK(tracker.upload_count() == 1);
    CHECK(tracker.rgba().size() == 320u * 240u * 4u);
    CHECK(tracker.rgba()[0] == 10 && tracker.rgba()[1] == 20 && tracker.rgba()[2] == 30 && tracker.rgba()[3] == 255);

    // Same seq -> must NOT re-upload.
    CHECK(!tracker.update_from_rgb24(rgb, 320, 240, 1));
    CHECK(tracker.upload_count() == 1);

    // New seq -> uploads once.
    CHECK(tracker.update_from_rgb24(rgb, 320, 240, 2));
    CHECK(tracker.upload_count() == 2);

    // 3. Dual-controller mapping covers all 3DO buttons + recenter + host settings.
    XrControllerState st{};
    st.left_stick_x = -0.8f;
    st.left_stick_y = 0.8f;
    st.btn_a = true;
    st.btn_b = true;
    st.btn_x = true;
    st.btn_y = true;
    st.left_trigger = true;
    st.right_trigger = true;
    st.menu_button = true;
    st.left_grip = true;
    st.right_grip = true;
    st.left_thumbstick_click = true;
    st.right_thumbstick_click = true;

    MappedXrInput mapped = map_xr_controllers(st);
    CHECK((mapped.pad_bits & PAD_LEFT) != 0);
    CHECK((mapped.pad_bits & PAD_UP) != 0);
    CHECK((mapped.pad_bits & PAD_A) != 0);
    CHECK((mapped.pad_bits & PAD_B) != 0);
    CHECK((mapped.pad_bits & PAD_C) != 0);
    CHECK((mapped.pad_bits & PAD_X) != 0);
    CHECK((mapped.pad_bits & PAD_P) != 0);
    CHECK((mapped.pad_bits & PAD_L) != 0);
    CHECK((mapped.pad_bits & PAD_R) != 0);
    CHECK(mapped.recenter_requested);
    CHECK(mapped.host_menu_requested);

    // Single stick click (only R3 without L3) must NOT open the L3+R3 host menu.
    st.left_thumbstick_click = false;
    CHECK(!map_xr_controllers(st).host_menu_requested);

    // 4. 6DoF Head-Look steering converts head yaw into PAD_LEFT / PAD_RIGHT beyond deadzone.
    HeadLookTracker head_look;
    CHECK(head_look.update(0.0f, true) == 0);
    CHECK(head_look.update(0.10f, true) == 0);          // inside deadzone
    CHECK(head_look.update(0.35f, true) == PAD_LEFT);   // turned left
    CHECK(head_look.update(-0.35f, true) == PAD_RIGHT); // turned right
    CHECK(head_look.update(0.50f, false) == 0);         // disabled

    // 5. Immersive curved VR cylinder centers on head position with 4:3 aspect.
    ImmersiveCylinder cyl;
    cyl.recenter({0.5f, 1.5f, -0.2f}, 0.0f);
    CHECK(std::fabs(cyl.pose.position.x - 0.5f) < 1e-4f);
    CHECK(std::fabs(cyl.pose.position.y - 1.5f) < 1e-4f);
    CHECK(std::fabs(cyl.aspect_ratio - (4.0f / 3.0f)) < 1e-4f);

    // 6. Stereoscopic Vulkan FOV projection, view inverse, and 3D gothic VR scene mesh.
    Mat4 proj = make_vulkan_fov_projection(-0.8f, 0.8f, 0.7f, -0.7f, 0.05f, 50.0f);
    CHECK(proj.m[0] > 0.0f);
    CHECK(proj.m[5] < 0.0f);   // Vulkan inverted Y
    CHECK(proj.m[11] == -1.0f);

    Mat4 view = make_view_matrix({{0, 0, 0, 1}, {1.0f, 1.5f, 2.0f}});
    CHECK(std::fabs(view.m[12] - (-1.0f)) < 1e-4f);
    CHECK(std::fabs(view.m[13] - (-1.5f)) < 1e-4f);
    CHECK(std::fabs(view.m[14] - (-2.0f)) < 1e-4f);

    std::vector<VrVertex> verts;
    std::vector<uint16_t> indices;
    build_vr_scene_mesh({0.0f, 1.2f, 0.0f}, 0.0f, verts, indices);
    CHECK(verts.size() > 60);
    CHECK(indices.size() > 180);
    CHECK(sizeof(VrPushConstants) == 96);

    // 7. Live 3D room polygon reconstruction from launchme (sx, sy, sz) produces valid 3D triangles & normals.
    GuestScene3D room_scene;
    GuestPoly3D wall{};
    wall.n_verts = 4;
    wall.sx[0] = 60;  wall.sy[0] = 40;  wall.sz[0] = 400;
    wall.sx[1] = 260; wall.sy[1] = 40;  wall.sz[1] = 400;
    wall.sx[2] = 260; wall.sy[2] = 200; wall.sz[2] = 400;
    wall.sx[3] = 60;  wall.sy[3] = 200; wall.sz[3] = 400;
    room_scene.polys.push_back(wall);
    build_live_3d_room_mesh(room_scene, {0.0f, 1.2f, 0.0f}, 0.0f, verts, indices);
    CHECK(verts.size() == 4);
    CHECK(indices.size() == 6);
    CHECK(verts[0].pos[2] < -1.0f);  // Placed at true 3D depth in front of viewer
    CHECK(verts[0].normal[2] > 0.5f);  // Normal faces toward viewer for dynamic lantern lighting

    // 8. Edge cases: combined yaw+pitch quaternion extraction, zero/NaN poses & FOVs, huge 3D meshes.
    const float yaw45 = 0.78539816339f;   // +45 deg
    const float pitch60 = 1.0471975512f;  // +60 deg
    const float cy = std::cos(yaw45 * 0.5f), sy = std::sin(yaw45 * 0.5f);
    const float cp = std::cos(pitch60 * 0.5f), sp = std::sin(pitch60 * 0.5f);
    // q = q_yaw * q_pitch
    Quat q_yp{cy * sp, sy * cp, -sy * sp, cy * cp};
    CHECK(std::fabs(VirtualScreen::extract_yaw(q_yp) - yaw45) < 1e-4f);
    CHECK(VirtualScreen::extract_yaw({0.0f, 0.0f, 0.0f, 0.0f}) == 0.0f);
    CHECK(VirtualScreen::extract_yaw({NAN, 0.0f, 0.0f, 1.0f}) == 0.0f);

    // HeadLookTracker wraparound across +/-pi and NaN safety.
    HeadLookTracker hl_wrap;
    hl_wrap.recenter(3.05f);
    CHECK(hl_wrap.update(-3.00f, true) == PAD_LEFT);   // +0.233 rad across +pi wrap
    CHECK(hl_wrap.update(NAN, true) == 0);

    // Degenerate FOV and invalid quaternion must produce finite matrices.
    Mat4 bad_proj = make_vulkan_fov_projection(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    for (float v : bad_proj.m) CHECK(std::isfinite(v));
    Mat4 bad_view = make_view_matrix({{0.0f, 0.0f, 0.0f, 0.0f}, {NAN, 1.0f, 2.0f}});
    for (float v : bad_view.m) CHECK(std::isfinite(v));

    // Huge 3D room scene must safely cap below GPU vertex/index buffer limits.
    GuestScene3D huge_scene;
    huge_scene.polys.assign(3000, wall);
    build_live_3d_room_mesh(huge_scene, {0.0f, 1.2f, 0.0f}, 0.0f, verts, indices);
    CHECK(verts.size() <= 8000);
    CHECK(indices.size() <= 16000);

    std::printf("test_xr_presenter: ALL PASSED\n");
    return 0;
}

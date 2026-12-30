#pragma once

#include "hauzer_prefs.h"
#include "hauzer_session.h"
#include "xr_screen_math.h"

#include <functional>
#include <string>

namespace hauzer::xr {

enum class LayerMode {
    QuadPreferred,       // XR_TYPE_COMPOSITION_LAYER_QUAD with projection fallback
    ProjectionFallback,  // Always render into XR_TYPE_COMPOSITION_LAYER_PROJECTION
};

struct PresenterConfig {
    std::string app_name = "DoctorHauzerVR";
    std::string prefs_dir;
    LayerMode layer_mode = LayerMode::QuadPreferred;
    void* android_vm = nullptr;        // JavaVM* on Android, nullptr on Linux
    void* android_activity = nullptr;  // jobject on Android, nullptr on Linux
};

// Shared OpenXR + Vulkan seated virtual screen presenter for Quest 3 and Steam Frame.
class XrPresenter {
public:
    XrPresenter();
    ~XrPresenter();

    XrPresenter(const XrPresenter&) = delete;
    XrPresenter& operator=(const XrPresenter&) = delete;

    bool init(const PresenterConfig& cfg);
    void shutdown();

    // Run the XR frame loop until the runtime requests exit or session completes.
    // Automatically handles language picker overlay, pause/resume on XR focus changes,
    // seated recentering, and lazy texture upload on new guest fields.
    // `pump_platform_events` (optional, used by Android NativeActivity) returns false to exit.
    int run(HostSession& session, const SessionConfig& session_cfg,
            std::function<bool()> pump_platform_events = nullptr);

    bool is_quad_layer_active() const { return use_quad_layer_; }
    const VirtualScreen& screen() const { return screen_; }

private:
    struct Impl;
    Impl* impl_ = nullptr;
    PresenterConfig cfg_{};
    VirtualScreen screen_{};
    TextureUploadTracker uploader_{};
    bool use_quad_layer_ = true;
    bool initialized_ = false;
};

}  // namespace hauzer::xr

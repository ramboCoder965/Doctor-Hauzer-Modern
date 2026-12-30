#include "hauzer_prefs.h"
#include "hauzer_session.h"
#include "xr_presenter.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

int main(int argc, char** argv) {
    using namespace hauzer;
    using namespace hauzer::xr;

    SessionConfig cfg;
    cfg.boot_disc = true;
    cfg.trace_level = 0;
    cfg.wait_forever = true;
    cfg.realtime_pacing = true;

    PresenterConfig xr_cfg;
    std::string nvram_override;

    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--disc") && i + 1 < argc) {
            cfg.disc_root = argv[++i];
            cfg.boot_disc = true;
        } else if (!std::strcmp(argv[i], "--synthetic")) {
            cfg.synthetic_test_pattern = true;
        } else if (!std::strcmp(argv[i], "--nvram") && i + 1 < argc) {
            nvram_override = argv[++i];
        } else if (!std::strcmp(argv[i], "--prefs") && i + 1 < argc) {
            xr_cfg.prefs_dir = argv[++i];
        } else if (!std::strcmp(argv[i], "--force-projection")) {
            xr_cfg.layer_mode = LayerMode::ProjectionFallback;
        } else if (!std::strcmp(argv[i], "--help") || !std::strcmp(argv[i], "-h")) {
            std::printf("usage: hauzer_xr [--disc DIR | --synthetic] [--nvram DIR] [--prefs DIR]\n"
                        "                 [--force-projection]\n");
            return 0;
        }
    }

    if (!cfg.synthetic_test_pattern && cfg.disc_root.empty()) {
        std::fprintf(stderr, "hauzer_xr: pass --disc DIR or --synthetic\n");
        return 2;
    }

    cfg.nvram_dir = default_nvram_dir(nvram_override);

    XrPresenter presenter;
    if (!presenter.init(xr_cfg)) {
        std::fprintf(stderr, "hauzer_xr: OpenXR runtime initialization failed\n");
        return 2;
    }

    HostSession session;
    int rc = presenter.run(session, cfg);
    presenter.shutdown();
    return rc;
}

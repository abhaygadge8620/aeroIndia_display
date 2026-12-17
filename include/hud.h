#ifndef MAIN_DISPLAY_HUD_H
#define MAIN_DISPLAY_HUD_H
#include "config_loader.h"
#include "main.h"
#include <cairo.h>
#include <gdk-pixbuf/gdk-pixbuf.h>

/* Logical artboard retained from the supplied reference HUD. */
#define HUD_LOGICAL_WIDTH 1536.
#define HUD_LOGICAL_HEIGHT 960.
typedef enum {
    HUD_GRID_HORIZONTAL, HUD_GRID_VERTICAL, HUD_GRID_BOTH,
    HUD_GRID_CROSSHAIR, HUD_GRID_CIRCLE_CROSSHAIR, HUD_GRID_BLANK
} HudGridMode;

/* Independent read-only detail views; never combined, never drawn over
 * video coordinates. */
typedef enum {
    HUD_DIAG_VIEW_OFF, HUD_DIAG_VIEW_SENSORS, HUD_DIAG_VIEW_RADAR,
    HUD_DIAG_VIEW_ADSB, HUD_DIAG_VIEW_COUNT
} HudDiagnosticsView;

/* main.py draw_hud_panels() left column, values already formatted. */
typedef struct {
    char range[32], target_speed[32], elevation[32], fov[32];
    char mode[32], tracking_status[32], tracking_profile[32];
} HudLeftPanel;

/* main.py draw_hud_panels() bottom strip.  MOTION/NAV and the ULM article /
 * BCU states come from MainDiagnostics; these are the remaining hud_data. */
typedef struct {
    char skr[3][16];             /* TGT SPD, CHASE, HEAT FIL */
    char tgt_vel[3][24];         /* HOR, VER, SLIP */
    char wsds[2][16];            /* WIND SPD, WIND DIR */
    char video[3][48];           /* SRC, FPS (blank in main.py), RES */
    bool ulm_enabled[4];         /* [ULM] First_Left, First_Right, Second_Left, Second_Right */
    bool misfire_visible;        /* MISFIRE blink phase */
    bool bcu_timer_active;       /* BCU Life puncture countdown */
    double bcu_timer_remaining_sec;
} HudBottomStrip;

typedef struct {
    bool valid;
    double range_m, bearing_deg, elevation_deg;
    char target_id[32];
} HudTargetGenerator;

typedef struct {
    const AppConfig *config;
    GdkPixbuf *background, *mockup;
    HudGridMode grid;
    bool show_mockup;
    /* Optional live inputs.  When all are NULL/zero the scene is the fixed
     * reference illustration, exactly as before. */
    cairo_surface_t *video;              /* live frame, aspect-fitted */
    const char *banner;                  /* NULL: reference banner, "": none */
    const MainDiagnostics *diagnostics;  /* NULL: reference status artwork */
    HudDiagnosticsView diagnostics_view;
    bool show_status_band;               /* labelled badges + bottom-band text */
    bool video_unavailable;              /* main.py "VIDEO UNAVAILABLE" line */
    const AdsbPpiScene *ppi;             /* ADS-B scope in artboard pixels, or NULL */
    const HudLeftPanel *left_panel;      /* RANGE..TRACKING PROFILE, or NULL */
    const HudBottomStrip *bottom;        /* bottom strip (needs diagnostics), or NULL */
    const HudTargetGenerator *target_generator;
} HudScene;
void hud_draw_scene(const HudScene *scene, cairo_t *cr, int width, int height);

/* Fixed illustration: independent of video, measurements, and controls. */
void hud_draw(cairo_t *cr, int width, int height, const AppConfig *config,
              const char *video, HudGridMode grid);

const char *hud_diagnostics_view_name(HudDiagnosticsView view);
#endif

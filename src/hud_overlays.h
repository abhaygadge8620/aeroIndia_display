#ifndef MAIN_DISPLAY_HUD_OVERLAYS_H
#define MAIN_DISPLAY_HUD_OVERLAYS_H
/* modules/window_manager.py overlays (legacy/window_manager.h) drawn with
 * cairo on the HUD artboard.  Plain types only: legacy/window_manager.h and
 * config_loader.h both define TrackerOutputSettings, so the GUI never
 * includes the legacy header directly. */
#include <cairo.h>
#include <stdbool.h>
#include <stddef.h>

#define HUD_OVERLAY_SPOTLIGHTS 4

typedef struct HudOverlays HudOverlays;

/* draw_spotlight_overlay() inputs: get_camera_offset_mm() and
 * get_spotlight_offsets_mm() of main.py, plus the article toggles. */
typedef struct {
    double camera_offset_mm[2];
    const char *labels[HUD_OVERLAY_SPOTLIGHTS];
    double offsets_mm[HUD_OVERLAY_SPOTLIGHTS][2];
    bool enabled[HUD_OVERLAY_SPOTLIGHTS];
    double beamwidth_deg, min_range_m, max_range_m;
} HudSpotlights;

/* draw_tracker_overlay() inputs: the tracker snapshot fields it reads. */
typedef struct {
    bool active;
    int track_cam_id;
    int tracker_ret_x, tracker_ret_y, tracker_bb_w, tracker_bb_h;
    int thermal_ret_x, thermal_ret_y, low_light_ret_x, low_light_ret_y, day_ret_x, day_ret_y;
    double thermal_fov_deg, low_light_fov_deg, day_fov_deg;
} HudTrackerSnapshot;

/* width x height is the display the WindowManager draws on (the artboard). */
HudOverlays *hud_overlays_create(int width, int height, double fov_h_deg, double fov_v_deg);
void hud_overlays_destroy(HudOverlays *overlays);
/* set_active_camera_fov(); horizontal_fov_deg <= 0 restores the defaults. */
void hud_overlays_set_camera_fov(HudOverlays *overlays, double horizontal_fov_deg,
                                 int source_w, int source_h);
/* clamp_display_point_to_content() / map_display_point_to_remote(). */
bool hud_overlays_clamp_point(const HudOverlays *overlays, int source_w, int source_h,
                              int x, int y, int *out_x, int *out_y);
bool hud_overlays_point_to_remote(const HudOverlays *overlays, int source_w, int source_h,
                                  int x, int y, int remote_w, int remote_h,
                                  bool has_canvas, int canvas_w, int canvas_h,
                                  int *remote_x, int *remote_y);
/* draw_tracker_overlay(): reticle, tracker box and P/T offset label.  cr in
 * artboard units; use_source_frame_mapping is main.py is_sdi_source(). */
void hud_overlays_draw_tracker(HudOverlays *overlays, cairo_t *cr, int source_w, int source_h,
                               const HudTrackerSnapshot *snapshot, const char *camera_key,
                               bool use_source_frame_mapping, bool has_canvas,
                               int canvas_w, int canvas_h, bool drive_tracking_active,
                               bool in_interception_zone);
/* After draw_tracker_overlay(): get_tracker_publish_metadata()["tracker_valid"]
 * with both get_tracker_publish_deg() offsets (false otherwise), and
 * get_tracker_slip_display(). */
bool hud_overlays_tracker_publish(const HudOverlays *overlays, double *pan_deg, double *tilt_deg);
void hud_overlays_slip_text(const HudOverlays *overlays, char *output, size_t capacity);
/* cr must already be in artboard units.  draw_static_tracking_box_helper()
 * then draw_spotlight_overlay(), as main.py does after the graticule. */
void hud_overlays_draw_static(HudOverlays *overlays, cairo_t *cr, int source_w, int source_h,
                              const HudSpotlights *spotlights);
/* draw_point_designation_overlay() when slew_point, else
 * draw_manual_track_selection().  start/current are {x, y} or NULL. */
void hud_overlays_draw_selection(HudOverlays *overlays, cairo_t *cr, int source_w, int source_h,
                                 bool slew_point, const int *start, const int *current,
                                 const char *prompt);
#endif

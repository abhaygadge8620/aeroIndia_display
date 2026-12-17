#include "hud_overlays.h"
#include "legacy/window_manager.h"
#include <pango/pangocairo.h>

struct HudOverlays {
    WindowManager manager;
    cairo_t *cr;                 /* backend target for the current draw */
    unsigned char pixel[3];      /* WmFrame needs data; cairo does the drawing */
};

/* Python _hud_palette entries (RGB). */
static const WmRgba line_major = {201, 204, 200, 255};
static const WmRgba text_primary = {230, 232, 230, 255};

static void set_bgr(cairo_t *cr, WmBgr color, double alpha) {
    cairo_set_source_rgba(cr, color.red / 255.0, color.green / 255.0, color.blue / 255.0, alpha);
}

static bool draw_line(void *context, WmFrame *frame, WmPoint start, WmPoint end,
                      WmBgr color, int thickness, bool antialiased) {
    cairo_t *cr = ((HudOverlays *)context)->cr;
    (void)frame;
    (void)antialiased;
    set_bgr(cr, color, 1.0);
    cairo_set_line_width(cr, thickness > 0 ? thickness : 1);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_move_to(cr, start.x + .5, start.y + .5);
    cairo_line_to(cr, end.x + .5, end.y + .5);
    cairo_stroke(cr);
    return true;
}

/* cv2.rectangle; opacity < 1 is the frame.copy() + addWeighted() blend. */
static bool draw_rectangle(void *context, WmFrame *frame, WmPoint top_left,
                           WmPoint bottom_right, WmBgr color, int thickness, bool filled,
                           bool antialiased, double opacity) {
    cairo_t *cr = ((HudOverlays *)context)->cr;
    double x = MIN(top_left.x, bottom_right.x), y = MIN(top_left.y, bottom_right.y);
    double w = ABS(bottom_right.x - top_left.x), h = ABS(bottom_right.y - top_left.y);
    (void)frame;
    (void)antialiased;
    set_bgr(cr, color, opacity);
    if (filled || thickness < 0) {
        cairo_rectangle(cr, x, y, w + 1, h + 1);
        cairo_fill(cr);
    } else {
        cairo_set_line_width(cr, thickness);
        cairo_set_line_join(cr, CAIRO_LINE_JOIN_MITER);
        cairo_rectangle(cr, x + .5, y + .5, w, h);
        cairo_stroke(cr);
    }
    return true;
}

static bool draw_circle(void *context, WmFrame *frame, WmPoint center, int radius,
                        WmBgr color, int thickness, bool antialiased) {
    cairo_t *cr = ((HudOverlays *)context)->cr;
    (void)frame;
    (void)antialiased;
    set_bgr(cr, color, 1.0);
    cairo_new_sub_path(cr);
    cairo_arc(cr, center.x + .5, center.y + .5, radius, 0, 2 * G_PI);
    if (thickness < 0) {
        cairo_fill(cr);
    } else {
        cairo_set_line_width(cr, thickness);
        cairo_stroke(cr);
    }
    return true;
}

static PangoLayout *layout_for(cairo_t *cr, const char *text, double size, bool bold) {
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *font = pango_font_description_new();
    pango_font_description_set_family(font, "Inter");
    pango_font_description_set_absolute_size(font, size * PANGO_SCALE);
    pango_font_description_set_weight(font, bold ? PANGO_WEIGHT_SEMIBOLD : PANGO_WEIGHT_MEDIUM);
    pango_layout_set_font_description(layout, font);
    pango_layout_set_text(layout, text, -1);
    pango_font_description_free(font);
    return layout;
}

/* FONT_HERSHEY_SIMPLEX stands ~30 px tall per unit of font_scale. */
static PangoLayout *cv_layout(cairo_t *cr, const char *text, double font_scale, int thickness) {
    return layout_for(cr, text, 30.0 * font_scale, thickness >= 2);
}

/* cv2.getTextSize: height above the baseline, baseline = depth below it. */
static bool measure_cv_text(void *context, const char *text, double font_scale, int thickness,
                            int *width, int *height, int *baseline) {
    PangoLayout *layout = cv_layout(((HudOverlays *)context)->cr, text, font_scale, thickness);
    PangoRectangle ink, logical;
    int ascent = pango_layout_get_baseline(layout) / PANGO_SCALE;
    pango_layout_get_pixel_extents(layout, &ink, &logical);
    *width = logical.width;
    *height = MAX(1, ascent - ink.y);
    *baseline = MAX(0, logical.height - ascent);
    g_object_unref(layout);
    return true;
}

static void show_layout(cairo_t *cr, PangoLayout *layout, double x, double y, bool outline,
                        WmBgr outline_color, double outline_width) {
    if (outline) {
        cairo_save(cr);
        cairo_move_to(cr, x, y);
        pango_cairo_layout_path(cr, layout);
        set_bgr(cr, outline_color, 1.0);
        cairo_set_line_width(cr, outline_width);
        cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
        cairo_stroke(cr);
        cairo_restore(cr);
    }
    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, layout);
}

/* cv2.putText: origin is the left end of the baseline. */
static bool draw_cv_text(void *context, WmFrame *frame, const char *text, WmPoint origin,
                         WmBgr color, double font_scale, int thickness, bool outline_enabled,
                         WmBgr outline_color) {
    cairo_t *cr = ((HudOverlays *)context)->cr;
    PangoLayout *layout = cv_layout(cr, text, font_scale, thickness);
    double ascent = pango_layout_get_baseline(layout) / (double)PANGO_SCALE;
    (void)frame;
    set_bgr(cr, color, 1.0);
    show_layout(cr, layout, origin.x, origin.y - ascent, outline_enabled, outline_color,
                1.0 + thickness);
    g_object_unref(layout);
    return true;
}

/* WindowManager.draw_text(): PIL anchors ("mb" = middle, bottom). */
static bool draw_text(void *context, WmFrame *frame, const char *text, WmPoint anchor,
                      const char *anchor_name, const char *font_role, int font_size,
                      WmRgba color, double alpha) {
    cairo_t *cr = ((HudOverlays *)context)->cr;
    PangoLayout *layout = layout_for(cr, text, font_size, false);
    int w, h;
    double x = anchor.x, y = anchor.y;
    double ascent = pango_layout_get_baseline(layout) / (double)PANGO_SCALE;
    (void)frame;
    (void)font_role;
    pango_layout_get_pixel_size(layout, &w, &h);
    if (anchor_name[0] == 'm') x -= w / 2.0;
    else if (anchor_name[0] == 'r') x -= w;
    if (anchor_name[0] && anchor_name[1] == 'm') y -= h / 2.0;
    else if (anchor_name[0] && anchor_name[1] == 's') y -= ascent;
    else if (anchor_name[0] && (anchor_name[1] == 'b' || anchor_name[1] == 'd')) y -= h;
    cairo_set_source_rgba(cr, color.red / 255.0, color.green / 255.0, color.blue / 255.0,
                          alpha * color.alpha / 255.0);
    show_layout(cr, layout, x, y, true, (WmBgr){18, 18, 18}, 2.2);
    g_object_unref(layout);
    return true;
}

HudOverlays *hud_overlays_create(int width, int height, double fov_h_deg, double fov_v_deg) {
    static const char *const modes[] = {"Blank"};
    HudOverlays *overlays = g_new0(HudOverlays, 1);
    WindowManagerBackend backend = {0};
    WindowManagerSettings settings = {0};
    backend.context = overlays;
    backend.draw_line = draw_line;
    backend.draw_rectangle = draw_rectangle;
    backend.draw_circle = draw_circle;
    backend.measure_cv_text = measure_cv_text;
    backend.draw_cv_text = draw_cv_text;
    backend.draw_text = draw_text;
    settings.frame_width = width;
    settings.frame_height = height;
    settings.fov_horizontal = fov_h_deg;
    settings.fov_vertical = fov_v_deg;
    settings.hud_text_outline_enabled = true;
    settings.line_major = line_major;
    settings.text_primary = text_primary;
    settings.graticule_modes = modes;
    settings.graticule_mode_count = G_N_ELEMENTS(modes);
    if (!window_manager_init(&overlays->manager, &backend, (WmSize){width, height},
                             "Main Display", &settings, NULL, NULL, 0)) {
        g_printerr("HUD overlays unavailable: %s\n", window_manager_last_error(&overlays->manager));
        g_free(overlays);
        return NULL;
    }
    return overlays;
}

void hud_overlays_destroy(HudOverlays *overlays) {
    if (!overlays) return;
    window_manager_dispose(&overlays->manager);
    g_free(overlays);
}

void hud_overlays_set_camera_fov(HudOverlays *overlays, double horizontal_fov_deg,
                                 int source_w, int source_h) {
    if (overlays)
        window_manager_set_active_camera_fov(&overlays->manager, horizontal_fov_deg > 0,
            horizontal_fov_deg, true, (WmSize){source_w, source_h});
}

bool hud_overlays_clamp_point(const HudOverlays *overlays, int source_w, int source_h,
                              int x, int y, int *out_x, int *out_y) {
    WmPoint clamped;
    if (!overlays || !window_manager_clamp_display_point_to_content(&overlays->manager,
            (WmPoint){x, y}, (WmSize){source_w, source_h}, &clamped))
        return false;
    *out_x = clamped.x;
    *out_y = clamped.y;
    return true;
}

bool hud_overlays_point_to_remote(const HudOverlays *overlays, int source_w, int source_h,
                                  int x, int y, int remote_w, int remote_h,
                                  bool has_canvas, int canvas_w, int canvas_h,
                                  int *remote_x, int *remote_y) {
    WmPoint remote;
    if (!overlays || !window_manager_map_display_point_to_remote(&overlays->manager,
            (WmPoint){x, y}, (WmSize){source_w, source_h}, (WmSize){remote_w, remote_h},
            has_canvas, (WmSize){canvas_w, canvas_h}, &remote))
        return false;
    *remote_x = remote.x;
    *remote_y = remote.y;
    return true;
}

static WmFrame begin(HudOverlays *overlays, cairo_t *cr) {
    overlays->cr = cr;
    cairo_save(cr);
    return (WmFrame){overlays->pixel, overlays->manager.display_width,
                     overlays->manager.display_height, 3,
                     (size_t)overlays->manager.display_width * 3U};
}

static void end(HudOverlays *overlays) {
    cairo_restore(overlays->cr);
    overlays->cr = NULL;
}

void hud_overlays_draw_tracker(HudOverlays *overlays, cairo_t *cr, int source_w, int source_h,
                               const HudTrackerSnapshot *snapshot, const char *camera_key,
                               bool use_source_frame_mapping, bool has_canvas,
                               int canvas_w, int canvas_h, bool drive_tracking_active,
                               bool in_interception_zone) {
    if (!overlays || !snapshot) return;
    WmTrackerSnapshot wm = {
        .active = snapshot->active,
        .tracker_ret_x = snapshot->tracker_ret_x, .tracker_ret_y = snapshot->tracker_ret_y,
        .tracker_bb_w = snapshot->tracker_bb_w, .tracker_bb_h = snapshot->tracker_bb_h,
        .thermal_ret_x = snapshot->thermal_ret_x, .thermal_ret_y = snapshot->thermal_ret_y,
        .low_light_ret_x = snapshot->low_light_ret_x, .low_light_ret_y = snapshot->low_light_ret_y,
        .day_ret_x = snapshot->day_ret_x, .day_ret_y = snapshot->day_ret_y,
        .track_cam_id = snapshot->track_cam_id,
        .thermal_fov_deg = snapshot->thermal_fov_deg,
        .low_light_fov_deg = snapshot->low_light_fov_deg,
        .day_fov_deg = snapshot->day_fov_deg,
    };
    WmFrame frame = begin(overlays, cr);
    window_manager_draw_tracker_overlay(&overlays->manager, &frame, &wm, camera_key,
        (WmSize){source_w, source_h}, use_source_frame_mapping, has_canvas,
        (WmSize){canvas_w, canvas_h}, drive_tracking_active, in_interception_zone);
    end(overlays);
}

bool hud_overlays_tracker_publish(const HudOverlays *overlays, double *pan_deg, double *tilt_deg) {
    WmTrackerTelemetryMetadata metadata;
    bool has_pan, has_tilt;
    if (!overlays ||
        !window_manager_get_tracker_publish_metadata(&overlays->manager, 0.0, false, &metadata) ||
        !metadata.tracker_valid ||
        !window_manager_get_tracker_publish_deg(&overlays->manager, &has_pan, pan_deg, &has_tilt,
                                                tilt_deg))
        return false;
    return has_pan && has_tilt;
}

void hud_overlays_slip_text(const HudOverlays *overlays, char *output, size_t capacity) {
    if (!overlays || !window_manager_get_tracker_slip_display(&overlays->manager, output, capacity))
        g_strlcpy(output, "--/--", capacity);
}

/* Menu toggles -> toggle_spotlight_article() state. */
static void sync_spotlight(WindowManager *manager, const char *label, bool enabled) {
    if (window_manager_is_spotlight_article_enabled(manager, label) != enabled)
        window_manager_toggle_spotlight_article(manager, label);
}

void hud_overlays_draw_static(HudOverlays *overlays, cairo_t *cr, int source_w, int source_h,
                              const HudSpotlights *spotlights) {
    WmSpotlightOffset offsets[HUD_OVERLAY_SPOTLIGHTS];
    if (!overlays) return;
    WmFrame frame = begin(overlays, cr);
    WmSize source = {source_w, source_h};
    /* Disabled: duplicates the HUD artwork's corner brackets (hud.c corners()).
    window_manager_draw_static_tracking_box_helper(&overlays->manager, &frame, true, source, 0.70); */
    if (spotlights) {
        for (int i = 0; i < HUD_OVERLAY_SPOTLIGHTS; ++i) {
            sync_spotlight(&overlays->manager, spotlights->labels[i], spotlights->enabled[i]);
            offsets[i] = (WmSpotlightOffset){spotlights->labels[i],
                spotlights->offsets_mm[i][0], spotlights->offsets_mm[i][1]};
        }
        /* The tracker snapshot and canvas resolution do not affect drawing. */
        window_manager_draw_spotlight_overlay(&overlays->manager, &frame, NULL, NULL, source,
            (WmPointF){spotlights->camera_offset_mm[0], spotlights->camera_offset_mm[1]},
            offsets, HUD_OVERLAY_SPOTLIGHTS, spotlights->beamwidth_deg,
            spotlights->min_range_m, spotlights->max_range_m, false, (WmSize){0, 0});
    }
    end(overlays);
}

void hud_overlays_draw_selection(HudOverlays *overlays, cairo_t *cr, int source_w, int source_h,
                                 bool slew_point, const int *start, const int *current,
                                 const char *prompt) {
    WmPoint start_point, current_point;
    if (!overlays) return;
    WmFrame frame = begin(overlays, cr);
    WmSize source = {source_w, source_h};
    if (start) start_point = (WmPoint){start[0], start[1]};
    if (current) current_point = (WmPoint){current[0], current[1]};
    if (slew_point)
        window_manager_draw_point_designation_overlay(&overlays->manager, &frame,
            current ? &current_point : NULL, source, prompt);
    else
        window_manager_draw_manual_track_selection(&overlays->manager, &frame,
            start ? &start_point : NULL, current ? &current_point : NULL, source, prompt);
    end(overlays);
}

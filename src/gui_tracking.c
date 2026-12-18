/* main.py camera-telemetry display and manual track flow: the tracker
 * snapshot through TrackerMotionEstimator, draw_tracker_overlay(), the
 * draw_hud_panels() left column, draw_spotlight_overlay(),
 * draw_point_designation_overlay() and draw_manual_track_selection().
 * Points are artboard pixels, which is the display the WindowManager maps
 * against. */
#include "gui_internal.h"
#include <math.h>
#include <stdarg.h>
#include <string.h>

/* Per-event view of main.py's current source and tracker_snapshot_for_actions. */
typedef struct {
    char label[VM_NAME_CAPACITY];
    char path[256];
    int index;
    const char *camera_key;          /* active_camera_key (resolve_effective_camera_key) */
    MainTrackerSnapshot tracker;
    int source_w, source_h;          /* source_frame_resolution */
} TrackContext;

static void update_target_velocity(App *app);
static void drive_display_deg(const App *app, double *pan, double *tilt);

static double now_sec(void) {
    return g_get_monotonic_time() / 1e6;
}

static void G_GNUC_PRINTF(2, 3) notice(App *app, const char *format, ...) {
    va_list args;
    va_start(args, format);
    g_vsnprintf(app->notice, sizeof(app->notice), format, args);
    va_end(args);
    app->notice_until = now_sec() + app->config->diagnostics.source_notice_sec;
}

/* _clear_manual_track_selection() */
static void clear_selection(App *app) {
    app->track_mode = GUI_TRACK_IDLE;
    app->track_selecting = app->track_has_start = app->track_has_current = false;
}

static void track_context(const App *app, TrackContext *ctx) {
    const VmSessionStatus *video = &app->diagnostics.video;
    const MainCameraTracker *tracker = &app->tracker;
    memset(ctx, 0, sizeof(*ctx));
    ctx->index = -1;
    if (app->have_diagnostics) {
        g_strlcpy(ctx->label, video->label, sizeof(ctx->label));
        ctx->index = video->active_index >= 0 ? video->active_index : video->requested_index;
        if (ctx->index >= 0)
            main_services_video_source_path(app->services, (size_t)ctx->index, ctx->path,
                                            sizeof(ctx->path));
    }
    ctx->tracker = (MainTrackerSnapshot){
        tracker->track_cam_id, tracker->thermal_ret_x, tracker->thermal_ret_y,
        tracker->low_light_ret_x, tracker->low_light_ret_y, tracker->day_ret_x,
        tracker->day_ret_y, tracker->thermal_fov_deg, tracker->low_light_fov_deg,
        tracker->day_fov_deg};
    ctx->camera_key = main_resolve_effective_camera_key(ctx->label, ctx->path,
        tracker->track_cam_id, app->active_camera_key);
    if (app->frame_surface) {
        ctx->source_w = cairo_image_surface_get_width(app->frame_surface);
        ctx->source_h = cairo_image_surface_get_height(app->frame_surface);
    } else {
        ctx->source_w = app->config->window.frame_width;
        ctx->source_h = app->config->window.frame_height;
    }
}

static const char *coordinate_camera_key(const TrackContext *ctx) {
    return main_resolve_coordinate_camera_key(ctx->label, ctx->path, &ctx->tracker,
                                              ctx->camera_key);
}

static const char *tracker_camera_key(const TrackContext *ctx) {
    return main_resolve_tracker_camera_key_for_source(ctx->label, ctx->path,
        ctx->tracker.tracker_track_cam_id, ctx->camera_key);
}

/* remote_tracker_overlay_available: a tracker box on the displayed camera. */
static bool remote_tracker_available(const App *app, const TrackContext *ctx) {
    const MainCameraTracker *t = &app->tracker;
    bool box = t->active || (t->tracker_ret_x > 0 && t->tracker_ret_y > 0 &&
                             t->tracker_bb_w > 0 && t->tracker_bb_h > 0);
    return box && strcmp(tracker_camera_key(ctx), ctx->camera_key) == 0;
}

static int manual_track_cam_id(const TrackContext *ctx) {
    return main_resolve_manual_track_cam_id(coordinate_camera_key(ctx));
}

/* _manual_track_remote_resolution() */
static MainResolution remote_resolution(const TrackContext *ctx) {
    MainResolution resolution = {ctx->source_w, ctx->source_h};
    int reticle_x = 0, reticle_y = 0;
    main_get_reticle_center_for_camera(&ctx->tracker, coordinate_camera_key(ctx),
                                       &reticle_x, &reticle_y);
    main_get_remote_resolution_from_reticle(reticle_x, reticle_y, resolution, &resolution);
    return resolution;
}

static bool is_sdi_source(const TrackContext *ctx) {
    char *label = g_ascii_strup(ctx->label, -1);
    g_strstrip(label);
    bool sdi = strcmp(label, "SDI") == 0 || g_str_has_prefix(label, "SDI:") ||
               g_str_has_prefix(ctx->path, "/dev/video");
    g_free(label);
    return sdi;
}

/* _configured_sdi_reference_resolution() */
static void sdi_canvas(const App *app, int *width, int *height) {
    const VideoSettings *video = &app->config->video;
    *width = video->v4l2_width > 0 ? video->v4l2_width : video->sdi_canvas_width;
    *height = video->v4l2_height > 0 ? video->v4l2_height : video->sdi_canvas_height;
}

/* map_display_point_to_remote() with _source_canvas_resolution(). */
static bool to_remote(const App *app, const TrackContext *ctx, const int point[2],
                      MainResolution remote, int out[2]) {
    int canvas_w, canvas_h;
    sdi_canvas(app, &canvas_w, &canvas_h);
    return hud_overlays_point_to_remote(app->overlays, ctx->source_w, ctx->source_h,
        point[0], point[1], remote.width, remote.height, is_sdi_source(ctx), canvas_w, canvas_h,
        &out[0], &out[1]);
}

/* _manual_track_default_box_size() */
static void default_box_size(const App *app, int *width, int *height) {
    const ManualTrackSettings *cfg = &app->config->manual_track;
    *width = cfg->default_box_width_px ? MAX(4, cfg->default_box_width_px) : 20;
    *height = cfg->default_box_height_px ? MAX(4, cfg->default_box_height_px) : 20;
}

/* _centered_box_within_bounds(): box = {x1, y1, w, h}. */
static bool centered_box_within_bounds(int center_x, int center_y, int box_w, int box_h,
                                       MainResolution bounds, int box[4]) {
    if (bounds.width <= 0 || bounds.height <= 0) return false;
    int width = MAX(1, MIN(box_w, bounds.width));
    int height = MAX(1, MIN(box_h, bounds.height));
    center_x = MIN(MAX(0, center_x), bounds.width - 1);
    center_y = MIN(MAX(0, center_y), bounds.height - 1);
    int x1 = center_x - width / 2, y1 = center_y - height / 2;
    int x2 = x1 + width - 1, y2 = y1 + height - 1;
    if (x1 < 0) { x2 -= x1; x1 = 0; }
    if (y1 < 0) { y2 -= y1; y1 = 0; }
    if (x2 >= bounds.width) { x1 = MAX(0, x1 - (x2 - (bounds.width - 1))); x2 = bounds.width - 1; }
    if (y2 >= bounds.height) { y1 = MAX(0, y1 - (y2 - (bounds.height - 1))); y2 = bounds.height - 1; }
    box[0] = x1;
    box[1] = y1;
    box[2] = x2 - x1 + 1;
    box[3] = y2 - y1 + 1;
    return true;
}

/* _start_remote_track_from_remote_box(); box NULL is an invalid selection. */
static void start_remote_track(App *app, const int *box, int cam_id) {
    if (!box) {
        notice(app, "Manual track failed: invalid selection");
        return;
    }
    if (box[2] < 4 || box[3] < 4) {
        notice(app, "Manual track failed: selection too small");
        return;
    }
    ExternalTrackBox payload = {box[0], box[1], box[0] + box[2] - 1, box[1] + box[3] - 1,
                                box[2], box[3]};
    int center_x = box[0] + box[2] / 2, center_y = box[1] + box[3] / 2;
    if (app->track_sender_ready &&
        ExternalTrackCommandSender_send_start(&app->track_sender, cam_id, center_x, center_y,
                                              &payload))
        notice(app, "Track Remote CAM %d C=(%d, %d) B=(%d, %d)-(%d, %d)", cam_id, center_x,
               center_y, payload.x1, payload.y1, payload.x2, payload.y2);
    else
        notice(app, "Manual track failed: multicast send error");
}

/* _start_default_manual_track_at_point("remote", point) */
static void start_default_track_at_point(App *app, const TrackContext *ctx, const int *point) {
    if (!point) {
        notice(app, "Manual track cancelled");
        return;
    }
    int cam_id = manual_track_cam_id(ctx), box_w, box_h, remote[2], box[4];
    MainResolution resolution = remote_resolution(ctx);
    default_box_size(app, &box_w, &box_h);
    if (!to_remote(app, ctx, point, resolution, remote)) {
        notice(app, "Manual track failed: selection outside active video area");
        return;
    }
    bool valid = centered_box_within_bounds(remote[0], remote[1], box_w, box_h, resolution, box);
    start_remote_track(app, valid ? box : NULL, cam_id);
}

/* _finalize_manual_track_selection() */
static void finalize_selection(App *app, const TrackContext *ctx) {
    int cam_id = manual_track_cam_id(ctx);
    bool complete = app->track_has_start && app->track_has_current;
    int start[2] = {app->track_start[0], app->track_start[1]};
    int end[2] = {app->track_current[0], app->track_current[1]};
    int remote_start[2], remote_end[2];
    clear_selection(app);
    if (!complete) {
        notice(app, "Manual track cancelled");
        return;
    }
    MainResolution resolution = remote_resolution(ctx);
    if (!to_remote(app, ctx, start, resolution, remote_start) ||
        !to_remote(app, ctx, end, resolution, remote_end)) {
        notice(app, "Manual track failed: selection outside active video area");
        return;
    }
    int x1 = MIN(remote_start[0], remote_end[0]), y1 = MIN(remote_start[1], remote_end[1]);
    int x2 = MAX(remote_start[0], remote_end[0]), y2 = MAX(remote_start[1], remote_end[1]);
    int box[4] = {x1, y1, x2 - x1 + 1, y2 - y1 + 1};
    start_remote_track(app, box, cam_id);
}

/* _send_slew_to_point() */
static void send_slew_to_point(App *app, const TrackContext *ctx, const int point[2]) {
    int cam_id = manual_track_cam_id(ctx), remote[2];
    if (!to_remote(app, ctx, point, remote_resolution(ctx), remote)) {
        notice(app, "Slew to point failed: selection outside active video area");
        return;
    }
    if (app->track_sender_ready &&
        ExternalTrackCommandSender_send_start(&app->track_sender, cam_id, remote[0], remote[1],
                                              NULL))
        notice(app, "Slew to Point CAM %d C=(%d, %d)", cam_id, remote[0], remote[1]);
    else
        notice(app, "Slew to point failed: multicast send error");
}

static void arm(App *app, GuiTrackMode mode, int source_index) {
    clear_selection(app);
    app->track_mode = mode;
    app->track_source = source_index;
}

void gui_tracking_init(App *app) {
    if (!app->services) return;
    const AppConfig *config = app->config;
    const ExternalTrackSettings *track = &config->external_track;
    app->overlays = hud_overlays_create((int)HUD_LOGICAL_WIDTH, (int)HUD_LOGICAL_HEIGHT,
                                        config->window.fov_horizontal,
                                        config->window.fov_vertical);
    app->track_sender_ready = ExternalTrackCommandSender_init(&app->track_sender,
        track->group_ip, track->port, track->ttl, track->iface, track->enabled);
    if (!app->track_sender_ready)
        g_printerr("External track sender unavailable (%s:%d)\n", track->group_ip, track->port);
    app->tracker_estimator_ready = tracker_motion_estimator_init_default(&app->tracker_estimator);
    app->target_velocity_ready = target_velocity_estimator_init_default(&app->target_velocity);
    g_strlcpy(app->tgt_vel[0], "--", sizeof(app->tgt_vel[0]));
    g_strlcpy(app->tgt_vel[1], "--", sizeof(app->tgt_vel[1]));
}

void gui_tracking_dispose(App *app) {
    if (app->track_sender_ready) ExternalTrackCommandSender_close(&app->track_sender);
    app->track_sender_ready = false;
    if (app->tracker_estimator_ready) tracker_motion_estimator_destroy(&app->tracker_estimator);
    app->tracker_estimator_ready = false;
    if (app->target_velocity_ready) target_velocity_estimator_destroy(&app->target_velocity);
    app->target_velocity_ready = false;
    hud_overlays_destroy(app->overlays);
    app->overlays = NULL;
}

/* tracker_estimator.update(snapshot, now_ms=updated_ms or now): smooths the
 * tracker reticle and box between measurements. */
static void estimate_motion(App *app, MainCameraTracker *t) {
    TrackerTelemetrySnapshot in = {0}, out;
    in.active = t->active;
    in.camera_id = t->camera_id;
    in.track_cam_id = t->track_cam_id;
    in.track_mode = t->track_mode;
    in.track_type = t->track_type;
    in.detection_mode = t->detection_mode;
    in.tracker_ret_x = t->tracker_ret_x;
    in.tracker_ret_y = t->tracker_ret_y;
    in.tracker_bb_w = t->tracker_bb_w;
    in.tracker_bb_h = t->tracker_bb_h;
    in.updated_ms = t->updated_ms;
    double now_ms = t->updated_ms > 0 ? t->updated_ms : g_get_real_time() / 1000.0;
    if (!tracker_motion_estimator_update(&app->tracker_estimator, &in, true, now_ms, &out))
        return;
    t->active = out.active;
    t->tracker_ret_x = out.tracker_ret_x;
    t->tracker_ret_y = out.tracker_ret_y;
    t->tracker_bb_w = out.tracker_bb_w;
    t->tracker_bb_h = out.tracker_bb_h;
}

bool gui_tracking_poll(App *app) {
    MainCameraTracker tracker;
    TrackContext ctx;
    if (!app->services) return false;
    main_services_camera_tracker(app->services, &tracker);
    if (app->tracker_estimator_ready) estimate_motion(app, &tracker);
    bool changed = memcmp(&tracker, &app->tracker, sizeof(tracker)) != 0;
    app->tracker = tracker;
    track_context(app, &ctx);
    app->active_camera_key = ctx.camera_key;
    return changed;
}

/* request_trace_slew_point_start() */
void gui_tracking_request_slew_point(App *app) {
    TrackContext ctx;
    if (!app->services) return;
    if (!app->frame_surface) {
        notice(app, "Slew to point failed: no active video");
        return;
    }
    track_context(app, &ctx);
    arm(app, GUI_TRACK_SLEW_POINT, ctx.index);
    notice(app, "Slew to Point CAM %d: move cursor and left click to send",
           manual_track_cam_id(&ctx));
}

/* request_trace_remote_start() */
void gui_tracking_request_remote(App *app) {
    TrackContext ctx;
    int box_w, box_h;
    if (!app->services) return;
    if (!app->frame_surface) {
        notice(app, "Manual track failed: no active video");
        return;
    }
    track_context(app, &ctx);
    arm(app, GUI_TRACK_REMOTE, ctx.index);
    default_box_size(app, &box_w, &box_h);
    notice(app, "Track Remote CAM %d: left click to anchor, move mouse, left click again to "
           "confirm, or right click for default %dx%d box", manual_track_cam_id(&ctx), box_w, box_h);
}

/* request_trace_drop() */
void gui_tracking_request_drop(App *app) {
    TrackContext ctx;
    if (!app->services) return;
    clear_selection(app);
    track_context(app, &ctx);
    int cam_id = manual_track_cam_id(&ctx);
    if (app->track_sender_ready && ExternalTrackCommandSender_send_drop(&app->track_sender, cam_id))
        notice(app, "Track Remote drop CAM %d", cam_id);
    else
        notice(app, "Drop track failed: multicast send error");
}

bool gui_tracking_cancel(App *app) {
    if (app->track_mode == GUI_TRACK_IDLE) return false;
    clear_selection(app);
    notice(app, "Manual track cancelled");
    return true;
}

bool gui_tracking_remote_active(const App *app) {
    TrackContext ctx;
    if (!app->services) return false;
    track_context(app, &ctx);
    return remote_tracker_available(app, &ctx);
}

/* main.py clears the selection when the camera source changes. */
static void drop_stale_selection(App *app, const TrackContext *ctx) {
    if (app->track_mode != GUI_TRACK_IDLE && ctx->index != app->track_source)
        clear_selection(app);
}

/* handle_mouse() */
bool gui_tracking_pointer(App *app, GuiPointerEvent event, double window_x, double window_y,
                          int width, int height) {
    TrackContext ctx;
    double scale = fmin(width / HUD_LOGICAL_WIDTH, height / HUD_LOGICAL_HEIGHT);
    int point[2];
    if (!app->services || !app->overlays || app->show_mockup || scale <= 0) return false;
    track_context(app, &ctx);
    drop_stale_selection(app, &ctx);
    int x = (int)floor((window_x - (width - HUD_LOGICAL_WIDTH * scale) / 2) / scale);
    int y = (int)floor((window_y - (height - HUD_LOGICAL_HEIGHT * scale) / 2) / scale);
    bool clamped = hud_overlays_clamp_point(app->overlays, ctx.source_w, ctx.source_h, x, y,
                                            &point[0], &point[1]);

    /* _active_tracking_source() == "none": nothing armed, no remote track. */
    if (event == GUI_POINTER_RIGHT_DOWN && app->track_mode == GUI_TRACK_IDLE &&
        !remote_tracker_available(app, &ctx)) {
        start_default_track_at_point(app, &ctx, clamped ? point : NULL);
        return true;
    }
    if (app->track_mode == GUI_TRACK_IDLE) return false;

    if (app->track_mode == GUI_TRACK_SLEW_POINT) {
        if (event == GUI_POINTER_MOVE && clamped) {
            memcpy(app->track_current, point, sizeof(point));
            app->track_has_current = true;
            return true;
        }
        if (event == GUI_POINTER_LEFT_DOWN) {
            clear_selection(app);
            if (clamped) send_slew_to_point(app, &ctx, point);
            return true;
        }
    }
    if (event == GUI_POINTER_MOVE && app->track_selecting) {
        if (clamped) memcpy(app->track_current, point, sizeof(point));
        return true;
    }
    if (event == GUI_POINTER_LEFT_DOWN) {
        if (clamped) {
            memcpy(app->track_current, point, sizeof(point));
            app->track_has_current = true;
            if (!app->track_selecting) {
                app->track_selecting = true;
                memcpy(app->track_start, point, sizeof(point));
                app->track_has_start = true;
            } else {
                finalize_selection(app, &ctx);
            }
        } else if (!app->track_selecting) {
            clear_selection(app);
        }
        return true;
    }
    if (event == GUI_POINTER_RIGHT_DOWN) {
        GuiTrackMode mode = app->track_mode;
        clear_selection(app);
        if (clamped && mode == GUI_TRACK_REMOTE)
            start_default_track_at_point(app, &ctx, point);
        return true;
    }
    return false;
}

/* get_display_fov_deg(): active camera FOV, else the window FOV_H. */
static double display_fov_deg(const TrackContext *ctx) {
    MainOptionalDouble fov;
    const char *key = tracker_camera_key(ctx);
    if (strcmp(key, "unknown") == 0) key = ctx->camera_key;    /* fov_camera_key */
    main_get_active_camera_fov_deg(&ctx->tracker, key, &fov);
    return fov.has_value && fov.value > 0 ? fov.value : 0.0;
}

/* Complete square target marker centred on (x, y). */
static void draw_target_brackets(cairo_t *cr, double x, double y, double side) {
    cairo_rectangle(cr, x - side / 2.0, y - side / 2.0, side, side);
    cairo_stroke(cr);
}

/* Simulator pan/tilt are absolute drive angles. The current drive boresight is
 * the HUD centre (768, 480); the target is drawn at its angular offset from
 * the drive.  With live video the offset is projected through the camera FOV
 * into the fitted frame; without video it uses the PAN (16.3 px/deg) and
 * ELEVATION (17.15 px/deg) tape scales so it lines up with those tapes.  A
 * target outside the view is pinned to the view edge in its direction. */
static void draw_target_generator_box(App *app, const TrackContext *ctx,
                                      cairo_t *cr) {
    const double rad = 3.14159265358979323846 / 180.0;
    const HudTargetGenerator *target = &app->target_generator;
    double drive_pan, drive_tilt, target_pan, target_tilt, delta_pan, delta_tilt;
    double x = 0.0, y = 0.0, side = 36.0;
    double left = 0.0, top = 0.0, right = HUD_LOGICAL_WIDTH, bottom = HUD_LOGICAL_HEIGHT;
    bool video = false;
    char label[128];
    if (!app->overlay_enabled[2] || !target->valid) {
        app->target_box_shown = app->target_box_moving = false;
        return;
    }

    drive_display_deg(app, &drive_pan, &drive_tilt);   /* 0/0 without drive */
    target_pan = target->bearing_deg;
    if (target_pan > 180.0) target_pan -= 360.0;
    target_tilt = target->elevation_deg;
    if (app->config->tracker.invert_pan_axis) target_pan = -target_pan;
    if (app->config->tracker.invert_tilt_axis) target_tilt = -target_tilt;
    delta_pan = remainder(target_pan - drive_pan, 360.0);
    delta_tilt = target_tilt - drive_tilt;

    if (app->frame_surface && ctx->source_w > 0 && ctx->source_h > 0) {
        double fov_h = display_fov_deg(ctx), fov_v;
        if (fov_h <= 0.0) fov_h = app->config->window.fov_horizontal;
        fov_v = isfinite(fov_h) && fov_h > 0.0 && fov_h < 180.0 ?
            main_horizontal_to_vertical_fov_deg(fov_h,
                (MainResolution){ctx->source_w, ctx->source_h}) : 0.0;
        if (isfinite(fov_v) && fov_v > 0.0 && fov_v < 180.0 &&
            fabs(delta_pan) < 89.0 && fabs(delta_tilt) < 89.0) {
            const double fit = fmin(HUD_LOGICAL_WIDTH / ctx->source_w,
                                    HUD_LOGICAL_HEIGHT / ctx->source_h);
            const double video_w = ctx->source_w * fit, video_h = ctx->source_h * fit;
            x = HUD_LOGICAL_WIDTH / 2.0 + video_w / 2.0 *
                tan(delta_pan * rad) / tan(fov_h / 2.0 * rad);
            y = HUD_LOGICAL_HEIGHT / 2.0 - video_h / 2.0 *
                tan(delta_tilt * rad) / tan(fov_v / 2.0 * rad);
            side = fmin(fmax(16.0, app->config->adsb.cue_box_width_px * fit),
                        fmin(video_w, video_h));
            left = (HUD_LOGICAL_WIDTH - video_w) / 2.0;
            top = (HUD_LOGICAL_HEIGHT - video_h) / 2.0;
            right = left + video_w;
            bottom = top + video_h;
            video = true;
        }
    }
    if (!video) {
        x = 768.0 + delta_pan * 16.3;
        y = 480.0 - delta_tilt * 17.15;
        side = 36.0;
        left = 230.0;  top = 144.0;  right = 1306.0;  bottom = 816.0;
    }
    /* Keep the marker inside the view, pinned to the edge when off-view. */
    x = fmin(fmax(x, left + side / 2.0 + 2.0), right - side / 2.0 - 2.0);
    y = fmin(fmax(y, top + side / 2.0 + 2.0), bottom - side / 2.0 - 2.0);

    /* Glide toward the computed position (time constant 0.12 s) instead of
     * jumping on each 100 ms telemetry tick; first appearance is immediate. */
    {
        const gint64 now = g_get_monotonic_time();
        if (!app->target_box_shown) {
            app->target_box_x = x;
            app->target_box_y = y;
            app->target_box_side = side;
        } else {
            const double dt = CLAMP((now - app->target_box_us) / 1e6, 0.0, 0.5);
            const double k = 1.0 - exp(-dt / 0.12);
            app->target_box_x += (x - app->target_box_x) * k;
            app->target_box_y += (y - app->target_box_y) * k;
            app->target_box_side += (side - app->target_box_side) * k;
        }
        app->target_box_us = now;
        app->target_box_shown = true;
        app->target_box_moving = fabs(x - app->target_box_x) > 0.3 ||
                                 fabs(y - app->target_box_y) > 0.3;
        x = app->target_box_x;
        y = app->target_box_y;
        side = app->target_box_side;
    }

    cairo_save(cr);
    cairo_set_source_rgba(cr, 0.0, 0.95, 1.0, 0.95);
    cairo_set_line_width(cr, 2.5);
    draw_target_brackets(cr, x, y, side);
    {
        const double shown_pan = target->bearing_deg > 180.0 ?
                                 target->bearing_deg - 360.0 : target->bearing_deg;
        PangoLayout *layout = pango_cairo_create_layout(cr);
        PangoFontDescription *font = pango_font_description_new();
        int tw, th;
        double tx, ty;
        const bool drive_live = app->have_diagnostics && app->diagnostics.drive_valid;
        g_snprintf(label, sizeof(label), "PAN %.1f  TILT %.1f%s",
                   shown_pan, target->elevation_deg, drive_live ? "" : "  NO DRIVE");
        pango_font_description_set_family(font, "Inter");
        pango_font_description_set_absolute_size(font, 14 * PANGO_SCALE);
        pango_font_description_set_weight(font, PANGO_WEIGHT_BOLD);
        pango_layout_set_font_description(layout, font);
        pango_font_description_free(font);
        pango_layout_set_text(layout, label, -1);
        pango_layout_get_pixel_size(layout, &tw, &th);
        tx = x + side / 2.0 + 8.0;
        if (tx + tw > right) tx = x - side / 2.0 - 8.0 - tw;
        ty = y - th / 2.0;
        cairo_move_to(cr, tx, ty);
        pango_cairo_layout_path(cr, layout);
        cairo_set_source_rgba(cr, 0, 0, 0, .55);
        cairo_set_line_width(cr, 2.2);
        cairo_stroke(cr);
        cairo_move_to(cr, tx, ty);
        cairo_set_source_rgb(cr, 0.0, 0.95, 1.0);
        pango_cairo_show_layout(cr, layout);
        g_object_unref(layout);
    }
    cairo_restore(cr);
}

void gui_tracking_draw(App *app, cairo_t *cr, int width, int height) {
    static const char *labels[HUD_OVERLAY_SPOTLIGHTS] = {"M1", "M2", "M3", "M4"};
    const AppConfig *config = app->config;
    const SpotLightSettings *spot = &config->spot_light;
    const CameraGeometrySettings *geometry = &config->camera_geometry;
    double scale = fmin(width / HUD_LOGICAL_WIDTH, height / HUD_LOGICAL_HEIGHT);
    TrackContext ctx;
    if (!app->services || !app->overlays || app->show_mockup || scale <= 0) return;
    track_context(app, &ctx);
    drop_stale_selection(app, &ctx);

    /* set_active_camera_fov(get_active_camera_fov_deg(snapshot, fov_camera_key)) */
    hud_overlays_set_camera_fov(app->overlays, display_fov_deg(&ctx),
                                ctx.source_w, ctx.source_h);

    /* get_camera_offset_mm() / get_spotlight_offsets_mm(); the article
     * toggles are Overlays > Article M1..M4 (overlay_enabled[5..8]). */
    HudSpotlights spotlights = {
        .beamwidth_deg = spot->beamwidth_deg,
        .min_range_m = spot->min_range_m,
        .max_range_m = spot->max_range_m,
    };
    const double *camera_offset = strcmp(ctx.camera_key, "day") == 0 ? geometry->day_offset_mm
        : strcmp(ctx.camera_key, "low_light") == 0 ? geometry->low_light_offset_mm
        : strcmp(ctx.camera_key, "thermal") == 0 ? geometry->thermal_offset_mm : NULL;
    const double *offsets[HUD_OVERLAY_SPOTLIGHTS] = {spot->m1_offset_mm, spot->m2_offset_mm,
                                                     spot->m3_offset_mm, spot->m4_offset_mm};
    if (camera_offset) {
        spotlights.camera_offset_mm[0] = camera_offset[0];
        spotlights.camera_offset_mm[1] = camera_offset[1];
    }
    for (int i = 0; i < HUD_OVERLAY_SPOTLIGHTS; ++i) {
        spotlights.labels[i] = labels[i];
        spotlights.offsets_mm[i][0] = offsets[i][0];
        spotlights.offsets_mm[i][1] = offsets[i][1];
        spotlights.enabled[i] = app->overlay_enabled[5 + i];
    }

    cairo_save(cr);
    cairo_translate(cr, (width - HUD_LOGICAL_WIDTH * scale) / 2,
                        (height - HUD_LOGICAL_HEIGHT * scale) / 2);
    cairo_scale(cr, scale, scale);
    cairo_rectangle(cr, 0, 0, HUD_LOGICAL_WIDTH, HUD_LOGICAL_HEIGHT);
    cairo_clip(cr);
    if (remote_tracker_available(app, &ctx)) {
        /* Green while WCS reports drive tracking; the fence monitor (red
         * interception zone) is not run here. */
        bool drive_tracking = app->have_diagnostics && app->diagnostics.wcs_drive_tracking_active;
        const MainCameraTracker *t = &app->tracker;
        HudTrackerSnapshot snapshot = {
            t->active, t->track_cam_id, t->tracker_ret_x, t->tracker_ret_y,
            t->tracker_bb_w, t->tracker_bb_h, t->thermal_ret_x, t->thermal_ret_y,
            t->low_light_ret_x, t->low_light_ret_y, t->day_ret_x, t->day_ret_y,
            t->thermal_fov_deg, t->low_light_fov_deg, t->day_fov_deg};
        int canvas_w, canvas_h;
        bool sdi = is_sdi_source(&ctx);
        sdi_canvas(app, &canvas_w, &canvas_h);
        hud_overlays_draw_tracker(app->overlays, cr, ctx.source_w, ctx.source_h, &snapshot,
            tracker_camera_key(&ctx), sdi, sdi, canvas_w, canvas_h, drive_tracking, false);
    }
    hud_overlays_draw_static(app->overlays, cr, ctx.source_w, ctx.source_h, &spotlights);
    draw_target_generator_box(app, &ctx, cr);
    if (app->track_mode == GUI_TRACK_SLEW_POINT)
        hud_overlays_draw_selection(app->overlays, cr, ctx.source_w, ctx.source_h, true, NULL,
            app->track_has_current ? app->track_current : NULL,
            "Move cursor and left click to send one slew command. Esc cancels");
    else if (app->track_mode == GUI_TRACK_REMOTE)
        hud_overlays_draw_selection(app->overlays, cr, ctx.source_w, ctx.source_h, false,
            app->track_has_start ? app->track_start : NULL,
            app->track_has_current ? app->track_current : NULL,
            "Left click to anchor, move mouse, left click to confirm. Esc cancels");
    cairo_restore(cr);
    update_target_velocity(app);
}

/* pan_display / tilt_display: drive telemetry with the [tracker] inversion. */
static void drive_display_deg(const App *app, double *pan, double *tilt) {
    *pan = *tilt = 0.0;
    if (!app->have_diagnostics || !app->diagnostics.drive_valid) return;
    *pan = app->diagnostics.drive_pan_deg;
    *tilt = app->diagnostics.drive_tilt_deg;
    if (app->config->tracker.invert_pan_axis) *pan = -*pan;
    if (app->config->tracker.invert_tilt_axis) *tilt = -*tilt;
}

/* target_velocity_estimator.update() on the tracker publish offsets added to
 * the gimbal angles; TGT VEL HOR / VER read "--" until it is valid. */
static void update_target_velocity(App *app) {
    double pan, tilt, pan_offset = 0.0, tilt_offset = 0.0;
    if (!app->target_velocity_ready) return;
    drive_display_deg(app, &pan, &tilt);
    bool valid = hud_overlays_tracker_publish(app->overlays, &pan_offset, &tilt_offset);
    TargetVelocityEstimate velocity = target_velocity_estimator_update(&app->target_velocity,
        g_get_real_time() / 1000.0, valid ? pan + pan_offset : 0.0,
        valid ? tilt + tilt_offset : 0.0, valid);
    if (velocity.valid) {
        g_snprintf(app->tgt_vel[0], sizeof(app->tgt_vel[0]), "%+05.1f\xC2\xB0/s",
                   velocity.pan_deg_per_sec);
        g_snprintf(app->tgt_vel[1], sizeof(app->tgt_vel[1]), "%+05.1f\xC2\xB0/s",
                   velocity.tilt_deg_per_sec);
    } else {
        g_strlcpy(app->tgt_vel[0], "--", sizeof(app->tgt_vel[0]));
        g_strlcpy(app->tgt_vel[1], "--", sizeof(app->tgt_vel[1]));
    }
}

/* main.py on fresh CCE status: start the 27 s BCU Life countdown when the
 * BCU request drops while an article goes AVL -> ACTIVE. */
void gui_tracking_cce_update(App *app) {
    const MainDiagnostics *diag = &app->diagnostics;
    double now = now_sec();
    if (app->bcu_timer_end > 0 && now >= app->bcu_timer_end) app->bcu_timer_end = 0;
    if (!app->have_diagnostics || !diag->cce_fresh) return;
    if (main_should_start_bcu_puncture_timer(app->have_previous_cce ? &app->previous_cce : NULL,
            &diag->cce_statuses, app->have_previous_cce, app->previous_bcu_request,
            diag->cce_bcu_request))
        app->bcu_timer_end = now + 27.0;
    app->previous_cce = diag->cce_statuses;
    app->previous_bcu_request = diag->cce_bcu_request;
    app->have_previous_cce = true;
}

/* hud_data bottom-strip entries (SKR, TGT VEL, WSDS, VIDEO, ULM inputs);
 * MOTION / NAV and the ULM states are read from the diagnostics. */
void gui_tracking_bottom_strip(App *app, HudBottomStrip *bottom) {
    const UlmSettings *ulm = &app->config->ulm;
    const MainDiagnostics *diag = &app->diagnostics;
    TrackContext ctx;
    double now = now_sec();
    memset(bottom, 0, sizeof(*bottom));
    track_context(app, &ctx);
    g_strlcpy(bottom->skr[0], diag->skr_tgt_spd[0] ? diag->skr_tgt_spd : "OFF", sizeof(bottom->skr[0]));
    g_strlcpy(bottom->skr[1], diag->skr_chase[0] ? diag->skr_chase : "OFF", sizeof(bottom->skr[1]));
    g_strlcpy(bottom->skr[2], diag->skr_heat_fil[0] ? diag->skr_heat_fil : "OFF", sizeof(bottom->skr[2]));
    g_strlcpy(bottom->tgt_vel[0], app->tgt_vel[0], sizeof(bottom->tgt_vel[0]));
    g_strlcpy(bottom->tgt_vel[1], app->tgt_vel[1], sizeof(bottom->tgt_vel[1]));
    hud_overlays_slip_text(app->overlays, bottom->tgt_vel[2], sizeof(bottom->tgt_vel[2]));
    g_strlcpy(bottom->wsds[0], "--", sizeof(bottom->wsds[0]));
    g_strlcpy(bottom->wsds[1], "--", sizeof(bottom->wsds[1]));
    /* video_src = get_display_source_label(); res = hud_resolution (SDI:
     * get_coordinate_resolution()); the FPS row value is blank in main.py. */
    if (!main_get_display_source_label(ctx.label, ctx.path, &ctx.tracker, ctx.camera_key,
                                       bottom->video[0], sizeof(bottom->video[0])))
        g_strlcpy(bottom->video[0], "DAY", sizeof(bottom->video[0]));
    MainResolution res = {ctx.source_w, ctx.source_h};
    if (is_sdi_source(&ctx))
        main_get_coordinate_resolution(ctx.label, ctx.path, &ctx.tracker, ctx.camera_key,
                                       (MainResolution){ctx.source_w, ctx.source_h}, &res);
    g_snprintf(bottom->video[2], sizeof(bottom->video[2]), "%dx%d", res.width, res.height);
    bottom->ulm_enabled[0] = ulm->first_left;
    bottom->ulm_enabled[1] = ulm->first_right;
    bottom->ulm_enabled[2] = ulm->second_left;
    bottom->ulm_enabled[3] = ulm->second_right;
    bottom->misfire_visible = (long)(g_get_real_time() / G_USEC_PER_SEC) % 2 == 0;
    bottom->bcu_timer_active = app->bcu_timer_end > 0 && now < app->bcu_timer_end;
    bottom->bcu_timer_remaining_sec = bottom->bcu_timer_active ? app->bcu_timer_end - now : 0.0;
}

/* hud_data left-column entries.  WCS status and the target speed estimator
 * are not received here, so those keep main.py's no-data text. */
void gui_tracking_left_panel(App *app, HudLeftPanel *panel) {
    TrackContext ctx;
    double lrf = app->tracker.lrf_range_m;
    double fov = 0.0, pan, tilt;
    track_context(app, &ctx);
    fov = display_fov_deg(&ctx);
    if (fov <= 0) fov = app->config->window.fov_horizontal;
    drive_display_deg(app, &pan, &tilt);
    (void)pan;
    if (lrf > 0) g_snprintf(panel->range, sizeof(panel->range), "%05.1f m", lrf);
    else g_strlcpy(panel->range, "---.- m", sizeof(panel->range));
    g_strlcpy(panel->target_speed, "---.- m/s", sizeof(panel->target_speed));
    g_snprintf(panel->elevation, sizeof(panel->elevation), "%+05.1f\xC2\xB0", tilt);
    g_snprintf(panel->fov, sizeof(panel->fov), "%.1f\xC2\xB0", fov);
    g_strlcpy(panel->mode, remote_tracker_available(app, &ctx) ? "TRACKING-REMOTE" : "SURVEILLANCE",
              sizeof(panel->mode));
    /* WCS status: "NA" / "--" until a fresh WcsStatus arrives. */
    bool wcs = app->have_diagnostics && app->diagnostics.wcs_fresh;
    g_strlcpy(panel->tracking_status, wcs ? app->diagnostics.wcs_tracking_status : "NA",
              sizeof(panel->tracking_status));
    g_strlcpy(panel->tracking_profile, wcs ? app->diagnostics.wcs_tracking_profile : "--",
              sizeof(panel->tracking_profile));
}

const char *gui_tracking_notice(const App *app) {
    return app->notice[0] && now_sec() < app->notice_until ? app->notice : NULL;
}

void gui_tracking_set_notice(App *app, const char *text) {
    notice(app, "%s", text);
}

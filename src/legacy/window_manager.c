#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "legacy/window_manager.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <time.h>

#define WM_NAME_CAPACITY 256U
#define WM_MODE_CAPACITY 64U
#define WM_REASON_CAPACITY 256U
#define WM_MAX_MODES 32U
#define WM_MAX_SPOTLIGHTS 64U

bool shape_tracker_measurement(
    double raw_pixel_dx, double raw_pixel_dy, int frame_width,
    int frame_height, double hfov_deg, double vfov_deg,
    bool has_previous_pan_error_deg, double previous_pan_error_deg,
    bool has_previous_tilt_error_deg, double previous_tilt_error_deg,
    const TrackerOutputSettings *config, bool has_dt_sec, double dt_sec,
    bool has_previous_pan_filtered_deg, double previous_pan_filtered_deg,
    bool has_previous_tilt_filtered_deg, double previous_tilt_filtered_deg,
    double previous_pan_derivative_deg_per_sec,
    double previous_tilt_derivative_deg_per_sec,
    TrackerMeasurementResult *result);

static bool wm_frame_valid(const WmFrame *frame);
static WmBgr wm_rgb_to_bgr(WmRgba color);
int window_manager_scale_x(int width, double value);
int window_manager_scale_y(int height, double value);
double window_manager_wrap_delta_deg(double value, double center,
                                     bool has_wrap, double wrap);
bool window_manager_is_tick_multiple(double value, double spacing,
                                     double tolerance);
bool window_manager_draw_triangle_marker(WindowManager *manager,
    WmFrame *frame, WmPoint apex, const char *direction, int width,
    int height, WmRgba color, double alpha);
bool window_manager_draw_value_box(WindowManager *manager, WmFrame *frame,
    const char *text, WmPoint center, int font_size, int padding_x,
    int padding_y, const char *font_role, WmRgba text_color, WmRect *bounds);

static bool wm_copy_string(char *destination, size_t capacity,
                           const char *source)
{
    size_t length;
    if (destination == NULL || capacity == 0U || source == NULL)
        return false;
    length = strlen(source);
    if (length >= capacity)
        return false;
    memcpy(destination, source, length + 1U);
    return true;
}

static double wm_monotonic_seconds(void)
{
    struct timespec value;
    if (clock_gettime(CLOCK_MONOTONIC, &value) != 0)
        return 0.0;
    return (double)value.tv_sec + (double)value.tv_nsec / 1000000000.0;
}

static double wm_max(double a, double b)
{
    return a > b ? a : b;
}

static double wm_min(double a, double b)
{
    return a < b ? a : b;
}

static double wm_clamp(double value, double low, double high)
{
    return wm_min(wm_max(value, low), high);
}

static double wm_round_even(double value)
{
    return nearbyint(value);
}

static void wm_clear_slip_history(WindowManager *manager)
{
    manager->pan_slip_count = 0U;
    manager->tilt_slip_count = 0U;
}

static void wm_history_append(double *history, size_t *count,
                              size_t max_count, double value);
void window_manager_horizontal_fov_to_axes(double horizontal_fov_deg,
    WmSize source_resolution, double *horizontal, double *vertical);
static double wm_denominator(double value);

static void wm_set_error(WindowManager *manager, const char *message)
{
    if (manager != NULL)
        (void)snprintf(manager->error, sizeof(manager->error), "%s",
                       message != NULL ? message : "");
}

static bool wm_normalize_label(char *output, size_t capacity,
                               const char *input)
{
    const unsigned char *start;
    const unsigned char *end;
    size_t used = 0U;
    if (output == NULL || capacity == 0U || input == NULL)
        return false;
    start = (const unsigned char *)input;
    while (*start != '\0' && isspace(*start))
        ++start;
    end = start + strlen((const char *)start);
    while (end > start && isspace(end[-1]))
        --end;
    while (start < end)
    {
        if (used + 1U >= capacity)
            return false;
        output[used++] = (char)toupper(*start++);
    }
    output[used] = '\0';
    return true;
}

static void wm_log(WindowManager *manager, const char *message)
{
    if (manager != NULL && manager->backend.log_debug != NULL)
        manager->backend.log_debug(manager->backend.context, message);
}

bool window_manager_init(WindowManager *manager,
                         const WindowManagerBackend *backend,
                         WmSize camera_resolution,
                         const char *window_name,
                         const WindowManagerSettings *settings,
                         const TrackerOutputSettings *tracker_output_settings,
                         const char *const *fallback_modes,
                         size_t fallback_mode_count)
{
    const char *const *modes;
    size_t mode_count;
    const char *default_mode;
    const TrackerOutputSettings default_output_settings = {
        "none", 50, 4.0, 8.0, 0.03, 5.0, 5.0, 0.35, 1.0,
        true, true, 250, 300, true, false, false, 1.0, 0.0, 1.0
    };

    if (manager == NULL || settings == NULL)
        return false;
    memset(manager, 0, sizeof(*manager));
    if (backend != NULL)
        manager->backend = *backend;
    manager->tracker_output_settings = tracker_output_settings != NULL
        ? *tracker_output_settings : default_output_settings;
    if (!wm_copy_string(manager->window_name, sizeof(manager->window_name),
        window_name != NULL ? window_name : "Webcam Viewer"))
    {
        wm_set_error(manager, "Window name exceeds native C capacity.");
        return false;
    }
    modes = settings->graticule_modes;
    mode_count = settings->graticule_mode_count;
    if (mode_count == 0U)
    {
        modes = fallback_modes;
        mode_count = fallback_mode_count;
    }
    if (modes == NULL || mode_count == 0U || mode_count > WM_MAX_MODES)
    {
        wm_set_error(manager, "No valid graticule modes were configured.");
        return false;
    }
    for (size_t i = 0; i < mode_count; ++i)
    {
        if (!wm_copy_string(manager->graticule_modes[i],
            sizeof(manager->graticule_modes[i]), modes[i]))
        {
            wm_set_error(manager, "Graticule mode exceeds native C capacity.");
            return false;
        }
    }
    manager->graticule_mode_count = mode_count;
    default_mode = settings->default_graticule_mode;
    manager->current_mode_index = (int)mode_count - 1;
    if (default_mode != NULL)
    {
        for (size_t i = 0; i < mode_count; ++i)
        {
            if (strcmp(manager->graticule_modes[i], default_mode) == 0)
            {
                manager->current_mode_index = (int)i;
                break;
            }
        }
    }
    manager->camera_resolution = camera_resolution;
    manager->frame_width = settings->frame_width;
    manager->frame_height = settings->frame_height;
    manager->display_width = manager->frame_width;
    manager->display_height = manager->frame_height;
    manager->default_fov_h = settings->fov_horizontal;
    manager->default_fov_v = settings->fov_vertical;
    manager->window_normal_flag = settings->window_normal_flag;
    manager->window_keep_ratio_flag = settings->window_keep_ratio_flag;
    manager->window_gui_normal_flag = settings->window_gui_normal_flag;
    manager->fov_h = manager->default_fov_h;
    manager->fov_v = manager->default_fov_v;
    manager->status_blink_hz = settings->status_blink_hz;
    manager->show_tracker_telemetry = settings->show_tracker_telemetry;
    manager->show_imu_gps = settings->show_imu_gps;
    manager->artificial_horizon_enabled =
        settings->artificial_horizon_enabled;
    manager->star_field_enabled = settings->star_field_enabled;
    manager->adsb_overlay_enabled = settings->adsb_overlay_enabled;
    manager->adsb_cue_overlay_enabled = settings->adsb_cue_overlay_enabled;
    manager->radar_cue_overlay_enabled = settings->radar_cue_overlay_enabled;
    manager->hud_adaptive_text_contrast =
        settings->hud_adaptive_text_contrast;
    manager->hud_text_outline_enabled = settings->hud_text_outline_enabled;
    manager->highgui_mouse_bindings = settings->highgui_mouse_bindings;
    manager->line_major = settings->line_major;
    manager->panel_fill = settings->panel_fill;
    manager->divider = settings->divider;
    manager->panel_border = settings->panel_border;
    manager->text_primary = settings->text_primary;
    manager->text_secondary = settings->text_secondary;
    manager->box_fill = settings->box_fill;
    manager->box_stroke = settings->box_stroke;
    manager->health = settings->health;
    manager->warning = settings->warning;
    manager->slip_window_size = (int)wm_max(1.0, nearbyint(
        500.0 / (double)(manager->tracker_output_settings.publish_period_ms > 0
            ? manager->tracker_output_settings.publish_period_ms : 1)));
    manager->pan_slip_history = (double *)calloc(
        (size_t)manager->slip_window_size, sizeof(double));
    manager->tilt_slip_history = (double *)calloc(
        (size_t)manager->slip_window_size, sizeof(double));
    if (manager->pan_slip_history == NULL ||
        manager->tilt_slip_history == NULL)
    {
        free(manager->pan_slip_history);
        free(manager->tilt_slip_history);
        manager->pan_slip_history = NULL;
        manager->tilt_slip_history = NULL;
        wm_set_error(manager, "Failed to allocate tracker slip history.");
        return false;
    }
    manager->last_time = time(NULL) != (time_t)-1
        ? (double)time(NULL) : 0.0;
    manager->display_geometry_refresh_interval_sec = 0.25;
    (void)snprintf(manager->tracker_measurement.last_reason,
        sizeof(manager->tracker_measurement.last_reason), "no_measurement");
    return true;
}

void window_manager_reset_dynamic_tracker_state(WindowManager *manager)
{
    if (manager == NULL)
        return;
    memset(&manager->tracker_measurement, 0,
           sizeof(manager->tracker_measurement));
    (void)snprintf(manager->tracker_measurement.last_reason,
        sizeof(manager->tracker_measurement.last_reason), "no_measurement");
    manager->has_tracker_pan_overlay = false;
    manager->has_tracker_tilt_overlay = false;
    manager->has_tracker_pan_publish = false;
    manager->has_tracker_tilt_publish = false;
    memset(&manager->tracker_publish_metadata, 0,
           sizeof(manager->tracker_publish_metadata));
    wm_clear_slip_history(manager);
}

void window_manager_update_mouse_position(WindowManager *manager,
                                          int display_x, int display_y)
{
    if (manager == NULL)
        return;
    manager->has_mouse_position = true;
    manager->mouse_display_x = display_x;
    manager->mouse_display_y = display_y;
}

void window_manager_clear_mouse_position(WindowManager *manager)
{
    if (manager != NULL)
        manager->has_mouse_position = false;
}

int window_manager_get_tracker_measurement_age_ms(
    const WindowManager *manager, double now_monotonic, bool has_now)
{
    double age;
    if (manager == NULL ||
        manager->tracker_measurement.last_valid_monotonic <= 0.0)
        return -1;
    if (!has_now)
        now_monotonic = wm_monotonic_seconds();
    age = wm_max(0.0, (now_monotonic -
        manager->tracker_measurement.last_valid_monotonic) * 1000.0);
    if (age >= (double)INT32_MAX)
        return INT32_MAX;
    return (int)wm_round_even(age);
}

void window_manager_mark_tracker_measurement_lost(WindowManager *manager,
    const char *reason, bool has_camera_key, const char *camera_key,
    bool has_track_cam_id, int track_cam_id,
    bool has_frame_size, int frame_width, int frame_height,
    bool has_hfov_deg, double hfov_deg, bool has_vfov_deg, double vfov_deg);

bool window_manager_should_publish_tracker_measurement(
    WindowManager *manager, double now_monotonic, bool has_now)
{
    WmTrackerMeasurementState *state;
    char message[512];
    if (manager == NULL)
        return false;
    if (!has_now)
        now_monotonic = wm_monotonic_seconds();
    state = &manager->tracker_measurement;
    if (state->target_valid && state->last_valid_monotonic > 0.0)
    {
        double age = (now_monotonic - state->last_valid_monotonic) * 1000.0;
        if (age > (double)(manager->tracker_output_settings.stale_after_ms > 0
            ? manager->tracker_output_settings.stale_after_ms : 0))
        {
            window_manager_mark_tracker_measurement_lost(manager, "stale",
                false, NULL, false, 0, false, 0, 0,
                false, 0.0, false, 0.0);
        }
    }
    if (!state->target_valid &&
        !manager->tracker_output_settings.publish_when_lost)
    {
        if (strcmp(state->last_publish_decision,
                   "suppressed:lost_disabled") != 0)
        {
            (void)snprintf(message, sizeof(message),
                "tracker publish decision cam=%.96s track_cam_id=%d valid=0 status=%.96s decision=suppressed:lost_disabled",
                state->last_camera_key,
                state->last_track_cam_id,
                state->last_reason);
            wm_log(manager, message);
        }
        (void)snprintf(state->last_publish_decision,
            sizeof(state->last_publish_decision), "suppressed:lost_disabled");
        return false;
    }
    if (!state->target_valid && state->frame_counter <= 0 &&
        state->last_valid_monotonic <= 0.0)
    {
        if (strcmp(state->last_publish_decision,
                   "suppressed:no_measurement") != 0)
        {
            (void)snprintf(message, sizeof(message),
                "tracker publish decision cam=%.96s track_cam_id=%d valid=0 status=%.96s decision=suppressed:no_measurement",
                state->last_camera_key,
                state->last_track_cam_id,
                state->last_reason);
            wm_log(manager, message);
        }
        (void)snprintf(state->last_publish_decision,
            sizeof(state->last_publish_decision), "suppressed:no_measurement");
        return false;
    }
    {
        char decision[WM_REASON_CAPACITY];
        (void)snprintf(decision, sizeof(decision), "submit:%s",
            state->target_valid ? "valid" : "lost");
        if (strcmp(state->last_publish_decision, decision) != 0)
        {
            (void)snprintf(message, sizeof(message),
                "tracker publish decision cam=%.96s track_cam_id=%d valid=%d status=%.96s decision=%.64s",
                state->last_camera_key,
                state->last_track_cam_id, state->target_valid ? 1 : 0,
                state->last_reason,
                decision);
            wm_log(manager, message);
        }
        (void)snprintf(state->last_publish_decision,
            sizeof(state->last_publish_decision), "%s", decision);
    }
    state->last_publish_monotonic = now_monotonic;
    return true;
}

bool window_manager_get_tracker_publish_metadata(
    const WindowManager *manager, double now_monotonic, bool has_now,
    WmTrackerTelemetryMetadata *metadata)
{
    int age_ms;
    if (manager == NULL || metadata == NULL)
        return false;
    *metadata = manager->tracker_publish_metadata;
    age_ms = window_manager_get_tracker_measurement_age_ms(manager,
        now_monotonic, has_now);
    if (!metadata->has_metadata && age_ms >= 0)
        metadata->has_metadata = true;
    metadata->has_tracker_age_ms = age_ms >= 0;
    metadata->tracker_age_ms = age_ms >= 0 ? age_ms : 0;
    return true;
}

static bool wm_float_differs(double lhs, double rhs, double tolerance)
{
    return fabs(lhs - rhs) > tolerance;
}

bool window_manager_reset_tracker_measurement_if_context_changed(
    WindowManager *manager, const char *camera_key, int track_cam_id,
    int frame_width, int frame_height, double hfov_deg, double vfov_deg)
{
    WmTrackerMeasurementState *state;
    char message[512];
    const char *key = camera_key != NULL ? camera_key : "";
    if (manager == NULL)
        return false;
    state = &manager->tracker_measurement;
    if (state->frame_counter <= 0 && state->last_valid_monotonic <= 0.0 &&
        !state->target_valid)
        return false;
    if (strcmp(state->last_camera_key, key) == 0 &&
        state->last_track_cam_id == track_cam_id &&
        state->last_frame_size.width == frame_width &&
        state->last_frame_size.height == frame_height &&
        !wm_float_differs(state->last_hfov_deg, hfov_deg, 1e-6) &&
        !wm_float_differs(state->last_vfov_deg, vfov_deg, 1e-6))
        return false;
    (void)snprintf(message, sizeof(message),
        "tracker measurement reset context_change cam=%s->%s track_cam_id=%d->%d frame=%dx%d->%dx%d hfov=%.3f->%.3f vfov=%.3f->%.3f",
        state->last_camera_key, key, state->last_track_cam_id, track_cam_id,
        state->last_frame_size.width, state->last_frame_size.height,
        frame_width, frame_height, state->last_hfov_deg, hfov_deg,
        state->last_vfov_deg, vfov_deg);
    wm_log(manager, message);
    window_manager_reset_dynamic_tracker_state(manager);
    return true;
}

static void wm_log_warning(WindowManager *manager, const char *message)
{
    if (manager != NULL && manager->backend.log_warning != NULL)
        manager->backend.log_warning(manager->backend.context, message);
    else
        wm_log(manager, message);
}

void window_manager_mark_tracker_measurement_lost(WindowManager *manager,
    const char *reason, bool has_camera_key, const char *camera_key,
    bool has_track_cam_id, int track_cam_id,
    bool has_frame_size, int frame_width, int frame_height,
    bool has_hfov_deg, double hfov_deg, bool has_vfov_deg, double vfov_deg)
{
    WmTrackerMeasurementState *state;
    char normalized_reason[WM_REASON_CAPACITY];
    bool was_valid, repeated_reason;
    if (manager == NULL)
        return;
    state = &manager->tracker_measurement;
    if (!wm_copy_string(normalized_reason, sizeof(normalized_reason),
        reason != NULL && reason[0] != '\0' ? reason : "lost"))
        (void)snprintf(normalized_reason, sizeof(normalized_reason), "lost");
    was_valid = state->target_valid;
    repeated_reason = !was_valid &&
        strcmp(state->last_reason, normalized_reason) == 0;
    state->target_valid = false;
    if (!repeated_reason)
        ++state->lost_counter;
    (void)snprintf(state->last_reason, sizeof(state->last_reason), "%s",
                   normalized_reason);
    state->has_last_pan_error = false;
    state->has_last_tilt_error = false;
    state->has_last_result = false;
    state->last_pan_error_deg = 0.0;
    state->last_tilt_error_deg = 0.0;
    state->filtered_pan_error_deg = 0.0;
    state->filtered_tilt_error_deg = 0.0;
    state->publish_pan_error_deg = 0.0;
    state->publish_tilt_error_deg = 0.0;
    state->measurement_monotonic = 0.0;
    state->has_one_euro_pan = false;
    state->has_one_euro_tilt = false;
    state->one_euro_pan_derivative = 0.0;
    state->one_euro_tilt_derivative = 0.0;
    (void)snprintf(state->last_publish_decision,
        sizeof(state->last_publish_decision), "lost:%.122s",
        normalized_reason);
    wm_clear_slip_history(manager);
    if (has_camera_key)
    {
        const char *key = camera_key != NULL ? camera_key : "";
        if (!wm_copy_string(state->last_camera_key,
            sizeof(state->last_camera_key), key))
            wm_set_error(manager, "Tracker camera key exceeds C capacity.");
    }
    if (has_track_cam_id)
        state->last_track_cam_id = track_cam_id;
    if (has_frame_size)
        state->last_frame_size = (WmSize){frame_width, frame_height};
    if (has_hfov_deg)
        state->last_hfov_deg = hfov_deg;
    if (has_vfov_deg)
        state->last_vfov_deg = vfov_deg;
    manager->tracker_pan_publish_deg = 0.0;
    manager->tracker_tilt_publish_deg = 0.0;
    manager->has_tracker_pan_publish = true;
    manager->has_tracker_tilt_publish = true;
    {
        WmTrackerTelemetryMetadata *metadata =
            &manager->tracker_publish_metadata;
        int age_ms = window_manager_get_tracker_measurement_age_ms(
            manager, wm_monotonic_seconds(), true);
        memset(metadata, 0, sizeof(*metadata));
        metadata->has_metadata = true;
        metadata->tracker_valid = false;
        (void)snprintf(metadata->tracker_status,
            sizeof(metadata->tracker_status), "%s", state->last_reason);
        metadata->tracker_frame_id = state->frame_counter;
        metadata->has_tracker_age_ms = age_ms >= 0;
        metadata->tracker_age_ms = age_ms >= 0 ? age_ms : 0;
        (void)snprintf(metadata->tracker_camera_key,
            sizeof(metadata->tracker_camera_key), "%s",
            state->last_camera_key);
        metadata->tracker_camera_id = state->last_track_cam_id;
        metadata->tracker_hfov_deg = state->last_hfov_deg;
        metadata->tracker_vfov_deg = state->last_vfov_deg;
        metadata->tracker_pixel_dx = state->last_pixel_dx;
        metadata->tracker_pixel_dy = state->last_pixel_dy;
        metadata->tracker_raw_pan_offset_deg =
            state->last_raw_pan_error_deg;
        metadata->tracker_raw_tilt_offset_deg =
            state->last_raw_tilt_error_deg;
        (void)snprintf(metadata->tracker_publish_reason,
            sizeof(metadata->tracker_publish_reason), "%s",
            state->last_publish_decision);
    }
    if (was_valid || !repeated_reason)
    {
        char message[512];
        int age_ms = manager->tracker_publish_metadata.tracker_age_ms;
        if (manager->tracker_publish_metadata.has_tracker_age_ms)
            (void)snprintf(message, sizeof(message),
                "tracker measurement lost cam=%.96s track_cam_id=%d frame=%dx%d hfov=%.3f vfov=%.3f age_ms=%d reason=%.96s",
                state->last_camera_key, state->last_track_cam_id,
                state->last_frame_size.width, state->last_frame_size.height,
                state->last_hfov_deg, state->last_vfov_deg, age_ms,
                state->last_reason);
        else
            (void)snprintf(message, sizeof(message),
                "tracker measurement lost cam=%.96s track_cam_id=%d frame=%dx%d hfov=%.3f vfov=%.3f age_ms=None reason=%.96s",
                state->last_camera_key, state->last_track_cam_id,
                state->last_frame_size.width, state->last_frame_size.height,
                state->last_hfov_deg, state->last_vfov_deg,
                state->last_reason);
        wm_log(manager, message);
    }
}

bool window_manager_update_tracker_publish_measurement(
    WindowManager *manager, double tracker_center_x,
    double tracker_center_y, double reticle_x, double reticle_y,
    int frame_width, int frame_height, double hfov_deg,
    const char *camera_key, int track_cam_id)
{
    WmTrackerMeasurementState *state;
    TrackerMeasurementResult result;
    double hfov, vfov, now, dt_sec = 0.0;
    bool has_dt = false;
    if (manager == NULL)
        return false;
    if (frame_width <= 0 || frame_height <= 0)
    {
        window_manager_mark_tracker_measurement_lost(manager,
            "invalid_frame_size", true, camera_key, true, track_cam_id,
            true, frame_width, frame_height, true, hfov_deg,
            false, 0.0);
        return true;
    }
    window_manager_horizontal_fov_to_axes(hfov_deg,
        (WmSize){frame_width, frame_height}, &hfov, &vfov);
    if (hfov <= 0.0 || vfov <= 0.0)
    {
        char message[512];
        (void)snprintf(message, sizeof(message),
            "tracker measurement invalid_fov cam=%.96s track_cam_id=%d frame=%dx%d hfov=%.3f",
            camera_key != NULL ? camera_key : "", track_cam_id,
            frame_width, frame_height, hfov_deg);
        wm_log_warning(manager, message);
        window_manager_mark_tracker_measurement_lost(manager, "invalid_fov",
            true, camera_key, true, track_cam_id, true, frame_width,
            frame_height, true, hfov, true, vfov);
        return true;
    }
    (void)window_manager_reset_tracker_measurement_if_context_changed(
        manager, camera_key, track_cam_id, frame_width, frame_height,
        hfov, vfov);
    state = &manager->tracker_measurement;
    ++state->frame_counter;
    if (!wm_copy_string(state->last_camera_key,
        sizeof(state->last_camera_key),
        camera_key != NULL ? camera_key : ""))
    {
        wm_set_error(manager, "Tracker camera key exceeds C capacity.");
        return false;
    }
    state->last_track_cam_id = track_cam_id;
    state->last_frame_size = (WmSize){frame_width, frame_height};
    state->last_hfov_deg = hfov;
    state->last_vfov_deg = vfov;
    state->last_pixel_dx = tracker_center_x - reticle_x;
    state->last_pixel_dy = tracker_center_y - reticle_y;
    now = wm_monotonic_seconds();
    if (state->measurement_monotonic > 0.0)
    {
        dt_sec = wm_max(1e-6, now - state->measurement_monotonic);
        has_dt = true;
    }
    if (!shape_tracker_measurement(state->last_pixel_dx,
        state->last_pixel_dy, frame_width, frame_height, hfov, vfov,
        state->has_last_pan_error, state->last_pan_error_deg,
        state->has_last_tilt_error, state->last_tilt_error_deg,
        &manager->tracker_output_settings, has_dt, dt_sec,
        state->has_one_euro_pan, state->one_euro_pan_deg,
        state->has_one_euro_tilt, state->one_euro_tilt_deg,
        state->one_euro_pan_derivative, state->one_euro_tilt_derivative,
        &result))
    {
        wm_set_error(manager, "Tracker measurement shaping failed.");
        return false;
    }
    state->has_last_result = true;
    state->last_result = result;
    (void)snprintf(state->last_reason, sizeof(state->last_reason), "%s",
                   result.reason);
    state->last_raw_pan_error_deg = result.raw_pan_error_deg;
    state->last_raw_tilt_error_deg = result.raw_tilt_error_deg;
    state->measurement_monotonic = now;
    state->one_euro_pan_deg = result.pan_error_deg;
    state->one_euro_tilt_deg = result.tilt_error_deg;
    state->has_one_euro_pan = true;
    state->has_one_euro_tilt = true;
    state->one_euro_pan_derivative =
        result.pan_filter_derivative_deg_per_sec;
    state->one_euro_tilt_derivative =
        result.tilt_filter_derivative_deg_per_sec;
    manager->tracker_pan_publish_deg = result.pan_error_deg;
    manager->tracker_tilt_publish_deg = result.tilt_error_deg;
    manager->has_tracker_pan_publish = true;
    manager->has_tracker_tilt_publish = true;
    if (!result.valid)
    {
        window_manager_mark_tracker_measurement_lost(manager, result.reason,
            true, camera_key, true, track_cam_id, true, frame_width,
            frame_height, true, hfov, true, vfov);
        return true;
    }
    state->target_valid = true;
    state->lost_counter = 0;
    state->last_valid_monotonic = wm_monotonic_seconds();
    state->filtered_pan_error_deg = result.pan_error_deg;
    state->filtered_tilt_error_deg = result.tilt_error_deg;
    state->has_last_pan_error = true;
    state->last_pan_error_deg = result.pan_error_deg;
    state->has_last_tilt_error = true;
    state->last_tilt_error_deg = result.tilt_error_deg;
    state->publish_pan_error_deg = result.pan_error_deg;
    state->publish_tilt_error_deg = result.tilt_error_deg;
    wm_history_append(manager->pan_slip_history,
        &manager->pan_slip_count, (size_t)manager->slip_window_size,
        result.pan_error_deg);
    wm_history_append(manager->tilt_slip_history,
        &manager->tilt_slip_count, (size_t)manager->slip_window_size,
        result.tilt_error_deg);
    (void)snprintf(state->last_publish_decision,
        sizeof(state->last_publish_decision), "ready:valid");
    {
        WmTrackerTelemetryMetadata *metadata =
            &manager->tracker_publish_metadata;
        memset(metadata, 0, sizeof(*metadata));
        metadata->has_metadata = true;
        metadata->tracker_valid = true;
        (void)snprintf(metadata->tracker_status,
            sizeof(metadata->tracker_status), "%s", result.reason);
        metadata->tracker_frame_id = state->frame_counter;
        metadata->has_tracker_age_ms = true;
        metadata->tracker_age_ms = 0;
        (void)snprintf(metadata->tracker_camera_key,
            sizeof(metadata->tracker_camera_key), "%s",
            state->last_camera_key);
        metadata->tracker_camera_id = state->last_track_cam_id;
        metadata->tracker_hfov_deg = hfov;
        metadata->tracker_vfov_deg = vfov;
        metadata->tracker_pixel_dx = result.pixel_dx;
        metadata->tracker_pixel_dy = result.pixel_dy;
        metadata->tracker_raw_pan_offset_deg = result.raw_pan_error_deg;
        metadata->tracker_raw_tilt_offset_deg = result.raw_tilt_error_deg;
        (void)snprintf(metadata->tracker_publish_reason,
            sizeof(metadata->tracker_publish_reason), "%s",
            state->last_publish_decision);
    }
    {
        char message[768];
        (void)snprintf(message, sizeof(message),
            "tracker measurement cam=%.96s track_cam_id=%d frame=%dx%d hfov=%.3f vfov=%.3f center=(%.2f,%.2f) reticle=(%.2f,%.2f) pixel=(%.2f,%.2f) raw_deg=(%.4f,%.4f) filtered_deg=(%.4f,%.4f) publish_deg=(%.4f,%.4f) valid=1 reason=%.96s publish_decision=ready:valid",
            state->last_camera_key, state->last_track_cam_id,
            frame_width, frame_height, hfov, vfov, tracker_center_x,
            tracker_center_y, reticle_x, reticle_y, result.pixel_dx,
            result.pixel_dy, result.raw_pan_error_deg,
            result.raw_tilt_error_deg, state->filtered_pan_error_deg,
            state->filtered_tilt_error_deg, result.pan_error_deg,
            result.tilt_error_deg, result.reason);
        wm_log(manager, message);
    }
    return true;
}

bool window_manager_set_active_camera_fov(WindowManager *manager,
    bool has_horizontal_fov, double horizontal_fov_deg,
    bool has_source_resolution, WmSize source_resolution)
{
    double vfov;
    if (manager == NULL)
        return false;
    if (!has_horizontal_fov || horizontal_fov_deg <= 0.0 ||
        !has_source_resolution || source_resolution.width <= 0 ||
        source_resolution.height <= 0)
    {
        manager->fov_h = manager->default_fov_h;
        manager->fov_v = manager->default_fov_v;
        return true;
    }
    vfov = atan(tan(horizontal_fov_deg * (3.14159265358979323846 / 360.0)) *
        ((double)source_resolution.height / (double)source_resolution.width)) *
        (360.0 / 3.14159265358979323846);
    manager->fov_h = horizontal_fov_deg;
    manager->fov_v = vfov;
    return true;
}

bool window_manager_get_content_rect(const WindowManager *manager,
                                     WmSize source_resolution,
                                     WmRect *rect)
{
    double scale;
    int target_width, target_height;
    int scaled_width, scaled_height;
    if (manager == NULL || rect == NULL)
        return false;
    target_width = manager->display_width > 1
        ? manager->display_width : 1;
    target_height = manager->display_height > 1
        ? manager->display_height : 1;
    scale = wm_min((double)target_width /
        (double)(source_resolution.width > 1 ? source_resolution.width : 1),
        (double)target_height /
        (double)(source_resolution.height > 1 ? source_resolution.height : 1));
    scaled_width = (int)wm_max(1.0, wm_round_even(
        (double)source_resolution.width * scale));
    scaled_height = (int)wm_max(1.0, wm_round_even(
        (double)source_resolution.height * scale));
    rect->x = (target_width - scaled_width) / 2;
    rect->y = (target_height - scaled_height) / 2;
    rect->width = scaled_width;
    rect->height = scaled_height;
    return true;
}

static double wm_denominator(double value)
{
    return value > 1.0 ? value : 1.0;
}

bool window_manager_map_display_point_to_remote(
    const WindowManager *manager, WmPoint display_point,
    WmSize source_resolution, WmSize remote_resolution,
    bool has_source_canvas_resolution, WmSize source_canvas_resolution,
    WmPoint *remote_point)
{
    WmRect content;
    double local_x, local_y;
    int remote_w, remote_h;
    if (remote_point == NULL ||
        !window_manager_get_content_rect(manager, source_resolution, &content))
        return false;
    if (content.width <= 0 || content.height <= 0 ||
        display_point.x < content.x || display_point.y < content.y ||
        display_point.x >= content.x + content.width ||
        display_point.y >= content.y + content.height)
        return false;
    remote_w = remote_resolution.width > 1 ? remote_resolution.width : 1;
    remote_h = remote_resolution.height > 1 ? remote_resolution.height : 1;
    local_x = (double)(display_point.x - content.x);
    local_y = (double)(display_point.y - content.y);
    if (has_source_canvas_resolution)
    {
        int canvas_w = source_canvas_resolution.width > 1
            ? source_canvas_resolution.width : 1;
        int canvas_h = source_canvas_resolution.height > 1
            ? source_canvas_resolution.height : 1;
        int canvas_x = (int)wm_round_even((local_x /
            wm_denominator((double)content.width - 1.0)) *
            wm_max(0.0, (double)canvas_w - 1.0));
        int canvas_y = (int)wm_round_even((local_y /
            wm_denominator((double)content.height - 1.0)) *
            wm_max(0.0, (double)canvas_h - 1.0));
        double offset_x = wm_max(0.0, ((double)canvas_w - remote_w) / 2.0);
        double offset_y = wm_max(0.0, ((double)canvas_h - remote_h) / 2.0);
        int x = (int)wm_round_even((double)canvas_x - offset_x);
        int y = (int)wm_round_even((double)canvas_y - offset_y);
        if (x < 0 || y < 0 || x >= remote_w || y >= remote_h)
            return false;
        remote_point->x = x;
        remote_point->y = y;
        return true;
    }
    remote_point->x = (int)wm_round_even((local_x /
        wm_denominator((double)content.width - 1.0)) *
        wm_max(0.0, (double)remote_w - 1.0));
    remote_point->y = (int)wm_round_even((local_y /
        wm_denominator((double)content.height - 1.0)) *
        wm_max(0.0, (double)remote_h - 1.0));
    if (remote_point->x < 0)
        remote_point->x = 0;
    if (remote_point->y < 0)
        remote_point->y = 0;
    if (remote_point->x >= remote_w)
        remote_point->x = remote_w - 1;
    if (remote_point->y >= remote_h)
        remote_point->y = remote_h - 1;
    return true;
}

bool window_manager_clamp_display_point_to_content(
    const WindowManager *manager, WmPoint display_point,
    WmSize source_resolution, WmPoint *clamped_point)
{
    WmRect content;
    if (clamped_point == NULL ||
        !window_manager_get_content_rect(manager, source_resolution, &content))
        return false;
    if (content.width <= 0 || content.height <= 0)
        return false;
    clamped_point->x = display_point.x < content.x ? content.x :
        (display_point.x >= content.x + content.width
            ? content.x + content.width - 1 : display_point.x);
    clamped_point->y = display_point.y < content.y ? content.y :
        (display_point.y >= content.y + content.height
            ? content.y + content.height - 1 : display_point.y);
    return true;
}

bool window_manager_map_remote_point_to_display(
    const WindowManager *manager, WmPointF remote_point,
    WmSize source_resolution, WmSize remote_resolution,
    bool has_source_canvas_resolution, WmSize source_canvas_resolution,
    WmPoint *display_point)
{
    WmRect content;
    int remote_w, remote_h;
    double local_x, local_y;
    if (display_point == NULL ||
        !window_manager_get_content_rect(manager, source_resolution, &content))
        return false;
    if (content.width <= 0 || content.height <= 0)
        return false;
    remote_w = remote_resolution.width > 1 ? remote_resolution.width : 1;
    remote_h = remote_resolution.height > 1 ? remote_resolution.height : 1;
    if (has_source_canvas_resolution)
    {
        int canvas_w = source_canvas_resolution.width > 1
            ? source_canvas_resolution.width : 1;
        int canvas_h = source_canvas_resolution.height > 1
            ? source_canvas_resolution.height : 1;
        double canvas_x = remote_point.x +
            wm_max(0.0, ((double)canvas_w - remote_w) / 2.0);
        double canvas_y = remote_point.y +
            wm_max(0.0, ((double)canvas_h - remote_h) / 2.0);
        if (canvas_x < 0.0 || canvas_y < 0.0 ||
            canvas_x > (double)(canvas_w - 1) ||
            canvas_y > (double)(canvas_h - 1))
            return false;
        local_x = (canvas_x / wm_max(1.0, (double)canvas_w - 1.0)) *
            wm_max(0.0, (double)content.width - 1.0);
        local_y = (canvas_y / wm_max(1.0, (double)canvas_h - 1.0)) *
            wm_max(0.0, (double)content.height - 1.0);
    }
    else
    {
        if (remote_point.x < 0.0 || remote_point.y < 0.0 ||
            remote_point.x > (double)(remote_w - 1) ||
            remote_point.y > (double)(remote_h - 1))
            return false;
        local_x = (remote_point.x / wm_max(1.0, (double)remote_w - 1.0)) *
            wm_max(0.0, (double)content.width - 1.0);
        local_y = (remote_point.y / wm_max(1.0, (double)remote_h - 1.0)) *
            wm_max(0.0, (double)content.height - 1.0);
    }
    display_point->x = (int)wm_round_even((double)content.x + local_x);
    display_point->y = (int)wm_round_even((double)content.y + local_y);
    return true;
}

bool window_manager_display_point_to_angle_deg(
    const WindowManager *manager, WmPointF display_point,
    WmSize source_resolution, WmPointF *angles)
{
    WmRect content;
    double center_x, center_y, norm_x, norm_y, half_h_rad, half_v_rad;
    if (manager == NULL || angles == NULL ||
        !window_manager_get_content_rect(manager, source_resolution, &content) ||
        content.width <= 1 || content.height <= 1)
        return false;
    center_x = (double)content.x + (double)content.width / 2.0;
    center_y = (double)content.y + (double)content.height / 2.0;
    norm_x = (display_point.x - center_x) /
        wm_max(1.0, (double)content.width / 2.0);
    norm_y = (center_y - display_point.y) /
        wm_max(1.0, (double)content.height / 2.0);
    half_h_rad = (wm_max(1e-6, manager->fov_h) *
        (3.14159265358979323846 / 180.0)) / 2.0;
    half_v_rad = (wm_max(1e-6, manager->fov_v) *
        (3.14159265358979323846 / 180.0)) / 2.0;
    angles->x = atan(norm_x * tan(half_h_rad)) *
        (180.0 / 3.14159265358979323846);
    angles->y = atan(norm_y * tan(half_v_rad)) *
        (180.0 / 3.14159265358979323846);
    return true;
}

bool window_manager_angle_to_display_point(
    const WindowManager *manager, WmPointF angles,
    WmSize source_resolution, WmPointF *display_point)
{
    WmRect content;
    double half_h_rad, half_v_rad, norm_x, norm_y, center_x, center_y;
    if (manager == NULL || display_point == NULL ||
        !window_manager_get_content_rect(manager, source_resolution, &content) ||
        content.width <= 1 || content.height <= 1)
        return false;
    half_h_rad = (wm_max(1e-6, manager->fov_h) *
        (3.14159265358979323846 / 180.0)) / 2.0;
    half_v_rad = (wm_max(1e-6, manager->fov_v) *
        (3.14159265358979323846 / 180.0)) / 2.0;
    norm_x = tan(angles.x * (3.14159265358979323846 / 180.0)) /
        wm_max(1e-6, tan(half_h_rad));
    norm_y = tan(angles.y * (3.14159265358979323846 / 180.0)) /
        wm_max(1e-6, tan(half_v_rad));
    center_x = (double)content.x + (double)content.width / 2.0;
    center_y = (double)content.y + (double)content.height / 2.0;
    display_point->x = center_x + norm_x * ((double)content.width / 2.0);
    display_point->y = center_y - norm_y * ((double)content.height / 2.0);
    return true;
}

void window_manager_horizontal_fov_to_axes(double horizontal_fov_deg,
    WmSize source_resolution, double *horizontal, double *vertical)
{
    double half_h_rad;
    if (horizontal == NULL || vertical == NULL)
        return;
    if (horizontal_fov_deg <= 0.0 || source_resolution.width <= 0 ||
        source_resolution.height <= 0)
    {
        *horizontal = 0.0;
        *vertical = 0.0;
        return;
    }
    half_h_rad = horizontal_fov_deg *
        (3.14159265358979323846 / 360.0);
    *horizontal = horizontal_fov_deg;
    *vertical = atan(tan(half_h_rad) *
        ((double)source_resolution.height /
         (double)source_resolution.width)) *
        (360.0 / 3.14159265358979323846);
}

void window_manager_compute_tracker_angles(int tracker_center_x,
    int tracker_center_y, int reticle_x, int reticle_y,
    int remote_width, int remote_height, double horizontal_fov_deg,
    double *pan_deg, double *tilt_deg)
{
    double horizontal, vertical, half_w, half_h, norm_x, norm_y;
    double half_h_rad, half_v_rad;
    if (pan_deg == NULL || tilt_deg == NULL)
        return;
    *pan_deg = 0.0;
    *tilt_deg = 0.0;
    if (remote_width <= 0 || remote_height <= 0 ||
        horizontal_fov_deg <= 0.0)
        return;
    window_manager_horizontal_fov_to_axes(horizontal_fov_deg,
        (WmSize){remote_width, remote_height}, &horizontal, &vertical);
    if (horizontal <= 0.0 || vertical <= 0.0)
        return;
    half_w = wm_max(1.0, (double)remote_width / 2.0);
    half_h = wm_max(1.0, (double)remote_height / 2.0);
    norm_x = ((double)tracker_center_x - (double)reticle_x) / half_w;
    norm_y = ((double)tracker_center_y - (double)reticle_y) / half_h;
    half_h_rad = horizontal * (3.14159265358979323846 / 360.0);
    half_v_rad = vertical * (3.14159265358979323846 / 360.0);
    *pan_deg = atan(norm_x * tan(half_h_rad)) *
        (180.0 / 3.14159265358979323846);
    *tilt_deg = -atan(norm_y * tan(half_v_rad)) *
        (180.0 / 3.14159265358979323846);
}

void window_manager_get_remote_frame_size(int reticle_x, int reticle_y,
    WmSize fallback_resolution, WmSize *remote_resolution)
{
    static const int standard_sizes[] = {640, 720, 1080, 1280, 1920, 2048, 3840};
    int width, height;
    if (remote_resolution == NULL)
        return;
    width = reticle_x > 0 ? reticle_x * 2 : fallback_resolution.width;
    height = reticle_y > 0 ? reticle_y * 2 : fallback_resolution.height;
    for (size_t i = 0; i < sizeof(standard_sizes) / sizeof(standard_sizes[0]); ++i)
    {
        if (abs(width - standard_sizes[i]) <= 2)
        {
            width = standard_sizes[i];
            break;
        }
    }
    for (size_t i = 0; i < sizeof(standard_sizes) / sizeof(standard_sizes[0]); ++i)
    {
        if (abs(height - standard_sizes[i]) <= 2)
        {
            height = standard_sizes[i];
            break;
        }
    }
    remote_resolution->width = width > 1 ? width : 1;
    remote_resolution->height = height > 1 ? height : 1;
}

bool window_manager_draw_horizontal_graticule(WindowManager *manager,
    WmFrame *frame, const char *title, double center_value,
    WmPoint title_center, WmPoint box_center, int tape_y, int tape_width,
    double display_range_deg, double major_tick_spacing,
    double minor_tick_spacing, bool has_sub_minor_spacing,
    double sub_minor_tick_spacing, int title_font_size,
    int label_font_size, int center_font_size, bool has_wrap, double wrap_at,
    WmFormatValueCallback tick_formatter, void *tick_formatter_parameter,
    WmFormatValueCallback center_formatter, void *center_formatter_parameter,
    bool show_center_box, bool show_center_marker,
    bool has_motion_offset, double motion_offset_deg)
{
    double pixels_per_deg, effective_sub_spacing, tick_spacing;
    double start_tick, end_tick, limit;
    int center_x, previous_tick_x = INT_MIN;
    int sub_length, minor_length, major_length, label_gap;
    bool use_sub_minor = false, label_on_minor;
    char label[128];
    WmRgba minor_color = manager != NULL
        ? manager->text_secondary : (WmRgba){0};
    if (manager == NULL || !wm_frame_valid(frame) || title == NULL ||
        display_range_deg <= 0.0 || major_tick_spacing <= 0.0 ||
        minor_tick_spacing <= 0.0 ||
        manager->backend.draw_line == NULL ||
        manager->backend.draw_text == NULL)
        return false;
    pixels_per_deg = (double)tape_width / (display_range_deg * 2.0);
    center_x = title_center.x;
    sub_length = window_manager_scale_y(frame->height, 5.0);
    if (sub_length < 3)
        sub_length = 3;
    minor_length = window_manager_scale_y(frame->height, 8.0);
    if (minor_length < 5)
        minor_length = 5;
    major_length = window_manager_scale_y(frame->height, 18.0);
    if (major_length < minor_length + 4)
        major_length = minor_length + 4;
    label_gap = window_manager_scale_y(frame->height, 10.0);
    if (label_gap < 8)
        label_gap = 8;
    if (has_sub_minor_spacing &&
        pixels_per_deg * sub_minor_tick_spacing >= 8.0)
    {
        use_sub_minor = true;
        effective_sub_spacing = sub_minor_tick_spacing;
    }
    else
        effective_sub_spacing = minor_tick_spacing;
    tick_spacing = effective_sub_spacing;
    start_tick = center_value - display_range_deg;
    end_tick = center_value + display_range_deg;
    limit = end_tick + tick_spacing * 0.5;
    label_on_minor = use_sub_minor &&
        pixels_per_deg * minor_tick_spacing >= 42.0;
    if (!isfinite(start_tick) || !isfinite(limit) ||
        fabs(start_tick / tick_spacing) > 1e12)
        return false;
    {
        long long index = (long long)floor(start_tick / tick_spacing);
        double tick_value = (double)index * tick_spacing;
        for (size_t iteration = 0;
             tick_value <= limit && iteration < 100000U;
             ++iteration, tick_value = (double)++index * tick_spacing)
        {
            double delta = window_manager_wrap_delta_deg(tick_value,
                center_value, has_wrap, wrap_at);
            int x, tick_length;
            bool major, minor;
            WmBgr color;
            if (fabs(delta) > display_range_deg + 0.001)
                continue;
            x = (int)wm_round_even((double)center_x +
                                   delta * pixels_per_deg);
            if (x < 0 || x >= frame->width || x == previous_tick_x)
                continue;
            previous_tick_x = x;
            major = window_manager_is_tick_multiple(tick_value,
                major_tick_spacing, 1e-4);
            minor = window_manager_is_tick_multiple(tick_value,
                minor_tick_spacing, 1e-4);
            tick_length = major ? major_length :
                (minor ? minor_length : sub_length);
            color = wm_rgb_to_bgr(major ? manager->line_major : minor_color);
            if (!manager->backend.draw_line(manager->backend.context, frame,
                (WmPoint){x, tape_y},
                (WmPoint){x, tape_y + tick_length}, color,
                major ? 2 : 1, true))
                return false;
            if ((major || (label_on_minor && minor)) &&
                tick_formatter != NULL)
            {
                if (!tick_formatter(tick_value, label, sizeof(label),
                    tick_formatter_parameter))
                    return false;
                if (!manager->backend.draw_text(manager->backend.context,
                    frame, label, (WmPoint){x, tape_y - label_gap}, "mb",
                    "numeric", label_font_size, manager->text_primary, 0.98))
                    return false;
            }
        }
    }
    if (!manager->backend.draw_text(manager->backend.context, frame, title,
        title_center, "mm", "label", title_font_size,
        manager->text_secondary, 0.95))
        return false;
    if (show_center_box)
    {
        WmRect bounds;
        int pad_x = window_manager_scale_x(frame->width, 10.0);
        int pad_y = window_manager_scale_y(frame->height, 5.0);
        if (pad_x < 10)
            pad_x = 10;
        if (pad_y < 5)
            pad_y = 5;
        if (center_formatter == NULL ||
            !center_formatter(center_value, label, sizeof(label),
                              center_formatter_parameter) ||
            !window_manager_draw_value_box(manager, frame, label, box_center,
                center_font_size, pad_x, pad_y, "numeric",
                manager->text_primary, &bounds))
            return false;
    }
    if (show_center_marker)
    {
        int marker_offset = window_manager_scale_y(frame->height, 18.0);
        int marker_width = window_manager_scale_x(frame->width, 14.0);
        int marker_height = window_manager_scale_y(frame->height, 11.0);
        if (marker_offset < 14)
            marker_offset = 14;
        if (marker_width < 10)
            marker_width = 10;
        if (marker_height < 7)
            marker_height = 7;
        if (!window_manager_draw_triangle_marker(manager, frame,
            (WmPoint){box_center.x, box_center.y - marker_offset},
            "down", marker_width, marker_height, manager->text_primary, 0.95))
            return false;
    }
    if (has_motion_offset && fabs(motion_offset_deg) <= display_range_deg)
    {
        int x = (int)wm_round_even((double)center_x +
                                   motion_offset_deg * pixels_per_deg);
        if (x >= 0 && x < frame->width)
        {
            int offset = window_manager_scale_y(frame->height, 20.0);
            int width = window_manager_scale_x(frame->width, 12.0);
            int height = window_manager_scale_y(frame->height, 8.0);
            if (offset < 16)
                offset = 16;
            if (width < 8)
                width = 8;
            if (height < 6)
                height = 6;
            if (!window_manager_draw_triangle_marker(manager, frame,
                (WmPoint){x, tape_y + offset}, "up", width, height,
                manager->text_secondary, 0.82))
                return false;
        }
    }
    return true;
}

bool window_manager_draw_vertical_graticule(WindowManager *manager,
    WmFrame *frame, const char *title, double center_value, int scale_x,
    WmPoint title_center, int y0, int y1, double display_range_deg,
    double major_tick_spacing, double minor_tick_spacing,
    bool has_sub_minor_spacing, double sub_minor_tick_spacing,
    int title_font_size, int label_font_size,
    WmFormatValueCallback tick_formatter, void *tick_formatter_parameter,
    bool has_motion_offset, double motion_offset_deg)
{
    double pixels_per_deg, effective_spacing, limit;
    int center_y, last_tick_y = INT_MIN;
    int sub_length, minor_length, major_length, label_gap;
    bool use_sub = false, label_on_minor;
    char label[128];
    if (manager == NULL || !wm_frame_valid(frame) || title == NULL ||
        display_range_deg <= 0.0 || major_tick_spacing <= 0.0 ||
        minor_tick_spacing <= 0.0 || manager->backend.draw_line == NULL ||
        manager->backend.draw_text == NULL)
        return false;
    center_y = (int)wm_round_even(((double)y0 + (double)y1) / 2.0);
    pixels_per_deg = (double)((y1 - y0) > 1 ? y1 - y0 : 1) /
        (display_range_deg * 2.0);
    sub_length = window_manager_scale_x(frame->width, 5.0);
    if (sub_length < 3)
        sub_length = 3;
    minor_length = window_manager_scale_x(frame->width, 8.0);
    if (minor_length < 5)
        minor_length = 5;
    major_length = window_manager_scale_x(frame->width, 18.0);
    if (major_length < minor_length + 4)
        major_length = minor_length + 4;
    label_gap = window_manager_scale_x(frame->width, 16.0);
    if (label_gap < 12)
        label_gap = 12;
    if (has_sub_minor_spacing && pixels_per_deg * sub_minor_tick_spacing >= 8.0)
    {
        use_sub = true;
        effective_spacing = sub_minor_tick_spacing;
    }
    else
        effective_spacing = minor_tick_spacing;
    label_on_minor = use_sub && pixels_per_deg * minor_tick_spacing >= 42.0;
    if (!isfinite(center_value / effective_spacing) ||
        fabs(center_value / effective_spacing) > 1e12)
        return false;
    limit = center_value + display_range_deg + effective_spacing * 0.5;
    {
        long long index = (long long)floor(
            (center_value - display_range_deg) / effective_spacing);
        double tick = (double)index * effective_spacing;
        for (size_t iteration = 0;
             tick <= limit && iteration < 100000U;
             ++iteration, tick = (double)++index * effective_spacing)
        {
            int y = (int)wm_round_even((double)center_y -
                (tick - center_value) * pixels_per_deg);
            bool major, minor;
            int length;
            WmBgr color;
            if (y < y0 || y > y1 || y == last_tick_y)
                continue;
            last_tick_y = y;
            major = window_manager_is_tick_multiple(tick,
                major_tick_spacing, 1e-4);
            minor = window_manager_is_tick_multiple(tick,
                minor_tick_spacing, 1e-4);
            length = major ? major_length : (minor ? minor_length : sub_length);
            color = wm_rgb_to_bgr(major ? manager->line_major :
                                          manager->text_secondary);
            if (!manager->backend.draw_line(manager->backend.context, frame,
                (WmPoint){scale_x, y}, (WmPoint){scale_x + length, y},
                color, major ? 2 : 1, true))
                return false;
            if ((major || (label_on_minor && minor)) && tick_formatter != NULL)
            {
                if (!tick_formatter(tick, label, sizeof(label),
                    tick_formatter_parameter))
                    return false;
                if (!manager->backend.draw_text(manager->backend.context,
                    frame, label, (WmPoint){scale_x + length + label_gap, y},
                    "lm", "numeric", label_font_size,
                    manager->text_primary, 0.98))
                    return false;
            }
        }
    }
    if (!manager->backend.draw_text(manager->backend.context, frame, title,
        title_center, "mm", "label", title_font_size,
        manager->text_secondary, 0.95))
        return false;
    if (has_motion_offset && fabs(motion_offset_deg) <= display_range_deg)
    {
        int y = (int)wm_round_even((double)center_y -
            motion_offset_deg * pixels_per_deg);
        int offset = window_manager_scale_x(frame->width, 20.0);
        int width = window_manager_scale_x(frame->width, 8.0);
        int height = window_manager_scale_y(frame->height, 12.0);
        if (offset < 16)
            offset = 16;
        if (width < 6)
            width = 6;
        if (height < 8)
            height = 8;
        if (y >= y0 && y <= y1 &&
            !window_manager_draw_triangle_marker(manager, frame,
                (WmPoint){scale_x + offset, y}, "left", width, height,
                manager->text_secondary, 0.82))
            return false;
    }
    return true;
}

double window_manager_normalize_signed_angle_deg(double angle_deg)
{
    while (angle_deg >= 180.0)
        angle_deg -= 360.0;
    while (angle_deg < -180.0)
        angle_deg += 360.0;
    return angle_deg;
}

double window_manager_wrap_delta_deg(double value, double center,
                                     bool has_wrap, double wrap)
{
    double delta = value - center;
    double remainder;
    if (!has_wrap)
        return delta;
    if (wrap == 0.0)
        return NAN;
    remainder = fmod(delta + wrap / 2.0, wrap);
    if (remainder != 0.0 &&
        ((remainder < 0.0) != (wrap < 0.0)))
        remainder += wrap;
    return remainder - wrap / 2.0;
}

bool window_manager_is_tick_multiple(double value, double spacing,
                                     double tolerance)
{
    double ratio;
    if (spacing <= 0.0)
        return false;
    ratio = value / spacing;
    return fabs(ratio - wm_round_even(ratio)) <= tolerance;
}

size_t window_manager_iter_tick_values(double start_value,
    double end_value, double spacing, double *values, size_t capacity)
{
    double tick_value;
    double limit;
    long long tick_index;
    size_t count = 0U;
    if (spacing <= 0.0 || values == NULL || capacity == 0U)
        return 0U;
    if (start_value / spacing < (double)LLONG_MIN ||
        start_value / spacing > (double)LLONG_MAX)
        return 0U;
    tick_index = (long long)floor(start_value / spacing);
    tick_value = (double)tick_index * spacing;
    limit = end_value + spacing * 0.5;
    while (tick_value <= limit && count < capacity)
    {
        values[count++] = nearbyint(tick_value * 1000000.0) / 1000000.0;
        if (tick_index == LLONG_MAX)
            break;
        ++tick_index;
        tick_value = (double)tick_index * spacing;
    }
    return count;
}

bool window_manager_format_heading_value(double value, char *output,
                                         size_t capacity)
{
    double rounded, wrapped;
    if (output == NULL || capacity < 4U || !isfinite(value))
        return false;
    rounded = wm_round_even(value);
    wrapped = fmod(rounded, 360.0);
    if (wrapped < 0.0)
        wrapped += 360.0;
    (void)snprintf(output, capacity, "%03d", (int)wrapped);
    return true;
}

bool window_manager_format_signed_degree(double value, char *output,
                                         size_t capacity)
{
    double rounded;
    int written;
    if (output == NULL || capacity == 0U || !isfinite(value))
        return false;
    rounded = wm_round_even(value);
    if (rounded == 0.0)
        written = snprintf(output, capacity, "0\xC2\xB0");
    else
        written = snprintf(output, capacity, "%+.0f\xC2\xB0", rounded);
    return written >= 0 && (size_t)written < capacity;
}

bool window_manager_format_dms_simple(double decimal_degrees, bool is_lat,
                                      char *output, size_t capacity)
{
    double degrees, minutes_float, seconds;
    int degrees_truncated, minutes;
    char hemisphere;
    int written;
    if (output == NULL || capacity == 0U || !isfinite(decimal_degrees))
        return false;
    degrees = trunc(decimal_degrees);
    minutes_float = fabs(decimal_degrees - degrees) * 60.0;
    minutes = (int)trunc(minutes_float);
    seconds = (minutes_float - (double)minutes) * 60.0;
    if (degrees < (double)INT32_MIN || degrees > (double)INT32_MAX)
        return false;
    degrees_truncated = (int)degrees;
    if (decimal_degrees >= 0.0)
        hemisphere = 'N';
    else if (is_lat)
        hemisphere = 'S';
    else
        hemisphere = 'W';
    written = snprintf(output, capacity, "%ddeg%d'%.2f\" %c",
        abs(degrees_truncated), minutes, seconds, hemisphere);
    return written >= 0 && (size_t)written < capacity;
}

bool window_manager_is_right_mouse_event(int event, int flags,
                                         int down, int up, int double_click,
                                         int right_button_flag)
{
    if (event == down || event == up || event == double_click)
        return true;
    return right_button_flag != 0 &&
        (((unsigned int)flags & (unsigned int)right_button_flag) != 0U);
}

static void wm_filtered_mouse_callback(int event, int x, int y, int flags,
                                       void *parameter)
{
    WindowManager *manager = (WindowManager *)parameter;
    if (manager == NULL || manager->mouse_callback == NULL)
        return;
    if (event != manager->right_button_down_event &&
        window_manager_is_right_mouse_event(event, flags,
            manager->right_button_down_event,
            manager->right_button_up_event,
            manager->right_button_double_click_event,
            manager->right_button_flag))
        return;
    manager->mouse_callback(event, x, y, flags,
                            manager->mouse_callback_parameter);
}

bool window_manager_set_mouse_callback(WindowManager *manager,
    WmMouseCallback callback, void *parameter, int right_button_down_event,
    int right_button_up_event, int right_button_double_click_event,
    int right_button_flag)
{
    if (manager == NULL || callback == NULL ||
        manager->backend.set_mouse_callback == NULL)
        return false;
    manager->mouse_callback = callback;
    manager->mouse_callback_parameter = parameter;
    manager->right_button_down_event = right_button_down_event;
    manager->right_button_up_event = right_button_up_event;
    manager->right_button_double_click_event =
        right_button_double_click_event;
    manager->right_button_flag = right_button_flag;
    if (!manager->backend.set_mouse_callback(manager->backend.context,
        manager->window_name, wm_filtered_mouse_callback, manager))
    {
        wm_set_error(manager, "Failed to register window mouse callback.");
        return false;
    }
    return true;
}

bool window_manager_set_mode(WindowManager *manager, const char *mode_name)
{
    if (manager == NULL || mode_name == NULL)
        return false;
    for (size_t i = 0; i < manager->graticule_mode_count; ++i)
    {
        if (strcmp(manager->graticule_modes[i], mode_name) == 0)
        {
            manager->current_mode_index = (int)i;
            return true;
        }
    }
    return false;
}

const char *window_manager_get_mode(const WindowManager *manager)
{
    if (manager == NULL || manager->current_mode_index < 0 ||
        (size_t)manager->current_mode_index >= manager->graticule_mode_count)
        return NULL;
    return manager->graticule_modes[manager->current_mode_index];
}

const char *window_manager_toggle_mode(WindowManager *manager)
{
    char message[WM_MODE_CAPACITY + 64U];
    if (manager == NULL || manager->graticule_mode_count == 0U)
        return NULL;
    manager->current_mode_index =
        (manager->current_mode_index + 1) %
        (int)manager->graticule_mode_count;
    (void)snprintf(message, sizeof(message), "Graticule mode changed to: %s",
        manager->graticule_modes[manager->current_mode_index]);
    (void)puts(message);
    return manager->graticule_modes[manager->current_mode_index];
}

const char *window_manager_get_graticule_mode(const WindowManager *manager)
{
    return window_manager_get_mode(manager);
}

const char *window_manager_toggle_graticule_mode(WindowManager *manager)
{
    return window_manager_toggle_mode(manager);
}

bool window_manager_set_graticule_mode(WindowManager *manager,
                                       const char *mode_name)
{
    return window_manager_set_mode(manager, mode_name);
}

static bool wm_toggle_flag(bool *flag)
{
    if (flag == NULL)
        return false;
    *flag = !*flag;
    return *flag;
}

bool window_manager_toggle_artificial_horizon(WindowManager *manager)
{
    return manager != NULL &&
        wm_toggle_flag(&manager->artificial_horizon_enabled);
}

bool window_manager_toggle_star_field(WindowManager *manager)
{
    return manager != NULL && wm_toggle_flag(&manager->star_field_enabled);
}

bool window_manager_toggle_adsb_overlay(WindowManager *manager)
{
    return manager != NULL && wm_toggle_flag(&manager->adsb_overlay_enabled);
}

bool window_manager_toggle_adsb_cue_overlay(WindowManager *manager)
{
    return manager != NULL &&
        wm_toggle_flag(&manager->adsb_cue_overlay_enabled);
}

bool window_manager_toggle_radar_cue_overlay(WindowManager *manager)
{
    return manager != NULL &&
        wm_toggle_flag(&manager->radar_cue_overlay_enabled);
}

bool window_manager_set_artificial_horizon(WindowManager *manager, bool enabled)
{
    if (manager == NULL)
        return false;
    manager->artificial_horizon_enabled = enabled;
    return true;
}

bool window_manager_set_star_field(WindowManager *manager, bool enabled)
{
    if (manager == NULL)
        return false;
    manager->star_field_enabled = enabled;
    return true;
}

bool window_manager_set_adsb_overlay(WindowManager *manager, bool enabled)
{
    if (manager == NULL)
        return false;
    manager->adsb_overlay_enabled = enabled;
    return true;
}

bool window_manager_set_adsb_cue_overlay(WindowManager *manager, bool enabled)
{
    if (manager == NULL)
        return false;
    manager->adsb_cue_overlay_enabled = enabled;
    return true;
}

bool window_manager_set_radar_cue_overlay(WindowManager *manager, bool enabled)
{
    if (manager == NULL)
        return false;
    manager->radar_cue_overlay_enabled = enabled;
    return true;
}

bool window_manager_set_artificial_horizon_enabled(WindowManager *manager,
                                                    bool enabled)
{
    return window_manager_set_artificial_horizon(manager, enabled);
}

bool window_manager_is_artificial_horizon_enabled(
    const WindowManager *manager)
{
    return manager != NULL && manager->artificial_horizon_enabled;
}

bool window_manager_set_star_field_enabled(WindowManager *manager,
                                            bool enabled)
{
    return window_manager_set_star_field(manager, enabled);
}

bool window_manager_is_star_field_enabled(const WindowManager *manager)
{
    return manager != NULL && manager->star_field_enabled;
}

bool window_manager_set_adsb_overlay_enabled(WindowManager *manager,
                                              bool enabled)
{
    return window_manager_set_adsb_overlay(manager, enabled);
}

bool window_manager_is_adsb_overlay_enabled(const WindowManager *manager)
{
    return manager != NULL && manager->adsb_overlay_enabled;
}

bool window_manager_set_adsb_cue_overlay_enabled(WindowManager *manager,
                                                  bool enabled)
{
    return window_manager_set_adsb_cue_overlay(manager, enabled);
}

bool window_manager_is_adsb_cue_overlay_enabled(
    const WindowManager *manager)
{
    return manager != NULL && manager->adsb_cue_overlay_enabled;
}

bool window_manager_set_radar_cue_overlay_enabled(WindowManager *manager,
                                                   bool enabled)
{
    return window_manager_set_radar_cue_overlay(manager, enabled);
}

bool window_manager_is_radar_cue_overlay_enabled(
    const WindowManager *manager)
{
    return manager != NULL && manager->radar_cue_overlay_enabled;
}

bool window_manager_toggle_spotlight_article(WindowManager *manager,
                                             const char *article_label)
{
    char normalized[WM_MODE_CAPACITY];
    if (manager == NULL || article_label == NULL)
        return false;
    if (!wm_normalize_label(normalized, sizeof(normalized), article_label))
    {
        wm_set_error(manager, "Spotlight article label exceeds C capacity.");
        return false;
    }
    if (normalized[0] == '\0')
        return false;
    for (size_t i = 0; i < manager->spotlight_count; ++i)
    {
        if (manager->spotlight_enabled[i] &&
            strcmp(manager->spotlight_labels[i], normalized) == 0)
        {
            manager->spotlight_enabled[i] = false;
            return false;
        }
    }
    for (size_t i = 0; i < manager->spotlight_count; ++i)
    {
        if (strcmp(manager->spotlight_labels[i], normalized) == 0)
        {
            manager->spotlight_enabled[i] = true;
            return true;
        }
    }
    if (manager->spotlight_count >= WM_MAX_SPOTLIGHTS)
    {
        wm_set_error(manager, "Spotlight article capacity exceeded.");
        return false;
    }
    if (!wm_copy_string(manager->spotlight_labels[manager->spotlight_count],
        sizeof(manager->spotlight_labels[manager->spotlight_count]), normalized))
    {
        wm_set_error(manager, "Spotlight article label exceeds C capacity.");
        return false;
    }
    manager->spotlight_enabled[manager->spotlight_count] = true;
    ++manager->spotlight_count;
    return true;
}

bool window_manager_is_spotlight_article_enabled(
    const WindowManager *manager, const char *article_label)
{
    char normalized[WM_MODE_CAPACITY];
    if (manager == NULL || article_label == NULL)
        return false;
    if (!wm_normalize_label(normalized, sizeof(normalized), article_label))
        return false;
    for (size_t i = 0; i < manager->spotlight_count; ++i)
    {
        if (manager->spotlight_enabled[i] &&
            strcmp(manager->spotlight_labels[i], normalized) == 0)
            return true;
    }
    return false;
}

bool window_manager_get_enabled_spotlight_articles(
    const WindowManager *manager, const char **labels, size_t capacity,
    size_t *count)
{
    size_t used = 0U;
    if (manager == NULL || count == NULL ||
        (capacity > 0U && labels == NULL))
        return false;
    for (size_t i = 0; i < manager->spotlight_count; ++i)
    {
        if (!manager->spotlight_enabled[i])
            continue;
        if (used >= capacity)
        {
            *count = used + 1U;
            return false;
        }
        labels[used++] = manager->spotlight_labels[i];
    }
    *count = used;
    for (size_t i = 1; i < used; ++i)
    {
        const char *value = labels[i];
        size_t j = i;
        while (j > 0U && strcmp(labels[j - 1U], value) > 0)
        {
            labels[j] = labels[j - 1U];
            --j;
        }
        labels[j] = value;
    }
    return true;
}

void window_manager_rotation_x(double angle_deg, double matrix[3][3])
{
    double angle = angle_deg * (3.14159265358979323846 / 180.0);
    double c = cos(angle), s = sin(angle);
    if (matrix == NULL)
        return;
    const double values[3][3] = {
        {1.0, 0.0, 0.0}, {0.0, c, -s}, {0.0, s, c}
    };
    memcpy(matrix, values, sizeof(values));
}

void window_manager_rotation_y(double angle_deg, double matrix[3][3])
{
    double angle = angle_deg * (3.14159265358979323846 / 180.0);
    double c = cos(angle), s = sin(angle);
    if (matrix == NULL)
        return;
    const double values[3][3] = {
        {c, 0.0, s}, {0.0, 1.0, 0.0}, {-s, 0.0, c}
    };
    memcpy(matrix, values, sizeof(values));
}

void window_manager_rotation_z(double angle_deg, double matrix[3][3])
{
    double angle = angle_deg * (3.14159265358979323846 / 180.0);
    double c = cos(angle), s = sin(angle);
    if (matrix == NULL)
        return;
    const double values[3][3] = {
        {c, -s, 0.0}, {s, c, 0.0}, {0.0, 0.0, 1.0}
    };
    memcpy(matrix, values, sizeof(values));
}

static void wm_matrix_multiply(double left[3][3],
                               double right[3][3],
                               double output[3][3])
{
    double result[3][3] = {{0}};
    for (size_t row = 0; row < 3U; ++row)
        for (size_t column = 0; column < 3U; ++column)
            for (size_t k = 0; k < 3U; ++k)
                result[row][column] += left[row][k] * right[k][column];
    memcpy(output, result, sizeof(result));
}

static void wm_matrix_vector(double matrix[3][3],
                             const double vector[3], double output[3])
{
    for (size_t row = 0; row < 3U; ++row)
        output[row] = matrix[row][0] * vector[0] +
            matrix[row][1] * vector[1] + matrix[row][2] * vector[2];
}

void window_manager_tracker_camera_basis(double mount_yaw_deg,
    double mount_pitch_deg, double pan_deg, double tilt_deg,
    double axis_right[3], double axis_down[3], double axis_forward[3])
{
    double r_yaw[3][3], r_pan[3][3], r_tilt[3][3];
    double first[3][3], rotation[3][3];
    static const double right[3] = {0.0, 1.0, 0.0};
    static const double down[3] = {0.0, 0.0, 1.0};
    static const double forward[3] = {1.0, 0.0, 0.0};
    if (axis_right == NULL || axis_down == NULL || axis_forward == NULL)
        return;
    window_manager_rotation_z(mount_yaw_deg, r_yaw);
    window_manager_rotation_z(pan_deg, r_pan);
    window_manager_rotation_y(-tilt_deg + mount_pitch_deg, r_tilt);
    wm_matrix_multiply(r_yaw, r_pan, first);
    wm_matrix_multiply(first, r_tilt, rotation);
    wm_matrix_vector(rotation, right, axis_right);
    wm_matrix_vector(rotation, down, axis_down);
    wm_matrix_vector(rotation, forward, axis_forward);
}

void window_manager_gravity_vehicle_frame(double roll_deg, double pitch_deg,
                                          double gravity[3])
{
    double roll, pitch, magnitude;
    if (gravity == NULL)
        return;
    roll = roll_deg * (3.14159265358979323846 / 180.0);
    pitch = pitch_deg * (3.14159265358979323846 / 180.0);
    gravity[0] = -sin(pitch);
    gravity[1] = sin(roll) * cos(pitch);
    gravity[2] = cos(roll) * cos(pitch);
    magnitude = sqrt(gravity[0] * gravity[0] +
        gravity[1] * gravity[1] + gravity[2] * gravity[2]);
    if (magnitude <= 1e-9)
    {
        gravity[0] = 0.0;
        gravity[1] = 0.0;
        gravity[2] = 1.0;
        return;
    }
    for (size_t i = 0; i < 3U; ++i)
        gravity[i] /= magnitude;
}

bool window_manager_draw_artificial_horizon(WindowManager *manager,
    WmFrame *frame, double roll_deg, double pitch_deg,
    double mount_yaw_deg, double mount_pitch_deg, double pan_deg,
    double tilt_deg, bool has_source_resolution, WmSize source_resolution)
{
    WmRect content;
    WmPointF intersections[4];
    size_t intersection_count = 0U;
    double gravity_vehicle[3], axis_right[3], axis_down[3], axis_forward[3];
    double gravity_camera[3], gravity_magnitude;
    double fx, fy, center_x, center_y, gx, gy, gz;
    double best_distance_squared = -1.0;
    size_t best_first = 0U, best_second = 0U;
    WmPoint segment_start, segment_end, left_end, right_start;
    WmPointF first, second, direction, normal, center_to_line, split_center;
    double projection_first, projection_second, gap_radius, line_offset;
    double projection_start, projection_end, direction_magnitude;
    double epsilon = 1e-6;

    if (manager == NULL || !wm_frame_valid(frame))
        return false;
    if (!manager->artificial_horizon_enabled)
        return true;
    if (manager->backend.draw_line == NULL)
    {
        wm_set_error(manager,
            "Artificial horizon rendering requires a line callback.");
        return false;
    }
    if (has_source_resolution)
    {
        if (!window_manager_get_content_rect(manager, source_resolution,
                                              &content))
            return false;
    }
    else
        content = (WmRect){0, 0, frame->width, frame->height};
    if (content.width <= 1 || content.height <= 1)
        return true;

    window_manager_gravity_vehicle_frame(roll_deg, pitch_deg, gravity_vehicle);
    window_manager_tracker_camera_basis(mount_yaw_deg, mount_pitch_deg,
        pan_deg, tilt_deg, axis_right, axis_down, axis_forward);
    gravity_camera[0] = gravity_vehicle[0] * axis_right[0] +
        gravity_vehicle[1] * axis_right[1] +
        gravity_vehicle[2] * axis_right[2];
    gravity_camera[1] = gravity_vehicle[0] * axis_down[0] +
        gravity_vehicle[1] * axis_down[1] +
        gravity_vehicle[2] * axis_down[2];
    gravity_camera[2] = gravity_vehicle[0] * axis_forward[0] +
        gravity_vehicle[1] * axis_forward[1] +
        gravity_vehicle[2] * axis_forward[2];
    gravity_magnitude = sqrt(gravity_camera[0] * gravity_camera[0] +
        gravity_camera[1] * gravity_camera[1] +
        gravity_camera[2] * gravity_camera[2]);
    if (gravity_magnitude <= 1e-9)
        return true;
    for (size_t axis = 0U; axis < 3U; ++axis)
        gravity_camera[axis] /= gravity_magnitude;

    fx = ((double)content.width / 2.0) /
        fmax(1e-6, tan(fmax(1e-6, manager->fov_h) *
            (3.14159265358979323846 / 360.0)));
    fy = ((double)content.height / 2.0) /
        fmax(1e-6, tan(fmax(1e-6, manager->fov_v) *
            (3.14159265358979323846 / 360.0)));
    center_x = (double)content.x + (double)content.width / 2.0;
    center_y = (double)content.y + (double)content.height / 2.0;
    gx = gravity_camera[0];
    gy = gravity_camera[1];
    gz = gravity_camera[2];

    if (fabs(gy) > epsilon)
    {
        const double edge_x[2] = {
            (double)content.x, (double)(content.x + content.width - 1)
        };
        for (size_t edge = 0U; edge < 2U; ++edge)
        {
            double normalized_x = (edge_x[edge] - center_x) / fx;
            double normalized_y = -((gx * normalized_x) + gz) / gy;
            double pixel_y = center_y + normalized_y * fy;
            if (pixel_y >= (double)content.y - 0.5 &&
                pixel_y <= (double)(content.y + content.height - 1) + 0.5)
            {
                bool duplicate = false;
                for (size_t i = 0U; i < intersection_count; ++i)
                    if (fabs(intersections[i].x - edge_x[edge]) < 1.0 &&
                        fabs(intersections[i].y - pixel_y) < 1.0)
                        duplicate = true;
                if (!duplicate)
                    intersections[intersection_count++] =
                        (WmPointF){edge_x[edge], pixel_y};
            }
        }
    }
    if (fabs(gx) > epsilon)
    {
        const double edge_y[2] = {
            (double)content.y, (double)(content.y + content.height - 1)
        };
        for (size_t edge = 0U; edge < 2U; ++edge)
        {
            double normalized_y = (edge_y[edge] - center_y) / fy;
            double normalized_x = -((gy * normalized_y) + gz) / gx;
            double pixel_x = center_x + normalized_x * fx;
            if (pixel_x >= (double)content.x - 0.5 &&
                pixel_x <= (double)(content.x + content.width - 1) + 0.5)
            {
                bool duplicate = false;
                for (size_t i = 0U; i < intersection_count; ++i)
                    if (fabs(intersections[i].x - pixel_x) < 1.0 &&
                        fabs(intersections[i].y - edge_y[edge]) < 1.0)
                        duplicate = true;
                if (!duplicate && intersection_count < 4U)
                    intersections[intersection_count++] =
                        (WmPointF){pixel_x, edge_y[edge]};
            }
        }
    }
    if (intersection_count < 2U)
        return true;

    for (size_t i = 0U; i < intersection_count; ++i)
    {
        for (size_t j = i + 1U; j < intersection_count; ++j)
        {
            double dx = intersections[j].x - intersections[i].x;
            double dy = intersections[j].y - intersections[i].y;
            double distance_squared = dx * dx + dy * dy;
            if (distance_squared > best_distance_squared)
            {
                best_distance_squared = distance_squared;
                best_first = i;
                best_second = j;
            }
        }
    }
    first = intersections[best_first];
    second = intersections[best_second];
    direction.x = second.x - first.x;
    direction.y = second.y - first.y;
    direction_magnitude = hypot(direction.x, direction.y);
    if (direction_magnitude <= 1e-6)
        return true;
    direction.x /= direction_magnitude;
    direction.y /= direction_magnitude;
    normal = (WmPointF){-direction.y, direction.x};
    center_to_line = (WmPointF){first.x - center_x, first.y - center_y};
    line_offset = center_to_line.x * normal.x +
        center_to_line.y * normal.y;
    split_center = (WmPointF){
        center_x + normal.x * line_offset,
        center_y + normal.y * line_offset
    };
    projection_first = (first.x - split_center.x) * direction.x +
        (first.y - split_center.y) * direction.y;
    projection_second = (second.x - split_center.x) * direction.x +
        (second.y - split_center.y) * direction.y;
    if (projection_first <= projection_second)
    {
        segment_start = (WmPoint){(int)nearbyint(first.x),
                                  (int)nearbyint(first.y)};
        segment_end = (WmPoint){(int)nearbyint(second.x),
                                (int)nearbyint(second.y)};
        projection_start = projection_first;
        projection_end = projection_second;
    }
    else
    {
        segment_start = (WmPoint){(int)nearbyint(second.x),
                                  (int)nearbyint(second.y)};
        segment_end = (WmPoint){(int)nearbyint(first.x),
                                (int)nearbyint(first.y)};
        projection_start = projection_second;
        projection_end = projection_first;
    }
    gap_radius = fmax(10.0,
        (double)(content.width < content.height
            ? content.width : content.height) * 0.022);
    left_end = (WmPoint){
        (int)nearbyint(split_center.x +
            direction.x * fmax(projection_start, -gap_radius)),
        (int)nearbyint(split_center.y +
            direction.y * fmax(projection_start, -gap_radius))
    };
    right_start = (WmPoint){
        (int)nearbyint(split_center.x +
            direction.x * fmin(projection_end, gap_radius)),
        (int)nearbyint(split_center.y +
            direction.y * fmin(projection_end, gap_radius))
    };
    if (projection_start < -gap_radius &&
        !manager->backend.draw_line(manager->backend.context, frame,
            segment_start, left_end, wm_rgb_to_bgr(manager->line_major),
            2, true))
        return false;
    if (projection_end > gap_radius &&
        !manager->backend.draw_line(manager->backend.context, frame,
            right_start, segment_end, wm_rgb_to_bgr(manager->line_major),
            2, true))
        return false;
    return true;
}

static bool wm_copy_trimmed(char *output, size_t capacity, const char *input)
{
    const unsigned char *start;
    const unsigned char *end;
    size_t length;
    if (output == NULL || capacity == 0U)
        return false;
    output[0] = '\0';
    if (input == NULL)
        return true;
    start = (const unsigned char *)input;
    while (*start != '\0' && isspace(*start))
        ++start;
    end = start + strlen((const char *)start);
    while (end > start && isspace(end[-1]))
        --end;
    length = (size_t)(end - start);
    if (length >= capacity)
        return false;
    memcpy(output, start, length);
    output[length] = '\0';
    return true;
}

bool window_manager_draw_adsb_cue_overlays(WindowManager *manager,
    WmFrame *frame, const WmAdsbCue *cues, size_t cue_count,
    WmSize source_resolution, WmBgr box_color, WmBgr center_color)
{
    WmRect content;
    int content_right, content_bottom;
    if (manager == NULL || !wm_frame_valid(frame) ||
        (cue_count > 0U && cues == NULL))
        return false;
    if (cue_count == 0U)
        return true;
    if (!window_manager_get_content_rect(manager, source_resolution, &content) ||
        content.width <= 0 || content.height <= 0)
        return false;
    if (manager->backend.draw_line == NULL ||
        manager->backend.draw_rectangle == NULL ||
        manager->backend.draw_cv_text == NULL ||
        manager->backend.measure_cv_text == NULL)
    {
        wm_set_error(manager,
            "ADS-B cue rendering requires line, rectangle, and CV text callbacks.");
        return false;
    }
    content_right = content.x + content.width - 1;
    content_bottom = content.y + content.height - 1;
    for (size_t cue_index = 0U; cue_index < cue_count; ++cue_index)
    {
        const WmAdsbCue *cue = &cues[cue_index];
        WmPoint display_point, center;
        WmPoint corners_start[8], corners_end[8];
        int box_width, box_height, x1, y1, x2, y2, corner_length;
        char squawk[96], callsign[128], range_text[48], label[280];
        size_t label_length = 0U;
        int text_width, text_height, baseline;
        int text_x, text_y, label_x1, label_y1, label_x2, label_y2;

        if (!cue->has_remote_x || !cue->has_remote_y ||
            !isfinite(cue->remote_x) || !isfinite(cue->remote_y))
            continue;
        if (!window_manager_map_remote_point_to_display(manager,
            (WmPointF){cue->remote_x, cue->remote_y}, source_resolution,
            source_resolution, false, (WmSize){0, 0}, &display_point))
            continue;
        center.x = display_point.x < content.x ? content.x :
            (display_point.x > content_right ? content_right :
             display_point.x);
        center.y = display_point.y < content.y ? content.y :
            (display_point.y > content_bottom ? content_bottom :
             display_point.y);
        box_width = cue->has_box_width && cue->box_width != 0
            ? cue->box_width : 120;
        box_height = cue->has_box_height && cue->box_height != 0
            ? cue->box_height : 120;
        if (box_width < 24)
            box_width = 24;
        if (box_height < 24)
            box_height = 24;
        x1 = center.x - box_width / 2;
        y1 = center.y - box_height / 2;
        x2 = center.x + box_width / 2;
        y2 = center.y + box_height / 2;
        if (x1 < content.x)
            x1 = content.x;
        if (y1 < content.y)
            y1 = content.y;
        if (x2 > content_right)
            x2 = content_right;
        if (y2 > content_bottom)
            y2 = content_bottom;
        corner_length = (x2 - x1 < y2 - y1 ? x2 - x1 : y2 - y1) / 5;
        if (corner_length < 12)
            corner_length = 12;
        corners_start[0] = (WmPoint){x1, y1};
        corners_end[0] = (WmPoint){x1 + corner_length, y1};
        corners_start[1] = (WmPoint){x1, y1};
        corners_end[1] = (WmPoint){x1, y1 + corner_length};
        corners_start[2] = (WmPoint){x2, y1};
        corners_end[2] = (WmPoint){x2 - corner_length, y1};
        corners_start[3] = (WmPoint){x2, y1};
        corners_end[3] = (WmPoint){x2, y1 + corner_length};
        corners_start[4] = (WmPoint){x1, y2};
        corners_end[4] = (WmPoint){x1 + corner_length, y2};
        corners_start[5] = (WmPoint){x1, y2};
        corners_end[5] = (WmPoint){x1, y2 - corner_length};
        corners_start[6] = (WmPoint){x2, y2};
        corners_end[6] = (WmPoint){x2 - corner_length, y2};
        corners_start[7] = (WmPoint){x2, y2};
        corners_end[7] = (WmPoint){x2, y2 - corner_length};
        for (size_t i = 0U; i < 8U; ++i)
            if (!manager->backend.draw_line(manager->backend.context, frame,
                corners_start[i], corners_end[i], box_color, 2, true))
                return false;
        if (!manager->backend.draw_line(manager->backend.context, frame,
            (WmPoint){center.x - 9, center.y},
            (WmPoint){center.x + 9, center.y}, center_color, 2, true) ||
            !manager->backend.draw_line(manager->backend.context, frame,
            (WmPoint){center.x, center.y - 9},
            (WmPoint){center.x, center.y + 9}, center_color, 2, true))
            return false;

        if (!wm_copy_trimmed(squawk, sizeof(squawk), cue->squawk) ||
            !wm_copy_trimmed(callsign, sizeof(callsign), cue->callsign))
            return false;
        label[0] = '\0';
        if (squawk[0] != '\0')
        {
            size_t length = strlen(squawk);
            memcpy(label, squawk, length);
            label_length = length;
        }
        if (callsign[0] != '\0')
        {
            if (label_length > 0U)
                label[label_length++] = ' ';
            size_t length = strlen(callsign);
            memcpy(label + label_length, callsign, length);
            label_length += length;
        }
        if (cue->has_range_km && isfinite(cue->range_km) &&
            cue->range_km >= 0.0)
        {
            (void)snprintf(range_text, sizeof(range_text), "%.1fkm",
                           cue->range_km);
            if (label_length > 0U)
                label[label_length++] = ' ';
            {
                size_t length = strlen(range_text);
                memcpy(label + label_length, range_text, length);
                label_length += length;
            }
        }
        label[label_length] = '\0';
        if (label_length == 0U)
            continue;
        if (!manager->backend.measure_cv_text(manager->backend.context,
            label, 0.56, 2, &text_width, &text_height, &baseline))
            return false;
        text_x = (int)fmax((double)content.x + 4.0,
            fmin((double)x1, (double)content_right - text_width - 8.0));
        text_y = y1 - 8;
        if (text_y - text_height < content.y)
            text_y = content_bottom - 6;
        if (text_y == content_bottom - 6)
            text_y = (int)fmin((double)content_bottom - 6.0,
                (double)y2 + text_height + baseline + 8.0);
        label_x1 = text_x - 4 < content.x ? content.x : text_x - 4;
        label_y1 = text_y - text_height - 4 < content.y
            ? content.y : text_y - text_height - 4;
        label_x2 = text_x + text_width + 4 > content_right
            ? content_right : text_x + text_width + 4;
        label_y2 = text_y + baseline + 4 > content_bottom
            ? content_bottom : text_y + baseline + 4;
        if (!manager->backend.draw_rectangle(manager->backend.context, frame,
            (WmPoint){label_x1, label_y1},
            (WmPoint){label_x2, label_y2}, (WmBgr){0U, 0U, 0U}, -1,
            true, false, 1.0) ||
            !manager->backend.draw_cv_text(manager->backend.context, frame,
            label, (WmPoint){text_x, text_y}, (WmBgr){255U, 255U, 255U},
            0.56, 2, manager->hud_text_outline_enabled,
            (WmBgr){18U, 18U, 18U}))
            return false;
    }
    return true;
}

bool window_manager_draw_satellite_icon(WindowManager *manager,
    WmFrame *frame, int x, int y, WmBgr color)
{
    if (manager == NULL || !wm_frame_valid(frame) ||
        manager->backend.draw_line == NULL ||
        manager->backend.draw_rectangle == NULL)
        return false;
    if (!manager->backend.draw_line(manager->backend.context, frame,
        (WmPoint){x - 2, y}, (WmPoint){x + 2, y}, color, 1, false) ||
        !manager->backend.draw_line(manager->backend.context, frame,
        (WmPoint){x, y - 2}, (WmPoint){x, y + 2}, color, 1, false) ||
        !manager->backend.draw_rectangle(manager->backend.context, frame,
        (WmPoint){x - 1, y - 1}, (WmPoint){x + 1, y + 1}, color, 1,
        false, false, 1.0))
        return false;
    return true;
}

bool window_manager_draw_navigation_block(WindowManager *manager,
    WmFrame *frame, double latitude, double longitude, bool has_course,
    double course_over_ground, bool has_speed, double speed_over_ground,
    bool has_altitude, double altitude, bool has_accuracy, double accuracy,
    const char *utc_time_text, const char *utc_date_text,
    bool has_satellites_used, int satellites_used, double wall_time_seconds)
{
    const WmBgr text_color = {0U, 255U, 255U};
    const WmBgr black = {0U, 0U, 0U};
    WmBgr fix_color;
    int block_x, block_y, block_width = 250, block_height = 150;
    int x_text, y_text, satellite_x, satellite_y;
    char lines[7][128];
    char satellite_text[32];
    double now = wall_time_seconds;
    struct timespec wall_time;
    bool blink_on;

    if (manager == NULL || !wm_frame_valid(frame))
        return false;
    if (!manager->show_imu_gps)
        return true;
    if (!isfinite(latitude) || !isfinite(longitude) ||
        (has_course && !isfinite(course_over_ground)) ||
        (has_speed && !isfinite(speed_over_ground)) ||
        (has_altitude && !isfinite(altitude)) ||
        (has_accuracy && !isfinite(accuracy)) ||
        utc_time_text == NULL || utc_date_text == NULL)
    {
        wm_set_error(manager, "Invalid navigation block input.");
        return false;
    }
    if (manager->backend.draw_rectangle == NULL ||
        manager->backend.draw_cv_text == NULL ||
        manager->backend.draw_line == NULL)
    {
        wm_set_error(manager,
            "Navigation rendering requires rectangle and CV text callbacks.");
        return false;
    }
    block_x = frame->width - block_width - 20;
    block_y = frame->height - block_height - 20;
    if (!manager->backend.draw_rectangle(manager->backend.context, frame,
        (WmPoint){block_x, block_y},
        (WmPoint){block_x + block_width, block_y + block_height}, black,
        -1, true, false, 0.8))
        return false;
    (void)snprintf(lines[0], sizeof(lines[0]), "Lat: %+0.5f deg", latitude);
    (void)snprintf(lines[1], sizeof(lines[1]), "Lon: %+0.5f deg", longitude);
    (void)snprintf(lines[2], sizeof(lines[2]), "COG: %.6f deg",
                   has_course ? (double)(int)course_over_ground : 0.0);
    (void)snprintf(lines[3], sizeof(lines[3]), "SOG: %.1f kt",
                   has_speed ? speed_over_ground : 0.0);
    (void)snprintf(lines[4], sizeof(lines[4]), "Alt: %.1f m",
                   has_altitude ? altitude : 0.0);
    (void)snprintf(lines[5], sizeof(lines[5]), "Accuracy: %.4f m",
                   has_accuracy ? accuracy : 0.0);
    (void)snprintf(lines[6], sizeof(lines[6]), "%.16s  %.16s",
                   utc_time_text, utc_date_text);
    x_text = block_x + 8;
    y_text = block_y + 22;
    for (size_t i = 0U; i < 7U; ++i)
    {
        if (!manager->backend.draw_cv_text(manager->backend.context, frame,
            lines[i], (WmPoint){x_text, y_text}, text_color, 0.65, 1,
            manager->hud_text_outline_enabled, (WmBgr){18U, 18U, 18U}))
            return false;
        y_text += 20;
    }
    satellites_used = has_satellites_used ? satellites_used : 0;
    satellite_x = block_x + block_width - 35;
    satellite_y = block_y + block_height / 2;
    fix_color = satellites_used >= 4 ? (WmBgr){0U, 255U, 0U} :
                                       (WmBgr){0U, 0U, 255U};
    if (!window_manager_draw_satellite_icon(manager, frame, satellite_x,
        satellite_y, fix_color))
        return false;
    (void)snprintf(satellite_text, sizeof(satellite_text), "%d",
                   satellites_used);
    if (!manager->backend.draw_cv_text(manager->backend.context, frame,
        satellite_text, (WmPoint){satellite_x + 12, satellite_y + 4},
        fix_color, 0.65, 1, manager->hud_text_outline_enabled,
        (WmBgr){18U, 18U, 18U}))
        return false;
    if (!isfinite(now) || now <= 0.0)
    {
        if (timespec_get(&wall_time, TIME_UTC) != TIME_UTC)
        {
            wm_set_error(manager,
                "Failed to read wall clock for navigation blink.");
            return false;
        }
        now = (double)wall_time.tv_sec +
            (double)wall_time.tv_nsec / 1000000000.0;
    }
    blink_on = fmod(floor(now * 2.0), 2.0) == 0.0;
    if (satellites_used < 4 && blink_on &&
        !manager->backend.draw_cv_text(manager->backend.context, frame,
            "NO FIX", (WmPoint){x_text, block_y + block_height - 10},
            (WmBgr){0U, 0U, 255U}, 0.65, 1,
            manager->hud_text_outline_enabled, (WmBgr){18U, 18U, 18U}))
        return false;
    return true;
}

bool window_manager_draw_status_banner(WindowManager *manager,
    WmFrame *frame, const char *status_text, bool blink,
    double font_scale, int thickness, bool has_center, WmPoint center,
    WmBgr text_color, double wall_time_seconds)
{
    int text_width, text_height, baseline;
    int max_text_width, center_x, center_y;
    int box_x1, box_x2, box_y1, box_y2, text_x, text_y;
    int padding = 10;
    double actual_scale = font_scale;
    double now = wall_time_seconds;
    struct timespec wall_time;
    if (manager == NULL || !wm_frame_valid(frame))
        return false;
    if (status_text == NULL || status_text[0] == '\0')
        return true;
    if (blink && manager->status_blink_hz > 0.0)
    {
        if (!isfinite(now) || now <= 0.0)
        {
            if (timespec_get(&wall_time, TIME_UTC) != TIME_UTC)
            {
                wm_set_error(manager,
                    "Failed to read wall clock for status banner blink.");
                return false;
            }
            now = (double)wall_time.tv_sec +
                (double)wall_time.tv_nsec / 1000000000.0;
        }
        if (fmod(trunc(now * manager->status_blink_hz), 2.0) != 0.0)
            return true;
    }
    if (!isfinite(actual_scale))
    {
        wm_set_error(manager, "Status banner font scale must be finite.");
        return false;
    }
    if (actual_scale < 0.4)
        actual_scale = 0.4;
    if (thickness < 1)
        thickness = 1;
    if (manager->backend.measure_cv_text == NULL ||
        manager->backend.draw_rectangle == NULL ||
        manager->backend.draw_cv_text == NULL)
    {
        wm_set_error(manager,
            "Status banner requires measurement, rectangle, and text callbacks.");
        return false;
    }
    if (!manager->backend.measure_cv_text(manager->backend.context,
        status_text, actual_scale, thickness, &text_width, &text_height,
        &baseline))
        return false;
    max_text_width = frame->width - 60;
    if (max_text_width < 40)
        max_text_width = 40;
    if (text_width > max_text_width)
    {
        actual_scale = fmax(0.4, actual_scale *
            ((double)max_text_width / fmax(1.0, (double)text_width)));
        if (!manager->backend.measure_cv_text(manager->backend.context,
            status_text, actual_scale, thickness, &text_width, &text_height,
            &baseline))
            return false;
    }
    center_x = has_center ? center.x : frame->width / 2;
    center_y = has_center ? center.y : frame->height / 2;
    box_x1 = center_x - text_width / 2 - padding;
    if (box_x1 < 10)
        box_x1 = 10;
    box_x2 = center_x + text_width / 2 + padding;
    if (box_x2 > frame->width - 10)
        box_x2 = frame->width - 10;
    box_y1 = center_y - (text_height + baseline + padding * 2) / 2;
    box_y2 = box_y1 + text_height + baseline + padding * 2;
    if (!manager->backend.draw_rectangle(manager->backend.context, frame,
        (WmPoint){box_x1, box_y1}, (WmPoint){box_x2, box_y2},
        (WmBgr){0U, 0U, 0U}, -1, true, false, 0.4))
        return false;
    text_x = center_x - text_width / 2;
    text_y = box_y1 + padding + text_height;
    return manager->backend.draw_cv_text(manager->backend.context, frame,
        status_text, (WmPoint){text_x, text_y}, text_color, actual_scale,
        thickness, manager->hud_text_outline_enabled,
        (WmBgr){18U, 18U, 18U});
}

void window_manager_offset_angles_at_range(double offset_x_mm,
    double offset_y_mm, double range_m, double *angle_x, double *angle_y)
{
    double range_mm = wm_max(1.0, range_m * 1000.0);
    if (angle_x != NULL)
        *angle_x = atan2(offset_x_mm, range_mm) *
            (180.0 / 3.14159265358979323846);
    if (angle_y != NULL)
        *angle_y = atan2(offset_y_mm, range_mm) *
            (180.0 / 3.14159265358979323846);
}

bool window_manager_toggle_fullscreen(WindowManager *manager)
{
    bool next;
    if (manager == NULL || manager->backend.set_fullscreen == NULL)
        return false;
    next = !manager->fullscreen;
    manager->fullscreen = next;
    if (!manager->backend.set_fullscreen(manager->backend.context,
        manager->window_name, next))
    {
        wm_set_error(manager, "Failed to set fullscreen window state.");
        return false;
    }
    if (manager->backend.set_keep_ratio != NULL)
        (void)manager->backend.set_keep_ratio(manager->backend.context,
                                              manager->window_name);
    return true;
}

bool window_manager_create_window(WindowManager *manager)
{
    char error[WM_REASON_CAPACITY] = "";
    WmSize size;
    int window_flags;
    if (manager == NULL || manager->backend.create_window == NULL)
        return false;
    window_flags = manager->window_normal_flag |
                   manager->window_keep_ratio_flag;
    if (!manager->highgui_mouse_bindings)
        window_flags |= manager->window_gui_normal_flag;
    if (!manager->backend.create_window(manager->backend.context,
        manager->window_name, window_flags, error, sizeof(error)))
    {
        wm_set_error(manager, error[0] != '\0' ? error :
                     "Failed to create display window.");
        return false;
    }
    if (manager->backend.get_monitor_size != NULL &&
        manager->backend.get_monitor_size(manager->backend.context,
            manager->window_name, &size) &&
        size.width > 0 && size.height > 0)
    {
        manager->display_width = size.width;
        manager->display_height = size.height;
    }
    if (manager->backend.move_resize_window != NULL &&
        !manager->backend.move_resize_window(manager->backend.context,
            manager->window_name, 0, 0, manager->display_width,
            manager->display_height))
    {
        wm_set_error(manager, "Failed to position or size display window.");
        return false;
    }
    if (manager->backend.set_fullscreen != NULL)
    {
        if (manager->backend.set_fullscreen(manager->backend.context,
            manager->window_name, true))
        {
            manager->fullscreen = true;
            if (manager->backend.set_keep_ratio != NULL)
                (void)manager->backend.set_keep_ratio(
                    manager->backend.context, manager->window_name);
        }
        else
            manager->fullscreen = false;
    }
    return true;
}

void window_manager_refresh_display_geometry(WindowManager *manager,
    bool force, double now_monotonic)
{
    WmRect rect;
    if (manager == NULL || manager->fullscreen ||
        manager->backend.get_window_rect == NULL)
        return;
    if (now_monotonic <= 0.0)
        now_monotonic = wm_monotonic_seconds();
    if (!force && now_monotonic - manager->display_geometry_last_refresh <
        manager->display_geometry_refresh_interval_sec)
        return;
    if (manager->backend.get_window_rect(manager->backend.context,
        manager->window_name, &rect) && rect.width > 0 && rect.height > 0)
    {
        manager->display_width = rect.width;
        manager->display_height = rect.height;
        manager->display_geometry_last_refresh = now_monotonic;
    }
}

bool window_manager_show_frame(WindowManager *manager, const void *frame)
{
    if (manager == NULL || manager->backend.show_frame == NULL)
        return false;
    if (!manager->backend.show_frame(manager->backend.context,
        manager->window_name, frame))
    {
        wm_set_error(manager, "Failed to present frame.");
        return false;
    }
    return true;
}

bool window_manager_prepare_frame(WindowManager *manager,
    const WmFrame *source, WmFrame *prepared)
{
    int target_w, target_h, scaled_w, scaled_h;
    double scale;
    size_t canvas_bytes, resized_bytes, row_bytes;
    WmFrame resize_source, resize_destination;
    double start;
    if (manager == NULL || !wm_frame_valid(source) || prepared == NULL ||
        source->channels != 3)
    {
        if (manager != NULL)
            wm_set_error(manager,
                "Frame preparation requires a valid three-channel frame.");
        return false;
    }
    target_w = manager->display_width > 0 ? manager->display_width : 1;
    target_h = manager->display_height > 0 ? manager->display_height : 1;
    if (source->width == target_w && source->height == target_h)
    {
        *prepared = *source;
        manager->hud_perf_last_prep_resize_ms = 0.0;
        manager->hud_perf_last_prep_clear_ms = 0.0;
        manager->hud_perf_last_prep_copy_ms = 0.0;
        manager->hud_perf_last_prep_alloc_ms = 0.0;
        return true;
    }
    start = wm_monotonic_seconds();
    scale = wm_min((double)target_w / (double)source->width,
                   (double)target_h / (double)source->height);
    scaled_w = (int)wm_max(1.0,
        wm_round_even((double)source->width * scale));
    scaled_h = (int)wm_max(1.0,
        wm_round_even((double)source->height * scale));
    canvas_bytes = (size_t)target_w * (size_t)target_h * 3U;
    resized_bytes = (size_t)scaled_w * (size_t)scaled_h * 3U;
    if ((size_t)target_w > SIZE_MAX / (size_t)target_h / 3U ||
        (size_t)scaled_w > SIZE_MAX / (size_t)scaled_h / 3U)
    {
        wm_set_error(manager, "Frame dimensions exceed native C capacity.");
        return false;
    }
    manager->hud_perf_last_prep_alloc_ms = 0.0;
    if (manager->prepare_frame_canvas_capacity != canvas_bytes ||
        manager->prepare_frame_resized_capacity != resized_bytes ||
        manager->prepare_frame_canvas == NULL ||
        manager->prepare_frame_resized == NULL)
    {
        unsigned char *canvas = (unsigned char *)malloc(canvas_bytes);
        unsigned char *resized = (unsigned char *)malloc(resized_bytes);
        if (canvas == NULL || resized == NULL)
        {
            free(canvas);
            free(resized);
            wm_set_error(manager, "Failed to allocate prepared frame buffers.");
            return false;
        }
        free(manager->prepare_frame_canvas);
        free(manager->prepare_frame_resized);
        manager->prepare_frame_canvas = canvas;
        manager->prepare_frame_resized = resized;
        manager->prepare_frame_canvas_capacity = canvas_bytes;
        manager->prepare_frame_resized_capacity = resized_bytes;
        manager->hud_perf_last_prep_alloc_ms =
            (wm_monotonic_seconds() - start) * 1000.0;
    }
    resize_source = *source;
    resize_destination = (WmFrame){manager->prepare_frame_resized,
        scaled_w, scaled_h, 3, (size_t)scaled_w * 3U};
    start = wm_monotonic_seconds();
    if (manager->backend.resize_linear == NULL ||
        !manager->backend.resize_linear(manager->backend.context,
            &resize_source, &resize_destination))
    {
        wm_set_error(manager, "Linear frame resize callback failed.");
        return false;
    }
    manager->hud_perf_last_prep_resize_ms =
        (wm_monotonic_seconds() - start) * 1000.0;
    start = wm_monotonic_seconds();
    memset(manager->prepare_frame_canvas, 0, canvas_bytes);
    manager->hud_perf_last_prep_clear_ms =
        (wm_monotonic_seconds() - start) * 1000.0;
    {
        int offset_x = (target_w - scaled_w) / 2;
        int offset_y = (target_h - scaled_h) / 2;
        row_bytes = (size_t)scaled_w * 3U;
        start = wm_monotonic_seconds();
        for (int y = 0; y < scaled_h; ++y)
        {
            memcpy(manager->prepare_frame_canvas +
                ((size_t)(offset_y + y) * (size_t)target_w +
                 (size_t)offset_x) * 3U,
                manager->prepare_frame_resized + (size_t)y * row_bytes,
                row_bytes);
        }
        manager->hud_perf_last_prep_copy_ms =
            (wm_monotonic_seconds() - start) * 1000.0;
        manager->prepare_frame_source_size =
            (WmSize){source->width, source->height};
        manager->prepare_frame_target_size = (WmSize){target_w, target_h};
        manager->prepare_frame_scaled_size = (WmSize){scaled_w, scaled_h};
        manager->prepare_frame_offset = (WmPoint){offset_x, offset_y};
        *prepared = (WmFrame){manager->prepare_frame_canvas,
            target_w, target_h, 3, (size_t)target_w * 3U};
    }
    return true;
}

bool window_manager_show_frame_data(WindowManager *manager,
                                    const WmFrame *frame)
{
    if (manager == NULL || !wm_frame_valid(frame) ||
        manager->backend.show_frame == NULL)
        return false;
    if (!manager->backend.show_frame(manager->backend.context,
        manager->window_name, frame))
    {
        wm_set_error(manager, "Failed to present frame.");
        return false;
    }
    return true;
}

void window_manager_destroy_window(WindowManager *manager)
{
    if (manager == NULL)
        return;
    if (manager->backend.destroy_windows != NULL)
        manager->backend.destroy_windows(manager->backend.context);
}

void window_manager_dispose(WindowManager *manager)
{
    if (manager == NULL)
        return;
    window_manager_destroy_window(manager);
    free(manager->pan_slip_history);
    free(manager->tilt_slip_history);
    free(manager->prepare_frame_canvas);
    free(manager->prepare_frame_resized);
    manager->pan_slip_history = NULL;
    manager->tilt_slip_history = NULL;
    manager->prepare_frame_canvas = NULL;
    manager->prepare_frame_resized = NULL;
    manager->prepare_frame_canvas_capacity = 0U;
    manager->prepare_frame_resized_capacity = 0U;
    manager->pan_slip_count = 0U;
    manager->tilt_slip_count = 0U;
}

const char *window_manager_last_error(const WindowManager *manager)
{
    return manager != NULL ? manager->error : "null window manager";
}

static WmBgr wm_rgb_to_bgr(WmRgba color)
{
    WmBgr result = {color.blue, color.green, color.red};
    return result;
}

static bool wm_frame_valid(const WmFrame *frame)
{
    if (frame == NULL || frame->data == NULL || frame->width <= 0 ||
        frame->height <= 0 || frame->channels < 3)
        return false;
    return frame->stride >= (size_t)frame->width * (size_t)frame->channels;
}

int window_manager_scale_x(int width, double value)
{
    return (int)wm_round_even(value * (double)width / 1792.0);
}

int window_manager_scale_y(int height, double value)
{
    return (int)wm_round_even(value * (double)height / 1024.0);
}

double window_manager_percentile(const double *values, size_t count,
                                 double percentile)
{
    double *ordered;
    double rank, fraction, result;
    size_t lower, upper;
    if (values == NULL || count == 0U)
        return 0.0;
    ordered = (double *)malloc(count * sizeof(*ordered));
    if (ordered == NULL)
        return NAN;
    memcpy(ordered, values, count * sizeof(*ordered));
    for (size_t i = 1U; i < count; ++i)
    {
        double current = ordered[i];
        size_t j = i;
        while (j > 0U && ordered[j - 1U] > current)
        {
            ordered[j] = ordered[j - 1U];
            --j;
        }
        ordered[j] = current;
    }
    if (count == 1U)
    {
        result = ordered[0];
        free(ordered);
        return result;
    }
    rank = (double)(count - 1U) *
        wm_clamp(percentile, 0.0, 100.0) / 100.0;
    lower = (size_t)floor(rank);
    upper = (size_t)ceil(rank);
    if (lower == upper)
        result = ordered[lower];
    else
    {
        fraction = rank - (double)lower;
        result = ordered[lower] * (1.0 - fraction) +
                 ordered[upper] * fraction;
    }
    free(ordered);
    return result;
}

bool window_manager_get_hud_perf_ms(const WindowManager *manager,
    double *static_ms, double *dynamic_ms)
{
    if (manager == NULL || static_ms == NULL || dynamic_ms == NULL)
        return false;
    *static_ms = manager->hud_perf_last_static_ms;
    *dynamic_ms = manager->hud_perf_last_dynamic_ms;
    return true;
}

bool window_manager_floats_differ(double lhs, double rhs, double tolerance)
{
    return fabs(lhs - rhs) > tolerance;
}

void window_manager_set_tracker_angles(WindowManager *manager,
    bool has_overlay_pan, double overlay_pan, bool has_overlay_tilt,
    double overlay_tilt, bool has_publish_pan, double publish_pan,
    bool has_publish_tilt, double publish_tilt)
{
    if (manager == NULL)
        return;
    manager->has_tracker_pan_overlay = has_overlay_pan;
    manager->tracker_pan_overlay_deg = overlay_pan;
    manager->has_tracker_tilt_overlay = has_overlay_tilt;
    manager->tracker_tilt_overlay_deg = overlay_tilt;
    manager->has_tracker_pan_publish = has_publish_pan;
    manager->tracker_pan_publish_deg = publish_pan;
    manager->has_tracker_tilt_publish = has_publish_tilt;
    manager->tracker_tilt_publish_deg = publish_tilt;
}

bool window_manager_get_tracker_motion_deg(const WindowManager *manager,
    bool *has_pan, double *pan, bool *has_tilt, double *tilt)
{
    if (manager == NULL || has_pan == NULL || pan == NULL ||
        has_tilt == NULL || tilt == NULL)
        return false;
    *has_pan = manager->has_tracker_pan_overlay;
    *pan = manager->tracker_pan_overlay_deg;
    *has_tilt = manager->has_tracker_tilt_overlay;
    *tilt = manager->tracker_tilt_overlay_deg;
    return true;
}

bool window_manager_get_tracker_publish_deg(const WindowManager *manager,
    bool *has_pan, double *pan, bool *has_tilt, double *tilt)
{
    if (manager == NULL || has_pan == NULL || pan == NULL ||
        has_tilt == NULL || tilt == NULL)
        return false;
    *has_pan = manager->has_tracker_pan_publish;
    *pan = manager->tracker_pan_publish_deg;
    *has_tilt = manager->has_tracker_tilt_publish;
    *tilt = manager->tracker_tilt_publish_deg;
    return true;
}

const char *window_manager_resolve_tracker_camera_key(int track_cam_id)
{
    if (track_cam_id == 1)
        return "thermal";
    if (track_cam_id == 2)
        return "low_light";
    if (track_cam_id == 3)
        return "day";
    return "unknown";
}

int window_manager_camera_key_to_display_id(const char *camera_key)
{
    if (camera_key == NULL)
        return 0;
    if (strcmp(camera_key, "thermal") == 0)
        return 1;
    if (strcmp(camera_key, "low_light") == 0)
        return 2;
    if (strcmp(camera_key, "day") == 0)
        return 3;
    return 0;
}

static void wm_snapshot_reticle(const WmTrackerSnapshot *snapshot,
    const char *camera_key, int *x, int *y)
{
    if (strcmp(camera_key, "thermal") == 0)
    {
        *x = snapshot->thermal_ret_x;
        *y = snapshot->thermal_ret_y;
    }
    else if (strcmp(camera_key, "day") == 0)
    {
        *x = snapshot->day_ret_x;
        *y = snapshot->day_ret_y;
    }
    else if (strcmp(camera_key, "low_light") == 0)
    {
        *x = snapshot->low_light_ret_x;
        *y = snapshot->low_light_ret_y;
    }
    else
    {
        *x = snapshot->day_ret_x != 0 ? snapshot->day_ret_x :
            (snapshot->low_light_ret_x != 0 ? snapshot->low_light_ret_x :
             snapshot->thermal_ret_x);
        *y = snapshot->day_ret_y != 0 ? snapshot->day_ret_y :
            (snapshot->low_light_ret_y != 0 ? snapshot->low_light_ret_y :
             snapshot->thermal_ret_y);
    }
}

bool window_manager_get_tracker_center(const WmTrackerSnapshot *snapshot,
    const char *camera_key, WmPoint *center)
{
    int fallback_x, fallback_y;
    const char *key;
    if (snapshot == NULL || center == NULL)
        return false;
    key = camera_key != NULL && camera_key[0] != '\0'
        ? camera_key : window_manager_resolve_tracker_camera_key(
            snapshot->track_cam_id);
    wm_snapshot_reticle(snapshot, key, &fallback_x, &fallback_y);
    center->x = snapshot->tracker_ret_x > 0
        ? snapshot->tracker_ret_x : fallback_x;
    center->y = snapshot->tracker_ret_y > 0
        ? snapshot->tracker_ret_y : fallback_y;
    return true;
}

bool window_manager_get_reticle_center(const WmTrackerSnapshot *snapshot,
    const char *camera_key, WmPoint *center)
{
    const char *key;
    if (snapshot == NULL || center == NULL)
        return false;
    key = camera_key != NULL && camera_key[0] != '\0'
        ? camera_key : window_manager_resolve_tracker_camera_key(
            snapshot->track_cam_id);
    wm_snapshot_reticle(snapshot, key, &center->x, &center->y);
    return true;
}

double window_manager_get_camera_fov_deg(const WmTrackerSnapshot *snapshot,
    const char *camera_key)
{
    const char *key;
    if (snapshot == NULL)
        return 0.0;
    key = camera_key != NULL && camera_key[0] != '\0'
        ? camera_key : window_manager_resolve_tracker_camera_key(
            snapshot->track_cam_id);
    if (strcmp(key, "thermal") == 0)
        return snapshot->thermal_fov_deg;
    if (strcmp(key, "day") == 0)
        return snapshot->day_fov_deg;
    if (strcmp(key, "low_light") == 0)
        return snapshot->low_light_fov_deg;
    return 0.0;
}

bool window_manager_draw_tracker_overlay(WindowManager *manager,
    WmFrame *frame, const WmTrackerSnapshot *snapshot,
    const char *camera_key, WmSize source_resolution,
    bool use_source_frame_mapping, bool has_source_canvas_resolution,
    WmSize source_canvas_resolution, bool drive_tracking_active,
    bool in_interception_zone)
{
    const char *resolved_key;
    WmPoint tracker_center, reticle, display_center;
    WmPointF mapped_center;
    WmRect content;
    WmSize remote_resolution;
    double scale_x, scale_y, source_x_offset = 0.0, source_y_offset = 0.0;
    double pan_offset_deg, tilt_offset_deg, publish_hfov;
    int display_reticle_x, display_reticle_y, box_width, box_height;
    int x1, y1, x2, y2, content_x2, content_y2;
    WmBgr box_color;
    char angle_text[96];
    int text_width, text_height, baseline;
    int text_x, text_y, label_x1, label_y1, label_x2, label_y2;
    const WmBgr white = {255U, 255U, 255U};
    const WmBgr black = {0U, 0U, 0U};
    const WmBgr outline = {18U, 18U, 18U};

    if (manager == NULL || !wm_frame_valid(frame) || snapshot == NULL)
        return false;
    resolved_key = camera_key != NULL && camera_key[0] != '\0'
        ? camera_key
        : window_manager_resolve_tracker_camera_key(snapshot->track_cam_id);
    if (!window_manager_get_tracker_center(snapshot, resolved_key,
        &tracker_center))
        return false;
    if (use_source_frame_mapping && snapshot->tracker_ret_x > 0 &&
        snapshot->tracker_ret_y > 0 && snapshot->tracker_bb_w > 0 &&
        snapshot->tracker_bb_h > 0)
        tracker_center = (WmPoint){snapshot->tracker_ret_x,
                                   snapshot->tracker_ret_y};
    if (!snapshot->active && !(tracker_center.x > 0 &&
        tracker_center.y > 0 && snapshot->tracker_bb_w > 0 &&
        snapshot->tracker_bb_h > 0))
    {
        manager->has_tracker_pan_overlay = false;
        manager->has_tracker_tilt_overlay = false;
        manager->has_tracker_pan_publish = false;
        manager->has_tracker_tilt_publish = false;
        return true;
    }
    if (tracker_center.x <= 0 || tracker_center.y <= 0 ||
        snapshot->tracker_bb_w <= 0 || snapshot->tracker_bb_h <= 0)
        return true;
    if (!window_manager_get_content_rect(manager, source_resolution, &content) ||
        content.width <= 0 || content.height <= 0 ||
        !window_manager_get_reticle_center(snapshot, resolved_key, &reticle))
        return false;
    window_manager_get_remote_frame_size(reticle.x, reticle.y,
        source_resolution, &remote_resolution);

    if (use_source_frame_mapping)
    {
        int canvas_width = has_source_canvas_resolution &&
            source_canvas_resolution.width > 1
            ? source_canvas_resolution.width
            : (source_resolution.width > 1 ? source_resolution.width : 1);
        int canvas_height = has_source_canvas_resolution &&
            source_canvas_resolution.height > 1
            ? source_canvas_resolution.height
            : (source_resolution.height > 1 ? source_resolution.height : 1);
        source_x_offset = fmax(0.0,
            ((double)canvas_width - remote_resolution.width) / 2.0);
        source_y_offset = fmax(0.0,
            ((double)canvas_height - remote_resolution.height) / 2.0);
        scale_x = (double)content.width / (double)canvas_width;
        scale_y = (double)content.height / (double)canvas_height;
        display_reticle_x = content.x + (int)nearbyint(
            (source_x_offset + (double)reticle.x) * scale_x);
        display_reticle_y = content.y + (int)nearbyint(
            (source_y_offset + (double)reticle.y) * scale_y);
        mapped_center.x = (double)content.x + nearbyint(
            (source_x_offset + (double)tracker_center.x) * scale_x);
        mapped_center.y = (double)content.y + nearbyint(
            (source_y_offset + (double)tracker_center.y) * scale_y);
        box_width = (int)nearbyint((double)snapshot->tracker_bb_w * scale_x);
        box_height = (int)nearbyint((double)snapshot->tracker_bb_h * scale_y);
    }
    else
    {
        scale_x = (double)content.width /
            (double)(remote_resolution.width > 1 ? remote_resolution.width : 1);
        scale_y = (double)content.height /
            (double)(remote_resolution.height > 1 ? remote_resolution.height : 1);
        display_reticle_x = content.x + (int)nearbyint(reticle.x * scale_x);
        display_reticle_y = content.y + (int)nearbyint(reticle.y * scale_y);
        mapped_center.x = (double)content.x +
            nearbyint(tracker_center.x * scale_x);
        mapped_center.y = (double)content.y +
            nearbyint(tracker_center.y * scale_y);
        box_width = (int)nearbyint(snapshot->tracker_bb_w * scale_x);
        box_height = (int)nearbyint(snapshot->tracker_bb_h * scale_y);
    }
    if (box_width <= 0 || box_height <= 0)
        return true;
    display_center.x = (int)nearbyint(mapped_center.x);
    display_center.y = (int)nearbyint(mapped_center.y);
    content_x2 = content.x + content.width - 1;
    content_y2 = content.y + content.height - 1;
    if (display_center.x < content.x)
        display_center.x = content.x;
    if (display_center.x > content_x2)
        display_center.x = content_x2;
    if (display_center.y < content.y)
        display_center.y = content.y;
    if (display_center.y > content_y2)
        display_center.y = content_y2;
    x1 = display_center.x - box_width / 2;
    y1 = display_center.y - box_height / 2;
    x2 = display_center.x + box_width / 2;
    y2 = display_center.y + box_height / 2;
    if (x1 < content.x)
        x1 = content.x;
    if (y1 < content.y)
        y1 = content.y;
    if (x2 > content_x2)
        x2 = content_x2;
    if (y2 > content_y2)
        y2 = content_y2;

    publish_hfov = window_manager_get_camera_fov_deg(snapshot, resolved_key);
    window_manager_compute_tracker_angles(tracker_center.x, tracker_center.y,
        reticle.x, reticle.y, remote_resolution.width,
        remote_resolution.height,
        publish_hfov > 0.0 ? publish_hfov : manager->fov_h,
        &pan_offset_deg, &tilt_offset_deg);
    manager->has_tracker_pan_overlay = true;
    manager->has_tracker_tilt_overlay = true;
    manager->tracker_pan_overlay_deg = pan_offset_deg;
    manager->tracker_tilt_overlay_deg = tilt_offset_deg;
    if (!window_manager_update_tracker_publish_measurement(manager,
        (double)tracker_center.x, (double)tracker_center.y,
        (double)reticle.x, (double)reticle.y, remote_resolution.width,
        remote_resolution.height, publish_hfov, resolved_key,
        snapshot->track_cam_id))
        return false;

    box_color = in_interception_zone ? (WmBgr){0U, 0U, 255U} :
        (drive_tracking_active ? (WmBgr){0U, 255U, 0U} :
                                 (WmBgr){255U, 0U, 0U});
    if (manager->backend.draw_line == NULL ||
        manager->backend.draw_rectangle == NULL ||
        manager->backend.draw_cv_text == NULL ||
        manager->backend.measure_cv_text == NULL)
    {
        wm_set_error(manager,
            "Tracker overlay requires line, rectangle, and CV text callbacks.");
        return false;
    }
    {
        const int diagonal = 8;
        if (!manager->backend.draw_line(manager->backend.context, frame,
            (WmPoint){display_reticle_x - diagonal,
                      display_reticle_y - diagonal},
            (WmPoint){display_reticle_x + diagonal,
                      display_reticle_y + diagonal}, box_color, 3, true) ||
            !manager->backend.draw_line(manager->backend.context, frame,
            (WmPoint){display_reticle_x - diagonal,
                      display_reticle_y + diagonal},
            (WmPoint){display_reticle_x + diagonal,
                      display_reticle_y - diagonal}, box_color, 3, true) ||
            !manager->backend.draw_rectangle(manager->backend.context, frame,
                (WmPoint){x1, y1}, (WmPoint){x2, y2}, box_color, 4,
                false, true, 1.0))
            return false;
    }
    (void)snprintf(angle_text, sizeof(angle_text), "P %+.2f  T %+.2f",
                   pan_offset_deg, tilt_offset_deg);
    if (!manager->backend.measure_cv_text(manager->backend.context,
        angle_text, 0.65, 2, &text_width, &text_height, &baseline))
        return false;
    text_x = (int)fmax((double)content.x + 4.0,
        fmin((double)x1, (double)content_x2 - text_width - 8.0));
    text_y = y1 - 10;
    if (text_y - text_height < content.y)
        text_y = (int)fmin((double)content_y2 - 6.0,
            (double)y2 + text_height + baseline + 10.0);
    label_x1 = text_x - 4 < content.x ? content.x : text_x - 4;
    label_y1 = text_y - text_height - 4 < content.y
        ? content.y : text_y - text_height - 4;
    label_x2 = text_x + text_width + 4 > content_x2
        ? content_x2 : text_x + text_width + 4;
    label_y2 = text_y + baseline + 4 > content_y2
        ? content_y2 : text_y + baseline + 4;
    if (!manager->backend.draw_rectangle(manager->backend.context, frame,
        (WmPoint){label_x1, label_y1}, (WmPoint){label_x2, label_y2},
        black, -1, true, false, 1.0) ||
        !manager->backend.draw_cv_text(manager->backend.context, frame,
        angle_text, (WmPoint){text_x, text_y}, white, 0.65, 2,
        manager->hud_text_outline_enabled, outline) ||
        !manager->backend.draw_line(manager->backend.context, frame,
        (WmPoint){display_center.x - 16, display_center.y},
        (WmPoint){display_center.x + 16, display_center.y},
        box_color, 4, true) ||
        !manager->backend.draw_line(manager->backend.context, frame,
        (WmPoint){display_center.x, display_center.y - 16},
        (WmPoint){display_center.x, display_center.y + 16},
        box_color, 4, true))
        return false;
    return true;
}

bool window_manager_scale_point_to_rect(int x, int y,
    WmSize source_resolution, WmRect content_rect, WmPoint *point)
{
    int clamped_x, clamped_y;
    if (point == NULL)
        return false;
    clamped_x = x < 0 ? 0 :
        (x >= source_resolution.width ? source_resolution.width - 1 : x);
    clamped_y = y < 0 ? 0 :
        (y >= source_resolution.height ? source_resolution.height - 1 : y);
    if (source_resolution.width <= 0 || source_resolution.height <= 0)
        return false;
    point->x = content_rect.x + (int)wm_round_even(
        (double)clamped_x /
        wm_denominator((double)source_resolution.width - 1.0) *
        wm_max(0.0, (double)content_rect.width - 1.0));
    point->y = content_rect.y + (int)wm_round_even(
        (double)clamped_y /
        wm_denominator((double)source_resolution.height - 1.0) *
        wm_max(0.0, (double)content_rect.height - 1.0));
    return true;
}

static void wm_history_append(double *history, size_t *count,
                              size_t max_count, double value)
{
    if (history == NULL || count == NULL || max_count == 0U)
        return;
    if (*count < max_count)
        history[(*count)++] = value;
    else
    {
        if (max_count > 1U)
            memmove(history, history + 1U,
                    (max_count - 1U) * sizeof(*history));
        history[max_count - 1U] = value;
        *count = max_count;
    }
}

void window_manager_record_tracker_slip(WindowManager *manager,
    double pan_slip, double tilt_slip)
{
    if (manager == NULL)
        return;
    wm_history_append(manager->pan_slip_history,
        &manager->pan_slip_count, (size_t)manager->slip_window_size,
        pan_slip);
    wm_history_append(manager->tilt_slip_history,
        &manager->tilt_slip_count, (size_t)manager->slip_window_size,
        tilt_slip);
}

static double wm_history_mean(const double *history, size_t count)
{
    double sum = 0.0;
    if (count == 0U)
        return 0.0;
    for (size_t i = 0; i < count; ++i)
        sum += history[i];
    return sum / (double)count;
}

bool window_manager_get_tracker_slip_display(const WindowManager *manager,
                                             char *output, size_t capacity)
{
    int written;
    if (manager == NULL || output == NULL || capacity == 0U)
        return false;
    if (manager->pan_slip_count == 0U || manager->tilt_slip_count == 0U)
        written = snprintf(output, capacity, "--/--");
    else
        written = snprintf(output, capacity, "%+0.1f/%+0.1f\xC2\xB0",
            wm_history_mean(manager->pan_slip_history,
                            manager->pan_slip_count),
            wm_history_mean(manager->tilt_slip_history,
                            manager->tilt_slip_count));
    return written >= 0 && (size_t)written < capacity;
}

bool window_manager_draw_triangle_marker(WindowManager *manager,
    WmFrame *frame, WmPoint apex, const char *direction, int width,
    int height, WmRgba color, double alpha)
{
    WmPoint points[3];
    if (manager == NULL || !wm_frame_valid(frame) ||
        manager->backend.fill_convex_polygon == NULL)
        return false;
    if (direction != NULL && strcmp(direction, "down") == 0)
    {
        points[0] = apex;
        points[1] = (WmPoint){apex.x - width / 2, apex.y - height};
        points[2] = (WmPoint){apex.x + width / 2, apex.y - height};
    }
    else if (direction != NULL && strcmp(direction, "up") == 0)
    {
        points[0] = apex;
        points[1] = (WmPoint){apex.x - width / 2, apex.y + height};
        points[2] = (WmPoint){apex.x + width / 2, apex.y + height};
    }
    else if (direction != NULL && strcmp(direction, "left") == 0)
    {
        points[0] = apex;
        points[1] = (WmPoint){apex.x + width, apex.y - height / 2};
        points[2] = (WmPoint){apex.x + width, apex.y + height / 2};
    }
    else
    {
        points[0] = apex;
        points[1] = (WmPoint){apex.x - width, apex.y - height / 2};
        points[2] = (WmPoint){apex.x - width, apex.y + height / 2};
    }
    return manager->backend.fill_convex_polygon(manager->backend.context,
        frame, points, 3U, wm_rgb_to_bgr(color), true, alpha);
}

bool window_manager_draw_panel_rect(WindowManager *manager, WmFrame *frame,
    WmRect rect, double fill_alpha)
{
    if (manager == NULL || !wm_frame_valid(frame))
        return false;
    if (fill_alpha <= 0.0)
        return true;
    if (manager->backend.draw_rectangle == NULL)
        return false;
    return manager->backend.draw_rectangle(manager->backend.context, frame,
        (WmPoint){rect.x, rect.y},
        (WmPoint){rect.x + rect.width, rect.y + rect.height},
        wm_rgb_to_bgr(manager->panel_fill), -1, true, false, fill_alpha);
}

bool window_manager_draw_panel_divider(WindowManager *manager,
    WmFrame *frame, WmPoint start, WmPoint end, double alpha)
{
    WmRgba color;
    if (manager == NULL || !wm_frame_valid(frame) ||
        manager->backend.draw_line == NULL)
        return false;
    color.red = (unsigned char)wm_clamp(
        wm_round_even((double)manager->divider.red * alpha), 0.0, 255.0);
    color.green = (unsigned char)wm_clamp(
        wm_round_even((double)manager->divider.green * alpha), 0.0, 255.0);
    color.blue = (unsigned char)wm_clamp(
        wm_round_even((double)manager->divider.blue * alpha), 0.0, 255.0);
    color.alpha = manager->divider.alpha;
    return manager->backend.draw_line(manager->backend.context, frame,
        start, end, wm_rgb_to_bgr(color), 1, true);
}

bool window_manager_draw_value_box(WindowManager *manager, WmFrame *frame,
    const char *text, WmPoint center, int font_size, int padding_x,
    int padding_y, const char *font_role, WmRgba text_color, WmRect *bounds)
{
    int text_width, text_height;
    int box_width, box_height;
    int x1, y1, x2, y2;
    WmRgba border = manager != NULL ? manager->box_stroke : (WmRgba){0};
    if (manager == NULL || !wm_frame_valid(frame) || text == NULL ||
        font_role == NULL || bounds == NULL ||
        manager->backend.measure_text == NULL ||
        manager->backend.draw_rectangle == NULL ||
        manager->backend.draw_text == NULL)
        return false;
    if (!manager->backend.measure_text(manager->backend.context, text,
        font_role, font_size, &text_width, &text_height))
        return false;
    box_width = text_width + padding_x * 2;
    box_height = text_height + padding_y * 2;
    x1 = (int)wm_round_even((double)center.x - (double)box_width / 2.0);
    y1 = (int)wm_round_even((double)center.y - (double)box_height / 2.0);
    x2 = x1 + box_width;
    y2 = y1 + box_height;
    if (!manager->backend.draw_rectangle(manager->backend.context, frame,
        (WmPoint){x1, y1}, (WmPoint){x2, y2},
        wm_rgb_to_bgr(manager->box_fill), -1, true, false,
        (double)manager->box_fill.alpha / 255.0))
        return false;
    border.alpha = 220U;
    if (!manager->backend.draw_rectangle(manager->backend.context, frame,
        (WmPoint){x1, y1}, (WmPoint){x2, y2}, wm_rgb_to_bgr(border), 1,
        false, true, 1.0))
        return false;
    if (!manager->backend.draw_text(manager->backend.context, frame, text,
        center, "mm", font_role, font_size, text_color, 1.0))
        return false;
    *bounds = (WmRect){x1, y1, box_width, box_height};
    return true;
}

bool window_manager_draw_panel_label_value(WindowManager *manager,
    WmFrame *frame, const char *label, const char *value, int x, int y,
    int label_size, int value_size, bool has_value_color,
    WmRgba value_color, int gap, int *next_y)
{
    int label_width, label_height, value_width, value_height;
    WmRgba label_color;
    (void)label_width;
    (void)value_width;
    if (manager == NULL || !wm_frame_valid(frame) || label == NULL ||
        value == NULL || next_y == NULL ||
        manager->backend.measure_text == NULL ||
        manager->backend.draw_text == NULL)
        return false;
    if (!manager->backend.measure_text(manager->backend.context, label,
        "label", label_size, &label_width, &label_height) ||
        !manager->backend.measure_text(manager->backend.context, value,
        "numeric", value_size, &value_width, &value_height))
        return false;
    label_color = manager->text_secondary;
    if (!manager->backend.draw_text(manager->backend.context, frame, label,
        (WmPoint){x, y}, "lt", "label", label_size, label_color, 0.95))
        return false;
    if (!manager->backend.draw_text(manager->backend.context, frame, value,
        (WmPoint){x, y + label_height + gap}, "lt", "numeric", value_size,
        has_value_color ? value_color : manager->text_primary, 0.98))
        return false;
    *next_y = y + label_height + gap + value_height;
    return true;
}

bool window_manager_draw_status_pill(WindowManager *manager, WmFrame *frame,
    const char *text, int x, int y, WmRgba dot_color)
{
    int font_size, text_width, text_height;
    int pad_x, pad_y, dot_radius, pill_width, pill_height;
    WmRgba border;
    if (manager == NULL || !wm_frame_valid(frame) || text == NULL ||
        manager->backend.measure_text == NULL ||
        manager->backend.draw_rectangle == NULL ||
        manager->backend.draw_circle == NULL ||
        manager->backend.draw_text == NULL)
        return false;
    font_size = 16;
    {
        int scaled = window_manager_scale_y(frame->height, 16.0);
        if (scaled > font_size)
            font_size = scaled;
    }
    if (!manager->backend.measure_text(manager->backend.context, text,
        "label", font_size, &text_width, &text_height))
        return false;
    pad_x = window_manager_scale_x(frame->width, 12.0);
    if (pad_x < 10)
        pad_x = 10;
    pad_y = window_manager_scale_y(frame->height, 6.0);
    if (pad_y < 6)
        pad_y = 6;
    dot_radius = window_manager_scale_y(frame->height, 5.0);
    if (dot_radius < 4)
        dot_radius = 4;
    pill_width = text_width + pad_x * 2 + dot_radius * 2 +
                 (dot_radius * 2 > 8 ? dot_radius * 2 : 8);
    pill_height = text_height + pad_y * 2;
    border.red = (unsigned char)wm_round_even(
        (double)manager->panel_border.red * 0.45);
    border.green = (unsigned char)wm_round_even(
        (double)manager->panel_border.green * 0.45);
    border.blue = (unsigned char)wm_round_even(
        (double)manager->panel_border.blue * 0.45);
    border.alpha = manager->panel_border.alpha;
    if (!manager->backend.draw_rectangle(manager->backend.context, frame,
        (WmPoint){x, y}, (WmPoint){x + pill_width, y + pill_height},
        wm_rgb_to_bgr(border), 1, false, true, 1.0) ||
        !manager->backend.draw_text(manager->backend.context, frame, text,
        (WmPoint){x + pad_x, y + pad_y}, "lt", "label", font_size,
        manager->text_primary, 0.98))
        return false;
    return manager->backend.draw_circle(manager->backend.context, frame,
        (WmPoint){x + pill_width - pad_x - dot_radius,
                  y + pill_height / 2},
        dot_radius, wm_rgb_to_bgr(dot_color), -1, true);
}

bool window_manager_article_status_style(const WindowManager *manager,
    const char *status_text, char *status, size_t status_capacity,
    WmRgba *color, bool *blink)
{
    char normalized[WM_MODE_CAPACITY];
    if (manager == NULL || status == NULL || status_capacity == 0U ||
        color == NULL || blink == NULL)
        return false;
    if (!wm_normalize_label(normalized, sizeof(normalized),
        status_text != NULL ? status_text : "NONE"))
        return false;
    *blink = false;
    if (strcmp(normalized, "AVL") == 0)
    {
        if (!wm_copy_string(status, status_capacity, "AVL"))
            return false;
        *color = manager->warning;
    }
    else if (strcmp(normalized, "ACTIVE") == 0)
    {
        if (!wm_copy_string(status, status_capacity, "ACTIVE"))
            return false;
        *color = manager->health;
    }
    else if (strcmp(normalized, "MISFIRE") == 0)
    {
        if (!wm_copy_string(status, status_capacity, "MISFIRE"))
            return false;
        *color = (WmRgba){255U, 72U, 72U, 255U};
        *blink = true;
    }
    else
    {
        if (!wm_copy_string(status, status_capacity, "NONE"))
            return false;
        *color = manager->text_secondary;
    }
    return true;
}

WmRgba window_manager_ulm_state_fill(const char *status_text,
                                    bool misfire_visible)
{
    char normalized[WM_MODE_CAPACITY];
    if (!wm_normalize_label(normalized, sizeof(normalized),
        status_text != NULL ? status_text : "NONE"))
        return (WmRgba){255U, 255U, 255U, 255U};
    if (strcmp(normalized, "AVL") == 0)
        return (WmRgba){255U, 140U, 0U, 255U};
    if (strcmp(normalized, "ACTIVE") == 0)
        return (WmRgba){95U, 235U, 95U, 255U};
    if (strcmp(normalized, "MISFIRE") == 0 && misfire_visible)
        return (WmRgba){255U, 48U, 48U, 255U};
    return (WmRgba){255U, 255U, 255U, 255U};
}

bool window_manager_ulm_tier_article_labels(const char *tier_key,
    char *left, size_t left_capacity, char *right, size_t right_capacity)
{
    const char *left_value = "";
    const char *right_value = "";
    if (tier_key != NULL)
    {
        if (strcmp(tier_key, "First_Left") == 0)
        {
            left_value = "M1.4";
            right_value = "M1.2";
        }
        else if (strcmp(tier_key, "First_Right") == 0)
        {
            left_value = "M1.1";
            right_value = "M1.3";
        }
        else if (strcmp(tier_key, "Second_Left") == 0)
        {
            left_value = "M2.4";
            right_value = "M2.2";
        }
        else if (strcmp(tier_key, "Second_Right") == 0)
        {
            left_value = "M2.1";
            right_value = "M2.3";
        }
    }
    return wm_copy_string(left, left_capacity, left_value) &&
        wm_copy_string(right, right_capacity, right_value);
}

const char *window_manager_ulm_tier_bcu_group(const char *tier_key)
{
    if (tier_key == NULL)
        return "";
    if (strcmp(tier_key, "First_Left") == 0)
        return "BTM_LFT";
    if (strcmp(tier_key, "First_Right") == 0)
        return "BTM_RGHT";
    if (strcmp(tier_key, "Second_Left") == 0)
        return "TOP_LFT";
    if (strcmp(tier_key, "Second_Right") == 0)
        return "TOP_RGHT";
    return "";
}

bool window_manager_build_tracking_box_helper_lines(
    const WindowManager *manager, WmSize frame_size,
    bool has_source_resolution, WmSize source_resolution,
    double box_scale, WmPoint starts[8], WmPoint ends[8])
{
    int offset_x, offset_y, active_w, active_h;
    int box_w, box_h, center_x, center_y, x1, y1, x2, y2, corner_len;
    WmRect content;
    if (manager == NULL || starts == NULL || ends == NULL)
        return false;
    box_scale = wm_clamp(box_scale, 0.05, 1.0);
    if (has_source_resolution)
    {
        int src_w = source_resolution.width > 1
            ? source_resolution.width : 1;
        int src_h = source_resolution.height > 1
            ? source_resolution.height : 1;
        if (!window_manager_get_content_rect(manager,
            (WmSize){src_w, src_h}, &content))
            return false;
        offset_x = content.x;
        offset_y = content.y;
        active_w = content.width;
        active_h = content.height;
        box_w = (int)wm_max(2.0, wm_round_even((double)src_w *
            box_scale * ((double)active_w / (double)src_w)));
        box_h = (int)wm_max(2.0, wm_round_even((double)src_h *
            box_scale * ((double)active_h / (double)src_h)));
    }
    else
    {
        offset_x = 0;
        offset_y = 0;
        active_w = frame_size.width;
        active_h = frame_size.height;
        box_w = (int)wm_max(2.0,
            wm_round_even((double)active_w * box_scale));
        box_h = (int)wm_max(2.0,
            wm_round_even((double)active_h * box_scale));
    }
    if (active_w <= 0 || active_h <= 0)
        return false;
    center_x = offset_x + active_w / 2;
    center_y = offset_y + active_h / 2;
    x1 = (int)wm_round_even((double)center_x - (double)box_w / 2.0);
    y1 = (int)wm_round_even((double)center_y - (double)box_h / 2.0);
    x2 = x1 + box_w;
    y2 = y1 + box_h;
    corner_len = (int)wm_max(16.0, (double)(box_w < box_h
        ? box_w : box_h) / 10.0);
    starts[0] = (WmPoint){x1, y1};
    ends[0] = (WmPoint){x1 + corner_len, y1};
    starts[1] = (WmPoint){x1, y1};
    ends[1] = (WmPoint){x1, y1 + corner_len};
    starts[2] = (WmPoint){x2, y1};
    ends[2] = (WmPoint){x2 - corner_len, y1};
    starts[3] = (WmPoint){x2, y1};
    ends[3] = (WmPoint){x2, y1 + corner_len};
    starts[4] = (WmPoint){x1, y2};
    ends[4] = (WmPoint){x1 + corner_len, y2};
    starts[5] = (WmPoint){x1, y2};
    ends[5] = (WmPoint){x1, y2 - corner_len};
    starts[6] = (WmPoint){x2, y2};
    ends[6] = (WmPoint){x2 - corner_len, y2};
    starts[7] = (WmPoint){x2, y2};
    ends[7] = (WmPoint){x2, y2 - corner_len};
    return true;
}

bool window_manager_draw_tracking_box_helper(WindowManager *manager,
    WmFrame *frame, bool has_source_resolution, WmSize source_resolution,
    double box_scale)
{
    WmPoint starts[8], ends[8];
    if (manager == NULL || !wm_frame_valid(frame) ||
        manager->backend.draw_line == NULL ||
        !window_manager_build_tracking_box_helper_lines(manager,
            (WmSize){frame->width, frame->height}, has_source_resolution,
            source_resolution, box_scale, starts, ends))
        return false;
    for (size_t i = 0; i < 8U; ++i)
    {
        if (!manager->backend.draw_line(manager->backend.context, frame,
            starts[i], ends[i], wm_rgb_to_bgr(manager->line_major), 2, true))
            return false;
    }
    return true;
}

bool window_manager_draw_static_tracking_box_helper(WindowManager *manager,
    WmFrame *frame, bool has_source_resolution, WmSize source_resolution,
    double box_scale)
{
    WmSize source_key = {0, 0};
    long scale_key;
    if (manager == NULL || !wm_frame_valid(frame) ||
        manager->backend.draw_line == NULL)
        return false;
    if (has_source_resolution)
        source_key = source_resolution;
    scale_key = lround(box_scale * 10000.0);
    /* Python keys on (w, h, source, round(scale, 4)); the display size is
     * also keyed because the content rect depends on it. */
    if (!manager->tracking_box_helper_cache_valid ||
        manager->tracking_box_helper_cache_frame_size.width != frame->width ||
        manager->tracking_box_helper_cache_frame_size.height != frame->height ||
        manager->tracking_box_helper_cache_has_source != has_source_resolution ||
        manager->tracking_box_helper_cache_source.width != source_key.width ||
        manager->tracking_box_helper_cache_source.height != source_key.height ||
        manager->tracking_box_helper_cache_display_size.width !=
            manager->display_width ||
        manager->tracking_box_helper_cache_display_size.height !=
            manager->display_height ||
        manager->tracking_box_helper_cache_scale_key != scale_key)
    {
        manager->tracking_box_helper_cache_has_lines =
            window_manager_build_tracking_box_helper_lines(manager,
                (WmSize){frame->width, frame->height}, has_source_resolution,
                source_resolution, box_scale,
                manager->tracking_box_helper_cache_starts,
                manager->tracking_box_helper_cache_ends);
        manager->tracking_box_helper_cache_frame_size =
            (WmSize){frame->width, frame->height};
        manager->tracking_box_helper_cache_has_source = has_source_resolution;
        manager->tracking_box_helper_cache_source = source_key;
        manager->tracking_box_helper_cache_display_size =
            (WmSize){manager->display_width, manager->display_height};
        manager->tracking_box_helper_cache_scale_key = scale_key;
        manager->tracking_box_helper_cache_valid = true;
    }
    if (!manager->tracking_box_helper_cache_has_lines)
        return true;
    for (size_t i = 0; i < 8U; ++i)
    {
        if (!manager->backend.draw_line(manager->backend.context, frame,
            manager->tracking_box_helper_cache_starts[i],
            manager->tracking_box_helper_cache_ends[i],
            wm_rgb_to_bgr(manager->line_major), 2, true))
            return false;
    }
    return true;
}

/* cv2.ellipse(..., 1, LINE_AA) as a polyline, using OpenCV's angular step. */
static bool wm_draw_ellipse(WindowManager *manager, WmFrame *frame,
    WmPoint center, int radius_x, int radius_y, WmBgr color)
{
    int largest = radius_x > radius_y ? radius_x : radius_y;
    int delta = largest < 3 ? 90 : (largest < 10 ? 30 :
        (largest < 15 ? 18 : 5));
    WmPoint previous = {center.x + radius_x, center.y};
    for (int angle = delta; angle <= 360; angle += delta)
    {
        double angle_rad = (double)angle * (3.14159265358979323846 / 180.0);
        WmPoint next = {
            center.x + (int)lround((double)radius_x * cos(angle_rad)),
            center.y + (int)lround((double)radius_y * sin(angle_rad))
        };
        if (!manager->backend.draw_line(manager->backend.context, frame,
            previous, next, color, 1, true))
            return false;
        previous = next;
    }
    return true;
}

/* cv2.drawMarker with the default 8-connected line type. */
static bool wm_draw_marker(WindowManager *manager, WmFrame *frame,
    WmPoint center, WmBgr color, int marker_size, bool tilted, int thickness)
{
    int half = marker_size / 2;
    if (tilted)
        return manager->backend.draw_line(manager->backend.context, frame,
            (WmPoint){center.x - half, center.y - half},
            (WmPoint){center.x + half, center.y + half},
            color, thickness, false) &&
            manager->backend.draw_line(manager->backend.context, frame,
            (WmPoint){center.x + half, center.y - half},
            (WmPoint){center.x - half, center.y + half},
            color, thickness, false);
    return manager->backend.draw_line(manager->backend.context, frame,
        (WmPoint){center.x - half, center.y},
        (WmPoint){center.x + half, center.y}, color, thickness, false) &&
        manager->backend.draw_line(manager->backend.context, frame,
        (WmPoint){center.x, center.y - half},
        (WmPoint){center.x, center.y + half}, color, thickness, false);
}

bool window_manager_draw_spotlight_overlay(WindowManager *manager,
    WmFrame *frame, const WmTrackerSnapshot *tracker_snapshot,
    const char *camera_key, WmSize source_resolution,
    WmPointF camera_offset_mm, const WmSpotlightOffset *spotlight_offsets,
    size_t spotlight_count, double beamwidth_deg, double min_range_m,
    double max_range_m, bool has_source_canvas_resolution,
    WmSize source_canvas_resolution)
{
    const WmBgr near_color = {0U, 80U, 255U};
    const WmBgr far_color = {80U, 235U, 80U};
    WmRect content;
    double half_beam_rad, beam_radius_x, beam_radius_y;
    int radius_x, radius_y, font_size;
    (void)tracker_snapshot;
    (void)camera_key;
    (void)has_source_canvas_resolution;
    (void)source_canvas_resolution;
    if (manager == NULL || !wm_frame_valid(frame) ||
        (spotlight_count > 0U && spotlight_offsets == NULL))
        return false;
    if (spotlight_count == 0U)
        return true;
    if (!window_manager_get_content_rect(manager, source_resolution, &content))
        return false;
    if (content.width <= 1 || content.height <= 1)
        return true;
    if (manager->backend.draw_line == NULL ||
        manager->backend.draw_text == NULL)
    {
        wm_set_error(manager,
            "Spotlight overlay rendering requires line and text callbacks.");
        return false;
    }

    half_beam_rad = wm_max(0.05, beamwidth_deg / 2.0) *
        (3.14159265358979323846 / 180.0);
    beam_radius_x = wm_max(2.0, ((double)content.width / 2.0) *
        (tan(half_beam_rad) / wm_max(1e-6, tan(manager->fov_h *
            (3.14159265358979323846 / 180.0) / 2.0))));
    beam_radius_y = wm_max(2.0, ((double)content.height / 2.0) *
        (tan(half_beam_rad) / wm_max(1e-6, tan(manager->fov_v *
            (3.14159265358979323846 / 180.0) / 2.0))));
    radius_x = (int)wm_round_even(beam_radius_x);
    radius_y = (int)wm_round_even(beam_radius_y);
    font_size = window_manager_scale_y(frame->height, 14);
    if (font_size < 11)
        font_size = 11;

    for (size_t i = 0U; i < spotlight_count; ++i)
    {
        const WmSpotlightOffset *spotlight = &spotlight_offsets[i];
        double spot_x_mm, spot_y_mm;
        WmPointF near_angles, far_angles, near_point, far_point;
        WmPoint label_point;
        if (spotlight->article_label == NULL ||
            !window_manager_is_spotlight_article_enabled(manager,
                spotlight->article_label))
            continue;
        spot_x_mm = spotlight->offset_x_mm - camera_offset_mm.x;
        spot_y_mm = spotlight->offset_y_mm - camera_offset_mm.y;
        window_manager_offset_angles_at_range(spot_x_mm, spot_y_mm,
            min_range_m, &near_angles.x, &near_angles.y);
        window_manager_offset_angles_at_range(spot_x_mm, spot_y_mm,
            max_range_m, &far_angles.x, &far_angles.y);
        if (!window_manager_angle_to_display_point(manager, near_angles,
                source_resolution, &near_point) ||
            !window_manager_angle_to_display_point(manager, far_angles,
                source_resolution, &far_point))
            continue;
        if (!wm_draw_ellipse(manager, frame,
                (WmPoint){(int)wm_round_even(near_point.x),
                          (int)wm_round_even(near_point.y)},
                radius_x, radius_y, near_color) ||
            !wm_draw_ellipse(manager, frame,
                (WmPoint){(int)wm_round_even(far_point.x),
                          (int)wm_round_even(far_point.y)},
                radius_x, radius_y, far_color))
            return false;
        label_point.x = (int)wm_round_even((near_point.x + far_point.x) / 2.0);
        label_point.y = (int)wm_round_even(
            wm_min(near_point.y, far_point.y) - beam_radius_y - 8.0);
        if (!manager->backend.draw_text(manager->backend.context, frame,
            spotlight->article_label, label_point, "mb", "label", font_size,
            manager->text_primary, 0.92))
            return false;
    }
    return true;
}

/* Instruction box drawn top-left of the content area by the selection and
 * designation overlays. */
static bool wm_draw_prompt_box(WindowManager *manager, WmFrame *frame,
    WmRect content, const char *prompt_text)
{
    const int padding_x = 12;
    const int padding_y = 10;
    int text_width, text_height, baseline;
    int box_x1, box_y1, box_x2, box_y2;
    if (!manager->backend.measure_cv_text(manager->backend.context,
        prompt_text, 0.72, 2, &text_width, &text_height, &baseline))
        return false;
    box_x1 = content.x + 12 > 10 ? content.x + 12 : 10;
    box_y1 = content.y + 12 > 10 ? content.y + 12 : 10;
    box_x2 = box_x1 + text_width + padding_x * 2;
    if (box_x2 > frame->width - 10)
        box_x2 = frame->width - 10;
    box_y2 = box_y1 + text_height + baseline + padding_y * 2;
    if (box_y2 > frame->height - 10)
        box_y2 = frame->height - 10;
    return manager->backend.draw_rectangle(manager->backend.context, frame,
            (WmPoint){box_x1, box_y1}, (WmPoint){box_x2, box_y2},
            (WmBgr){18U, 18U, 18U}, -1, true, false, 1.0) &&
        manager->backend.draw_rectangle(manager->backend.context, frame,
            (WmPoint){box_x1, box_y1}, (WmPoint){box_x2, box_y2},
            (WmBgr){0U, 220U, 255U}, 1, false, false, 1.0) &&
        manager->backend.draw_cv_text(manager->backend.context, frame,
            prompt_text,
            (WmPoint){box_x1 + padding_x, box_y1 + padding_y + text_height},
            (WmBgr){255U, 255U, 255U}, 0.72, 2,
            manager->hud_text_outline_enabled, (WmBgr){18U, 18U, 18U});
}

static bool wm_selection_backend_ready(WindowManager *manager,
                                       const char *message)
{
    if (manager->backend.draw_line != NULL &&
        manager->backend.draw_rectangle != NULL &&
        manager->backend.draw_circle != NULL &&
        manager->backend.measure_cv_text != NULL &&
        manager->backend.draw_cv_text != NULL)
        return true;
    wm_set_error(manager, message);
    return false;
}

bool window_manager_draw_manual_track_selection(WindowManager *manager,
    WmFrame *frame, const WmPoint *start_point, const WmPoint *current_point,
    WmSize source_resolution, const char *prompt_text)
{
    WmRect content;
    if (manager == NULL || !wm_frame_valid(frame) ||
        !window_manager_get_content_rect(manager, source_resolution, &content))
        return false;
    if (!wm_selection_backend_ready(manager,
        "Manual track selection requires line, rectangle, circle, and CV text callbacks."))
        return false;
    if (prompt_text == NULL)
        prompt_text = "Drag a tracking box and release";

    /* overlay rectangle + addWeighted(0.25) */
    if (!manager->backend.draw_rectangle(manager->backend.context, frame,
        (WmPoint){content.x, content.y},
        (WmPoint){content.x + content.width - 1,
                  content.y + content.height - 1},
        (WmBgr){0U, 120U, 255U}, 2, false, false, 0.25))
        return false;

    if (start_point != NULL && current_point != NULL)
    {
        int left = start_point->x < current_point->x
            ? start_point->x : current_point->x;
        int top = start_point->y < current_point->y
            ? start_point->y : current_point->y;
        int right = start_point->x > current_point->x
            ? start_point->x : current_point->x;
        int bottom = start_point->y > current_point->y
            ? start_point->y : current_point->y;
        WmPoint center = {left + (right - left) / 2, top + (bottom - top) / 2};
        if (!manager->backend.draw_rectangle(manager->backend.context, frame,
                (WmPoint){left, top}, (WmPoint){right, bottom},
                (WmBgr){0U, 140U, 255U}, -1, true, false, 0.18) ||
            !manager->backend.draw_rectangle(manager->backend.context, frame,
                (WmPoint){left, top}, (WmPoint){right, bottom},
                (WmBgr){0U, 220U, 255U}, 2, false, false, 1.0) ||
            !wm_draw_marker(manager, frame, center,
                (WmBgr){0U, 255U, 255U}, 20, false, 2) ||
            !wm_draw_marker(manager, frame, *start_point,
                (WmBgr){255U, 255U, 255U}, 18, true, 2))
            return false;
    }
    return wm_draw_prompt_box(manager, frame, content, prompt_text);
}

bool window_manager_draw_point_designation_overlay(WindowManager *manager,
    WmFrame *frame, const WmPoint *current_point, WmSize source_resolution,
    const char *prompt_text)
{
    WmRect content;
    if (manager == NULL || !wm_frame_valid(frame) ||
        !window_manager_get_content_rect(manager, source_resolution, &content))
        return false;
    if (!wm_selection_backend_ready(manager,
        "Point designation requires line, rectangle, circle, and CV text callbacks."))
        return false;
    if (prompt_text == NULL)
        prompt_text = "Move cursor and left click to slew";

    /* overlay rectangle + addWeighted(0.20) */
    if (!manager->backend.draw_rectangle(manager->backend.context, frame,
        (WmPoint){content.x, content.y},
        (WmPoint){content.x + content.width - 1,
                  content.y + content.height - 1},
        (WmBgr){0U, 120U, 255U}, 2, false, false, 0.20))
        return false;

    if (current_point != NULL)
    {
        const int ring_radius = 18;
        const int tick_len = 12;
        const int gap = 8;
        const WmBgr white = {255U, 255U, 255U};
        int x = current_point->x;
        int y = current_point->y;
        if (!manager->backend.draw_circle(manager->backend.context, frame,
                (WmPoint){x, y}, ring_radius, (WmBgr){0U, 220U, 255U}, 2,
                true) ||
            !manager->backend.draw_line(manager->backend.context, frame,
                (WmPoint){x - ring_radius - tick_len, y},
                (WmPoint){x - gap, y}, white, 2, true) ||
            !manager->backend.draw_line(manager->backend.context, frame,
                (WmPoint){x + gap, y},
                (WmPoint){x + ring_radius + tick_len, y}, white, 2, true) ||
            !manager->backend.draw_line(manager->backend.context, frame,
                (WmPoint){x, y - ring_radius - tick_len},
                (WmPoint){x, y - gap}, white, 2, true) ||
            !manager->backend.draw_line(manager->backend.context, frame,
                (WmPoint){x, y + gap},
                (WmPoint){x, y + ring_radius + tick_len}, white, 2, true) ||
            !wm_draw_marker(manager, frame, (WmPoint){x, y},
                (WmBgr){0U, 255U, 255U}, 16, false, 2))
            return false;
    }
    return wm_draw_prompt_box(manager, frame, content, prompt_text);
}

bool window_manager_draw_text(WindowManager *manager, WmFrame *frame,
    const char *text, WmPoint anchor, const char *anchor_name,
    const char *font_role, int font_size, WmRgba color, double alpha)
{
    if (manager == NULL || !wm_frame_valid(frame) || text == NULL ||
        anchor_name == NULL || font_role == NULL ||
        manager->backend.draw_text == NULL)
        return false;
    return manager->backend.draw_text(manager->backend.context, frame, text,
        anchor, anchor_name, font_role, font_size, color, alpha);
}

bool window_manager_draw_graticule(WindowManager *manager, WmFrame *frame,
    bool has_source_resolution, WmSize source_resolution)
{
    const char *mode;
    WmRect content;
    int center_x, center_y;
    int offset_x, offset_y, active_width, active_height;
    int max_horizontal_deg, max_vertical_deg;
    double tan_half_horizontal, tan_half_vertical;
    WmBgr major_color, minor_color;
    WmBgr text_color;
    int label_size;

    if (manager == NULL || !wm_frame_valid(frame) ||
        manager->current_mode_index < 0 ||
        (size_t)manager->current_mode_index >= manager->graticule_mode_count)
        return false;
    mode = manager->graticule_modes[manager->current_mode_index];
    if (has_source_resolution)
    {
        if (!window_manager_get_content_rect(manager, source_resolution,
                                              &content))
            return false;
        offset_x = content.x;
        offset_y = content.y;
        active_width = content.width;
        active_height = content.height;
        center_x = offset_x + active_width / 2;
        center_y = offset_y + active_height / 2;
    }
    else
    {
        offset_x = 0;
        offset_y = 0;
        active_width = frame->width;
        active_height = frame->height;
        center_x = frame->width / 2;
        center_y = frame->height / 2;
    }
    if (active_width <= 0 || active_height <= 0)
        return false;
    major_color = wm_rgb_to_bgr(manager->line_major);
    minor_color = wm_rgb_to_bgr(manager->text_secondary);
    text_color = wm_rgb_to_bgr(manager->text_primary);
    label_size = window_manager_scale_y(frame->height, 14.0);
    if (label_size < 10)
        label_size = 10;

    if (strcmp(mode, "Horizontal") == 0 || strcmp(mode, "Both") == 0)
    {
        if (manager->backend.draw_line == NULL)
            return false;
        max_horizontal_deg = (int)(manager->fov_h / 2.0);
        tan_half_horizontal = tan(fmax(1e-6, manager->fov_h) *
                                  (3.14159265358979323846 / 360.0));
        for (int degree = 0; degree < (max_horizontal_deg + 1) / 3;
             ++degree)
        {
            double angle_rad = (double)degree *
                (3.14159265358979323846 / 180.0);
            int pixel_offset = (int)nearbyint(
                (tan(angle_rad) / fmax(1e-6, tan_half_horizontal)) *
                ((double)active_width / 2.0));
            for (int direction = -1; direction <= 1; direction += 2)
            {
                int x = center_x + pixel_offset * direction;
                bool is_long = degree % 5 == 0;
                int tick_length = is_long ? 20 : 10;
                WmBgr tick_color = is_long ? major_color : minor_color;
                if (x < offset_x || x >= offset_x + active_width)
                    continue;
                if (!manager->backend.draw_line(manager->backend.context,
                    frame, (WmPoint){x, center_y - tick_length / 2},
                    (WmPoint){x, center_y + tick_length / 2}, tick_color,
                    is_long ? 2 : 1, true))
                    return false;
                if (is_long && degree != 0)
                {
                    char label[32];
                    (void)snprintf(label, sizeof(label), "%d",
                                   abs(degree * direction));
                    if (!window_manager_draw_text(manager, frame, label,
                        (WmPoint){x, center_y + tick_length + 10}, "mt",
                        "numeric", label_size, manager->text_primary, 0.65))
                        return false;
                }
            }
        }
    }

    if (strcmp(mode, "Vertical") == 0 || strcmp(mode, "Both") == 0)
    {
        if (manager->backend.draw_line == NULL)
            return false;
        max_vertical_deg = (int)(manager->fov_v / 2.0);
        tan_half_vertical = tan(fmax(1e-6, manager->fov_v) *
                                (3.14159265358979323846 / 360.0));
        for (int degree = 0; degree < (max_vertical_deg + 1) / 3;
             ++degree)
        {
            double angle_rad = (double)degree *
                (3.14159265358979323846 / 180.0);
            int pixel_offset = (int)nearbyint(
                (tan(angle_rad) / fmax(1e-6, tan_half_vertical)) *
                ((double)active_height / 2.0));
            for (int direction = -1; direction <= 1; direction += 2)
            {
                int y = center_y + pixel_offset * direction;
                bool is_long = degree % 5 == 0;
                int tick_length = is_long ? 20 : 10;
                WmBgr tick_color = is_long ? major_color : minor_color;
                if (y < offset_y || y >= offset_y + active_height)
                    continue;
                if (!manager->backend.draw_line(manager->backend.context,
                    frame, (WmPoint){center_x - tick_length / 2, y},
                    (WmPoint){center_x + tick_length / 2, y}, tick_color,
                    is_long ? 2 : 1, true))
                    return false;
                if (is_long && degree != 0)
                {
                    char label[32];
                    (void)snprintf(label, sizeof(label), "%d",
                                   abs(degree * direction));
                    if (!window_manager_draw_text(manager, frame, label,
                        (WmPoint){center_x + tick_length + 8, y}, "lm",
                        "numeric", label_size, manager->text_primary, 0.65))
                        return false;
                }
            }
        }
    }

    if (strcmp(mode, "CROSSHAIR") == 0)
    {
        if (manager->backend.draw_line == NULL)
            return false;
        return manager->backend.draw_line(manager->backend.context, frame,
            (WmPoint){center_x - 50, center_y},
            (WmPoint){center_x + 50, center_y}, major_color, 2, true) &&
            manager->backend.draw_line(manager->backend.context, frame,
            (WmPoint){center_x, center_y - 50},
            (WmPoint){center_x, center_y + 50}, major_color, 2, true);
    }
    if (strcmp(mode, "CircleCROSSHAIR") == 0)
    {
        int width_center_x = frame->width / 2;
        int height_center_y = frame->height / 2;
        int radius = (frame->width < frame->height
            ? frame->width : frame->height) / 4;
        int tick_outer = radius + 5;
        int label_radius = radius + 20;
        if (manager->backend.draw_circle == NULL ||
            manager->backend.draw_line == NULL ||
            manager->backend.draw_rotated_text == NULL ||
            manager->backend.measure_cv_text == NULL)
        {
            wm_set_error(manager,
                "Circle graticule requires circle, text-measurement, and rotated-text callbacks.");
            return false;
        }
        if (!manager->backend.draw_circle(manager->backend.context, frame,
            (WmPoint){width_center_x, height_center_y}, radius, major_color,
            1, true) ||
            !manager->backend.draw_line(manager->backend.context, frame,
                (WmPoint){width_center_x, frame->height / 6},
                (WmPoint){width_center_x,
                    frame->height - frame->height / 6}, major_color, 1, true) ||
            !manager->backend.draw_line(manager->backend.context, frame,
                (WmPoint){frame->width / 6, height_center_y},
                (WmPoint){frame->width - frame->width / 6, height_center_y},
                major_color, 1, true))
            return false;
        for (int angle = 0; angle < 360; angle += 10)
        {
            double theta = (double)(-angle + 90) *
                (3.14159265358979323846 / 180.0);
            int x1 = (int)(width_center_x + radius * cos(theta));
            int y1 = (int)(height_center_y - radius * sin(theta));
            int x2 = (int)(width_center_x + tick_outer * cos(theta));
            int y2 = (int)(height_center_y - tick_outer * sin(theta));
            int label_x = (int)(width_center_x + label_radius * cos(theta));
            int label_y = (int)(height_center_y - label_radius * sin(theta));
            int rotation = angle - 90;
            int label_width, label_height, baseline;
            char label[32];
            if (rotation > 180)
                rotation -= 360;
            if (!manager->backend.draw_line(manager->backend.context, frame,
                (WmPoint){x1, y1}, (WmPoint){x2, y2}, major_color, 1, true))
                return false;
            (void)snprintf(label, sizeof(label), "%d", angle);
            if (!manager->backend.measure_cv_text(manager->backend.context,
                label, 0.58, 1, &label_width, &label_height, &baseline))
                return false;
            if (label_x - label_width >= 0 &&
                label_y - label_height >= 0 &&
                !manager->backend.draw_rotated_text(
                    manager->backend.context, frame, label,
                    (WmPoint){label_x - label_width, label_y - label_height},
                    0.58,
                    text_color, 1, (double)-rotation,
                    manager->hud_text_outline_enabled,
                    (WmBgr){18U, 18U, 18U}))
                return false;
            (void)baseline;
        }
    }
    return true;
}

static bool wm_format_heading_callback(double value, char *output,
    size_t capacity, void *parameter)
{
    (void)parameter;
    return window_manager_format_heading_value(value, output, capacity);
}

bool window_manager_draw_heading_graticule(WindowManager *manager,
    WmFrame *frame, double heading_angle)
{
    WmPoint title_center, box_center;
    int tape_y, tape_width, title_font_size, label_font_size;
    int center_font_size;
    if (manager == NULL || !wm_frame_valid(frame) ||
        !isfinite(heading_angle))
        return false;
    title_center.x = frame->width / 2;
    title_center.y = window_manager_scale_y(frame->height, 30.0);
    if (title_center.y < 14)
        title_center.y = 14;
    box_center.x = frame->width / 2;
    box_center.y = window_manager_scale_y(frame->height, 74.0);
    if (box_center.y < title_center.y + 18)
        box_center.y = title_center.y + 18;
    tape_y = window_manager_scale_y(frame->height, 80.0);
    tape_width = window_manager_scale_x(frame->width, 680.0);
    if (tape_width < 220)
        tape_width = 220;
    title_font_size = window_manager_scale_y(frame->height, 18.0);
    if (title_font_size < 12)
        title_font_size = 12;
    label_font_size = title_font_size;
    center_font_size = window_manager_scale_y(frame->height, 22.0);
    if (center_font_size < 14)
        center_font_size = 14;
    heading_angle = fmod(heading_angle, 360.0);
    if (heading_angle < 0.0)
        heading_angle += 360.0;
    return window_manager_draw_horizontal_graticule(manager, frame,
        "HEADING", heading_angle, title_center, box_center, tape_y,
        tape_width, 10.0, 5.0, 1.0, false, 0.0, title_font_size,
        label_font_size, center_font_size, true, 360.0,
        wm_format_heading_callback, NULL,
        wm_format_heading_callback, NULL, false, false,
        false, 0.0);
}

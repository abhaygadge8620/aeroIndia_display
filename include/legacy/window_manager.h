#ifndef MAIN_DISPLAY_WINDOW_MANAGER_H
#define MAIN_DISPLAY_WINDOW_MANAGER_H

#if !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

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

typedef struct TrackerOutputSettings
{
    char jitter_reduction_mode[64U];
    int publish_period_ms;
    double pixel_deadband_px;
    double pixel_hold_band_px;
    double angular_deadband_deg;
    double max_pan_error_deg;
    double max_tilt_error_deg;
    double measurement_lowpass_alpha;
    double max_measurement_jump_deg;
    bool reject_impossible_angular_jump;
    bool publish_when_lost;
    int lost_publish_period_ms;
    int stale_after_ms;
    bool include_tracker_metadata;
    bool tracker_pan_invert;
    bool tracker_tilt_invert;
    double one_euro_min_cutoff_hz;
    double one_euro_beta;
    double one_euro_derivative_cutoff_hz;
} TrackerOutputSettings;

typedef struct TrackerMeasurementResult
{
    double pan_error_deg;
    double tilt_error_deg;
    double raw_pan_error_deg;
    double raw_tilt_error_deg;
    double pan_filter_derivative_deg_per_sec;
    double tilt_filter_derivative_deg_per_sec;
    double pixel_dx;
    double pixel_dy;
    bool valid;
    char reason[256U];
} TrackerMeasurementResult;

typedef struct
{
    int width;
    int height;
} WmSize;

typedef struct
{
    int x;
    int y;
    int width;
    int height;
} WmRect;

typedef struct
{
    double x;
    double y;
} WmPointF;

typedef struct
{
    int x;
    int y;
} WmPoint;

typedef struct
{
    unsigned char red;
    unsigned char green;
    unsigned char blue;
    unsigned char alpha;
} WmRgba;

typedef struct
{
    unsigned char blue;
    unsigned char green;
    unsigned char red;
} WmBgr;

typedef struct
{
    unsigned char *data;
    int width;
    int height;
    int channels;
    size_t stride;
} WmFrame;

typedef struct
{
    bool active;
    int tracker_ret_x;
    int tracker_ret_y;
    int tracker_bb_w;
    int tracker_bb_h;
    int thermal_ret_x;
    int thermal_ret_y;
    int low_light_ret_x;
    int low_light_ret_y;
    int day_ret_x;
    int day_ret_y;
    int track_cam_id;
    double thermal_fov_deg;
    double low_light_fov_deg;
    double day_fov_deg;
} WmTrackerSnapshot;

typedef struct
{
    bool has_remote_x;
    bool has_remote_y;
    double remote_x;
    double remote_y;
    bool has_box_width;
    bool has_box_height;
    int box_width;
    int box_height;
    const char *squawk;
    const char *callsign;
    bool has_range_km;
    double range_km;
} WmAdsbCue;

/* One entry of Python's spotlight_offsets_mm dict: article -> (x, y) mm. */
typedef struct
{
    const char *article_label;
    double offset_x_mm;
    double offset_y_mm;
} WmSpotlightOffset;

typedef void (*WmMouseCallback)(int event, int x, int y, int flags,
                               void *parameter);

typedef bool (*WmFormatValueCallback)(double value, char *output,
                                      size_t capacity, void *parameter);

typedef struct
{
    int frame_width;
    int frame_height;
    double fov_horizontal;
    double fov_vertical;
    int window_normal_flag;
    int window_keep_ratio_flag;
    int window_gui_normal_flag;
    double status_blink_hz;
    bool show_tracker_telemetry;
    bool show_imu_gps;
    bool artificial_horizon_enabled;
    bool star_field_enabled;
    bool adsb_overlay_enabled;
    bool adsb_cue_overlay_enabled;
    bool radar_cue_overlay_enabled;
    bool hud_adaptive_text_contrast;
    bool hud_text_outline_enabled;
    bool highgui_mouse_bindings;
    WmRgba line_major;
    WmRgba panel_fill;
    WmRgba divider;
    WmRgba panel_border;
    WmRgba text_primary;
    WmRgba text_secondary;
    WmRgba box_fill;
    WmRgba box_stroke;
    WmRgba health;
    WmRgba warning;
    const char *const *graticule_modes;
    size_t graticule_mode_count;
    const char *default_graticule_mode;
} WindowManagerSettings;

typedef struct
{
    bool target_valid;
    int frame_counter;
    int64_t lost_counter;
    double last_valid_monotonic;
    double last_publish_monotonic;
    char last_reason[WM_REASON_CAPACITY];
    char last_camera_key[WM_NAME_CAPACITY];
    int last_track_cam_id;
    WmSize last_frame_size;
    double last_hfov_deg;
    double last_vfov_deg;
    bool has_last_pan_error;
    double last_pan_error_deg;
    bool has_last_tilt_error;
    double last_tilt_error_deg;
    double filtered_pan_error_deg;
    double filtered_tilt_error_deg;
    double publish_pan_error_deg;
    double publish_tilt_error_deg;
    double last_pixel_dx;
    double last_pixel_dy;
    double last_raw_pan_error_deg;
    double last_raw_tilt_error_deg;
    bool has_last_result;
    TrackerMeasurementResult last_result;
    double measurement_monotonic;
    bool has_one_euro_pan;
    bool has_one_euro_tilt;
    double one_euro_pan_deg;
    double one_euro_tilt_deg;
    double one_euro_pan_derivative;
    double one_euro_tilt_derivative;
    char last_publish_decision[WM_REASON_CAPACITY];
} WmTrackerMeasurementState;

typedef struct
{
    bool has_metadata;
    bool tracker_valid;
    char tracker_status[WM_REASON_CAPACITY];
    int tracker_frame_id;
    bool has_tracker_age_ms;
    int tracker_age_ms;
    char tracker_camera_key[WM_NAME_CAPACITY];
    int tracker_camera_id;
    double tracker_hfov_deg;
    double tracker_vfov_deg;
    double tracker_pixel_dx;
    double tracker_pixel_dy;
    double tracker_raw_pan_offset_deg;
    double tracker_raw_tilt_offset_deg;
    char tracker_publish_reason[WM_REASON_CAPACITY];
} WmTrackerTelemetryMetadata;

typedef struct
{
    void *context;
    bool (*create_window)(void *context, const char *name, int flags,
                          char *error, size_t error_capacity);
    bool (*set_fullscreen)(void *context, const char *name, bool enabled);
    bool (*set_keep_ratio)(void *context, const char *name);
    bool (*get_window_rect)(void *context, const char *name, WmRect *rect);
    bool (*get_monitor_size)(void *context, const char *name, WmSize *size);
    bool (*move_resize_window)(void *context, const char *name, int x, int y,
                               int width, int height);
    bool (*set_mouse_callback)(void *context, const char *name,
        void (*callback)(int event, int x, int y, int flags, void *parameter),
        void *parameter);
    bool (*show_frame)(void *context, const char *name, const void *frame);
    void (*destroy_windows)(void *context);
    void (*log_debug)(void *context, const char *message);
    void (*log_warning)(void *context, const char *message);
    bool (*draw_line)(void *context, WmFrame *frame, WmPoint start,
                      WmPoint end, WmBgr color, int thickness,
                      bool antialiased);
    bool (*draw_rectangle)(void *context, WmFrame *frame,
                           WmPoint top_left, WmPoint bottom_right,
                           WmBgr color, int thickness, bool filled,
                           bool antialiased, double opacity);
    bool (*draw_circle)(void *context, WmFrame *frame, WmPoint center,
                        int radius, WmBgr color, int thickness,
                        bool antialiased);
    bool (*fill_convex_polygon)(void *context, WmFrame *frame,
                                const WmPoint *points, size_t count,
                                WmBgr color, bool antialiased,
                                double opacity);
    bool (*measure_text)(void *context, const char *text,
                         const char *font_role, int font_size,
                         int *width, int *height);
    bool (*measure_cv_text)(void *context, const char *text,
                            double font_scale, int thickness,
                            int *width, int *height, int *baseline);
    bool (*draw_cv_text)(void *context, WmFrame *frame, const char *text,
        WmPoint baseline, WmBgr color, double font_scale, int thickness,
        bool outline_enabled, WmBgr outline_color);
    bool (*draw_text)(void *context, WmFrame *frame, const char *text,
                      WmPoint anchor, const char *anchor_name,
                      const char *font_role, int font_size,
                      WmRgba color, double alpha);
    bool (*draw_rotated_text)(void *context, WmFrame *frame,
        const char *text, WmPoint top_left, double font_scale,
        WmBgr color, int thickness, double rotation_deg,
        bool outline_enabled, WmBgr outline_color);
    bool (*resize_linear)(void *context, const WmFrame *source,
                          WmFrame *destination);
} WindowManagerBackend;

typedef struct
{
    WindowManagerBackend backend;
    char window_name[WM_NAME_CAPACITY];
    char graticule_modes[WM_MAX_MODES][WM_MODE_CAPACITY];
    size_t graticule_mode_count;
    int current_mode_index;
    bool fullscreen;
    WmSize camera_resolution;
    int frame_width;
    int frame_height;
    int display_width;
    int display_height;
    double default_fov_h;
    double default_fov_v;
    int window_normal_flag;
    int window_keep_ratio_flag;
    int window_gui_normal_flag;
    int right_button_down_event;
    int right_button_up_event;
    int right_button_double_click_event;
    int right_button_flag;
    WmMouseCallback mouse_callback;
    void *mouse_callback_parameter;
    double fov_h;
    double fov_v;
    double status_blink_hz;
    bool show_tracker_telemetry;
    bool show_imu_gps;
    bool artificial_horizon_enabled;
    bool star_field_enabled;
    bool adsb_overlay_enabled;
    bool adsb_cue_overlay_enabled;
    bool radar_cue_overlay_enabled;
    bool hud_adaptive_text_contrast;
    bool hud_text_outline_enabled;
    bool highgui_mouse_bindings;
    WmRgba line_major;
    WmRgba panel_fill;
    WmRgba divider;
    WmRgba panel_border;
    WmRgba text_primary;
    WmRgba text_secondary;
    WmRgba box_fill;
    WmRgba box_stroke;
    WmRgba health;
    WmRgba warning;
    bool has_mouse_position;
    int mouse_display_x;
    int mouse_display_y;
    bool spotlight_enabled[WM_MAX_SPOTLIGHTS];
    char spotlight_labels[WM_MAX_SPOTLIGHTS][WM_MODE_CAPACITY];
    size_t spotlight_count;
    int slip_window_size;
    double *pan_slip_history;
    double *tilt_slip_history;
    size_t pan_slip_count;
    size_t tilt_slip_count;
    bool has_tracker_pan_overlay;
    bool has_tracker_tilt_overlay;
    bool has_tracker_pan_publish;
    bool has_tracker_tilt_publish;
    double tracker_pan_overlay_deg;
    double tracker_tilt_overlay_deg;
    double tracker_pan_publish_deg;
    double tracker_tilt_publish_deg;
    WmTrackerMeasurementState tracker_measurement;
    TrackerOutputSettings tracker_output_settings;
    WmTrackerTelemetryMetadata tracker_publish_metadata;
    double last_time;
    double hud_perf_last_static_ms;
    double hud_perf_last_dynamic_ms;
    double hud_perf_last_static_build_ms;
    double hud_perf_last_static_blit_ms;
    double hud_perf_last_dynamic_build_ms;
    double hud_perf_last_dynamic_blit_ms;
    double hud_perf_last_dynamic_main_ms;
    double hud_perf_last_dynamic_fast_ms;
    double hud_perf_last_prep_resize_ms;
    double hud_perf_last_prep_clear_ms;
    double hud_perf_last_prep_copy_ms;
    double hud_perf_last_prep_alloc_ms;
    unsigned char *prepare_frame_canvas;
    unsigned char *prepare_frame_resized;
    size_t prepare_frame_canvas_capacity;
    size_t prepare_frame_resized_capacity;
    WmSize prepare_frame_source_size;
    WmSize prepare_frame_target_size;
    WmSize prepare_frame_scaled_size;
    WmPoint prepare_frame_offset;
    double display_geometry_last_refresh;
    double display_geometry_refresh_interval_sec;
    bool tracking_box_helper_cache_valid;
    bool tracking_box_helper_cache_has_lines;
    bool tracking_box_helper_cache_has_source;
    WmSize tracking_box_helper_cache_frame_size;
    WmSize tracking_box_helper_cache_source;
    WmSize tracking_box_helper_cache_display_size;
    long tracking_box_helper_cache_scale_key;
    WmPoint tracking_box_helper_cache_starts[8];
    WmPoint tracking_box_helper_cache_ends[8];
    char error[WM_REASON_CAPACITY];
} WindowManager;

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_init(WindowManager *manager,
                         const WindowManagerBackend *backend,
                         WmSize camera_resolution,
                         const char *window_name,
                         const WindowManagerSettings *settings,
                         const TrackerOutputSettings *tracker_output_settings,
                         const char *const *fallback_modes,
                         size_t fallback_mode_count);

#ifdef __cplusplus
extern "C"
#endif
void window_manager_reset_dynamic_tracker_state(WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
void window_manager_update_mouse_position(WindowManager *manager,
                                          int display_x, int display_y);

#ifdef __cplusplus
extern "C"
#endif
void window_manager_clear_mouse_position(WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
int window_manager_get_tracker_measurement_age_ms(
    const WindowManager *manager, double now_monotonic, bool has_now);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_should_publish_tracker_measurement(
    WindowManager *manager, double now_monotonic, bool has_now);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_get_tracker_publish_metadata(
    const WindowManager *manager, double now_monotonic, bool has_now,
    WmTrackerTelemetryMetadata *metadata);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_reset_tracker_measurement_if_context_changed(
    WindowManager *manager, const char *camera_key, int track_cam_id,
    int frame_width, int frame_height, double hfov_deg, double vfov_deg);

#ifdef __cplusplus
extern "C"
#endif
void window_manager_mark_tracker_measurement_lost(WindowManager *manager,
    const char *reason, bool has_camera_key, const char *camera_key,
    bool has_track_cam_id, int track_cam_id,
    bool has_frame_size, int frame_width, int frame_height,
    bool has_hfov_deg, double hfov_deg, bool has_vfov_deg, double vfov_deg);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_update_tracker_publish_measurement(
    WindowManager *manager, double tracker_center_x,
    double tracker_center_y, double reticle_x, double reticle_y,
    int frame_width, int frame_height, double hfov_deg,
    const char *camera_key, int track_cam_id);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_set_active_camera_fov(WindowManager *manager,
    bool has_horizontal_fov, double horizontal_fov_deg,
    bool has_source_resolution, WmSize source_resolution);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_get_content_rect(const WindowManager *manager,
                                     WmSize source_resolution,
                                     WmRect *rect);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_map_display_point_to_remote(
    const WindowManager *manager, WmPoint display_point,
    WmSize source_resolution, WmSize remote_resolution,
    bool has_source_canvas_resolution, WmSize source_canvas_resolution,
    WmPoint *remote_point);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_clamp_display_point_to_content(
    const WindowManager *manager, WmPoint display_point,
    WmSize source_resolution, WmPoint *clamped_point);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_map_remote_point_to_display(
    const WindowManager *manager, WmPointF remote_point,
    WmSize source_resolution, WmSize remote_resolution,
    bool has_source_canvas_resolution, WmSize source_canvas_resolution,
    WmPoint *display_point);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_display_point_to_angle_deg(
    const WindowManager *manager, WmPointF display_point,
    WmSize source_resolution, WmPointF *angles);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_angle_to_display_point(
    const WindowManager *manager, WmPointF angles,
    WmSize source_resolution, WmPointF *display_point);

#ifdef __cplusplus
extern "C"
#endif
void window_manager_horizontal_fov_to_axes(double horizontal_fov_deg,
    WmSize source_resolution, double *horizontal, double *vertical);

#ifdef __cplusplus
extern "C"
#endif
void window_manager_compute_tracker_angles(int tracker_center_x,
    int tracker_center_y, int reticle_x, int reticle_y,
    int remote_width, int remote_height, double horizontal_fov_deg,
    double *pan_deg, double *tilt_deg);

#ifdef __cplusplus
extern "C"
#endif
void window_manager_get_remote_frame_size(int reticle_x, int reticle_y,
    WmSize fallback_resolution, WmSize *remote_resolution);

#ifdef __cplusplus
extern "C"
#endif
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
    bool has_motion_offset, double motion_offset_deg);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_vertical_graticule(WindowManager *manager,
    WmFrame *frame, const char *title, double center_value, int scale_x,
    WmPoint title_center, int y0, int y1, double display_range_deg,
    double major_tick_spacing, double minor_tick_spacing,
    bool has_sub_minor_spacing, double sub_minor_tick_spacing,
    int title_font_size, int label_font_size,
    WmFormatValueCallback tick_formatter, void *tick_formatter_parameter,
    bool has_motion_offset, double motion_offset_deg);

#ifdef __cplusplus
extern "C"
#endif
double window_manager_normalize_signed_angle_deg(double angle_deg);

#ifdef __cplusplus
extern "C"
#endif
double window_manager_wrap_delta_deg(double value, double center,
                                     bool has_wrap, double wrap);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_is_tick_multiple(double value, double spacing,
                                     double tolerance);

#ifdef __cplusplus
extern "C"
#endif
size_t window_manager_iter_tick_values(double start_value,
    double end_value, double spacing, double *values, size_t capacity);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_format_heading_value(double value, char *output,
                                         size_t capacity);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_format_signed_degree(double value, char *output,
                                         size_t capacity);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_format_dms_simple(double decimal_degrees, bool is_lat,
                                      char *output, size_t capacity);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_is_right_mouse_event(int event, int flags,
                                         int down, int up, int double_click,
                                         int right_button_flag);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_set_mouse_callback(WindowManager *manager,
    WmMouseCallback callback, void *parameter, int right_button_down_event,
    int right_button_up_event, int right_button_double_click_event,
    int right_button_flag);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_set_mode(WindowManager *manager, const char *mode_name);

#ifdef __cplusplus
extern "C"
#endif
const char *window_manager_get_mode(const WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
const char *window_manager_toggle_mode(WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
const char *window_manager_get_graticule_mode(const WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
const char *window_manager_toggle_graticule_mode(WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_set_graticule_mode(WindowManager *manager,
                                       const char *mode_name);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_toggle_artificial_horizon(WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_toggle_star_field(WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_toggle_adsb_overlay(WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_toggle_adsb_cue_overlay(WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_toggle_radar_cue_overlay(WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_set_artificial_horizon(WindowManager *manager, bool enabled);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_set_star_field(WindowManager *manager, bool enabled);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_set_adsb_overlay(WindowManager *manager, bool enabled);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_set_adsb_cue_overlay(WindowManager *manager, bool enabled);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_set_radar_cue_overlay(WindowManager *manager, bool enabled);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_set_artificial_horizon_enabled(WindowManager *manager,
                                                    bool enabled);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_is_artificial_horizon_enabled(
    const WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_set_star_field_enabled(WindowManager *manager,
                                            bool enabled);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_is_star_field_enabled(const WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_set_adsb_overlay_enabled(WindowManager *manager,
                                              bool enabled);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_is_adsb_overlay_enabled(const WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_set_adsb_cue_overlay_enabled(WindowManager *manager,
                                                  bool enabled);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_is_adsb_cue_overlay_enabled(
    const WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_set_radar_cue_overlay_enabled(WindowManager *manager,
                                                   bool enabled);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_is_radar_cue_overlay_enabled(
    const WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_toggle_spotlight_article(WindowManager *manager,
                                             const char *article_label);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_is_spotlight_article_enabled(
    const WindowManager *manager, const char *article_label);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_get_enabled_spotlight_articles(
    const WindowManager *manager, const char **labels, size_t capacity,
    size_t *count);

#ifdef __cplusplus
extern "C"
#endif
void window_manager_rotation_x(double angle_deg, double matrix[3][3]);

#ifdef __cplusplus
extern "C"
#endif
void window_manager_rotation_y(double angle_deg, double matrix[3][3]);

#ifdef __cplusplus
extern "C"
#endif
void window_manager_rotation_z(double angle_deg, double matrix[3][3]);

#ifdef __cplusplus
extern "C"
#endif
void window_manager_tracker_camera_basis(double mount_yaw_deg,
    double mount_pitch_deg, double pan_deg, double tilt_deg,
    double axis_right[3], double axis_down[3], double axis_forward[3]);

#ifdef __cplusplus
extern "C"
#endif
void window_manager_gravity_vehicle_frame(double roll_deg, double pitch_deg,
                                          double gravity[3]);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_artificial_horizon(WindowManager *manager,
    WmFrame *frame, double roll_deg, double pitch_deg,
    double mount_yaw_deg, double mount_pitch_deg, double pan_deg,
    double tilt_deg, bool has_source_resolution, WmSize source_resolution);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_adsb_cue_overlays(WindowManager *manager,
    WmFrame *frame, const WmAdsbCue *cues, size_t cue_count,
    WmSize source_resolution, WmBgr box_color, WmBgr center_color);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_satellite_icon(WindowManager *manager,
    WmFrame *frame, int x, int y, WmBgr color);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_navigation_block(WindowManager *manager,
    WmFrame *frame, double latitude, double longitude, bool has_course,
    double course_over_ground, bool has_speed, double speed_over_ground,
    bool has_altitude, double altitude, bool has_accuracy, double accuracy,
    const char *utc_time_text, const char *utc_date_text,
    bool has_satellites_used, int satellites_used, double wall_time_seconds);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_status_banner(WindowManager *manager,
    WmFrame *frame, const char *status_text, bool blink,
    double font_scale, int thickness, bool has_center, WmPoint center,
    WmBgr text_color, double wall_time_seconds);

#ifdef __cplusplus
extern "C"
#endif
void window_manager_offset_angles_at_range(double offset_x_mm,
    double offset_y_mm, double range_m, double *angle_x, double *angle_y);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_toggle_fullscreen(WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_create_window(WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
void window_manager_refresh_display_geometry(WindowManager *manager,
    bool force, double now_monotonic);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_show_frame(WindowManager *manager, const void *frame);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_prepare_frame(WindowManager *manager,
    const WmFrame *source, WmFrame *prepared);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_show_frame_data(WindowManager *manager,
                                    const WmFrame *frame);

#ifdef __cplusplus
extern "C"
#endif
void window_manager_destroy_window(WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
void window_manager_dispose(WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
const char *window_manager_last_error(const WindowManager *manager);

#ifdef __cplusplus
extern "C"
#endif
int window_manager_scale_x(int width, double value);

#ifdef __cplusplus
extern "C"
#endif
int window_manager_scale_y(int height, double value);

#ifdef __cplusplus
extern "C"
#endif
double window_manager_percentile(const double *values, size_t count,
                                 double percentile);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_get_hud_perf_ms(const WindowManager *manager,
    double *static_ms, double *dynamic_ms);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_floats_differ(double lhs, double rhs, double tolerance);

#ifdef __cplusplus
extern "C"
#endif
void window_manager_set_tracker_angles(WindowManager *manager,
    bool has_overlay_pan, double overlay_pan, bool has_overlay_tilt,
    double overlay_tilt, bool has_publish_pan, double publish_pan,
    bool has_publish_tilt, double publish_tilt);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_get_tracker_motion_deg(const WindowManager *manager,
    bool *has_pan, double *pan, bool *has_tilt, double *tilt);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_get_tracker_publish_deg(const WindowManager *manager,
    bool *has_pan, double *pan, bool *has_tilt, double *tilt);

#ifdef __cplusplus
extern "C"
#endif
const char *window_manager_resolve_tracker_camera_key(int track_cam_id);

#ifdef __cplusplus
extern "C"
#endif
int window_manager_camera_key_to_display_id(const char *camera_key);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_get_tracker_center(const WmTrackerSnapshot *snapshot,
    const char *camera_key, WmPoint *center);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_get_reticle_center(const WmTrackerSnapshot *snapshot,
    const char *camera_key, WmPoint *center);

#ifdef __cplusplus
extern "C"
#endif
double window_manager_get_camera_fov_deg(const WmTrackerSnapshot *snapshot,
    const char *camera_key);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_tracker_overlay(WindowManager *manager,
    WmFrame *frame, const WmTrackerSnapshot *snapshot,
    const char *camera_key, WmSize source_resolution,
    bool use_source_frame_mapping, bool has_source_canvas_resolution,
    WmSize source_canvas_resolution, bool drive_tracking_active,
    bool in_interception_zone);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_scale_point_to_rect(int x, int y,
    WmSize source_resolution, WmRect content_rect, WmPoint *point);

#ifdef __cplusplus
extern "C"
#endif
void window_manager_record_tracker_slip(WindowManager *manager,
    double pan_slip, double tilt_slip);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_get_tracker_slip_display(const WindowManager *manager,
                                             char *output, size_t capacity);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_triangle_marker(WindowManager *manager,
    WmFrame *frame, WmPoint apex, const char *direction, int width,
    int height, WmRgba color, double alpha);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_panel_rect(WindowManager *manager, WmFrame *frame,
    WmRect rect, double fill_alpha);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_panel_divider(WindowManager *manager,
    WmFrame *frame, WmPoint start, WmPoint end, double alpha);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_value_box(WindowManager *manager, WmFrame *frame,
    const char *text, WmPoint center, int font_size, int padding_x,
    int padding_y, const char *font_role, WmRgba text_color, WmRect *bounds);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_panel_label_value(WindowManager *manager,
    WmFrame *frame, const char *label, const char *value, int x, int y,
    int label_size, int value_size, bool has_value_color,
    WmRgba value_color, int gap, int *next_y);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_status_pill(WindowManager *manager, WmFrame *frame,
    const char *text, int x, int y, WmRgba dot_color);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_article_status_style(const WindowManager *manager,
    const char *status_text, char *status, size_t status_capacity,
    WmRgba *color, bool *blink);

#ifdef __cplusplus
extern "C"
#endif
WmRgba window_manager_ulm_state_fill(const char *status_text,
                                    bool misfire_visible);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_ulm_tier_article_labels(const char *tier_key,
    char *left, size_t left_capacity, char *right, size_t right_capacity);

#ifdef __cplusplus
extern "C"
#endif
const char *window_manager_ulm_tier_bcu_group(const char *tier_key);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_build_tracking_box_helper_lines(
    const WindowManager *manager, WmSize frame_size,
    bool has_source_resolution, WmSize source_resolution,
    double box_scale, WmPoint starts[8], WmPoint ends[8]);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_tracking_box_helper(WindowManager *manager,
    WmFrame *frame, bool has_source_resolution, WmSize source_resolution,
    double box_scale);

/* Cached variant of window_manager_draw_tracking_box_helper (Python
 * draw_static_tracking_box_helper); box_scale defaults to 0.70 in Python. */
#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_static_tracking_box_helper(WindowManager *manager,
    WmFrame *frame, bool has_source_resolution, WmSize source_resolution,
    double box_scale);

/* Near/far IR spotlight beam ellipses for each enabled article.  The tracker
 * snapshot, camera key and source canvas resolution are accepted for parity
 * with Python, which does not use them for drawing. */
#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_spotlight_overlay(WindowManager *manager,
    WmFrame *frame, const WmTrackerSnapshot *tracker_snapshot,
    const char *camera_key, WmSize source_resolution,
    WmPointF camera_offset_mm, const WmSpotlightOffset *spotlight_offsets,
    size_t spotlight_count, double beamwidth_deg, double min_range_m,
    double max_range_m, bool has_source_canvas_resolution,
    WmSize source_canvas_resolution);

/* start_point/current_point may be NULL (Python None); NULL prompt_text uses
 * "Drag a tracking box and release". */
#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_manual_track_selection(WindowManager *manager,
    WmFrame *frame, const WmPoint *start_point, const WmPoint *current_point,
    WmSize source_resolution, const char *prompt_text);

/* current_point may be NULL (Python None); NULL prompt_text uses
 * "Move cursor and left click to slew". */
#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_point_designation_overlay(WindowManager *manager,
    WmFrame *frame, const WmPoint *current_point, WmSize source_resolution,
    const char *prompt_text);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_text(WindowManager *manager, WmFrame *frame,
    const char *text, WmPoint anchor, const char *anchor_name,
    const char *font_role, int font_size, WmRgba color, double alpha);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_graticule(WindowManager *manager, WmFrame *frame,
    bool has_source_resolution, WmSize source_resolution);

#ifdef __cplusplus
extern "C"
#endif
bool window_manager_draw_heading_graticule(WindowManager *manager,
    WmFrame *frame, double heading_angle);

#endif

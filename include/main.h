#ifndef MAIN_DISPLAY_MAIN_H
#define MAIN_DISPLAY_MAIN_H

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdbool.h>

#include <stddef.h>

#include <stdint.h>

#include <stdio.h>

#include <stdlib.h>

#include <string.h>

#include <ctype.h>

#include <errno.h>

#include <math.h>

#include <time.h>

#define MAIN_APP_VERSION "0.1.18"

#define MAIN_STRING_CAPACITY 512U

#define MAIN_PATH_CAPACITY 1024U

#define MAIN_VALUE_CAPACITY 64U

#define MAIN_MAX_ROWS 64U

#define MAIN_MAX_CUES 256U

#define MAIN_MAX_ARTICLES 8U

#define MAIN_MAX_BCU_GROUPS 4U

#define MAIN_SOURCE_NOTICE_SEC 2.0

#define MAIN_SDI_CANVAS_WIDTH 2048

#define MAIN_SDI_CANVAS_HEIGHT 1080

#define MAIN_DEFAULT_OPEN_TIMEOUT_SEC 2.5

#define MAIN_DEFAULT_FRAME_TIMEOUT_SEC 2.0

#define MAIN_DEFAULT_RETRY_INTERVAL_SEC 1.0

#define MAIN_GBUTTON1_ID 82

#define MAIN_GBUTTON1_LED_ID 88

#define MAIN_GBUTTON3_ID 84

#define MAIN_GBUTTON3_LED_ID 90

typedef struct
{
    int id;
    int width;
    int height;
    int channels;
    size_t stride;
    const unsigned char *pixels;
} MainBgrImageView;

typedef struct
{
    int width;
    int height;
    size_t stride;
    unsigned char *pixels;
} MainBgrImage;

typedef struct
{
    const char *label;
    const char *target;
    const char *target_repr;
} MainVideoSource;

typedef struct
{
    bool low_latency;
    int buffer_size;
    int drain_grabs;
    bool threaded;
    bool grab_latest;
    double open_timeout_sec;
    double frame_timeout_sec;
    double frozen_frame_timeout_sec;
    int requested_width;
    int requested_height;
    const char *requested_fourcc;
} MainVideoOpenOptions;

typedef void *(*MainVideoOpenCallback)(void *context,
    const MainVideoSource *source, const MainVideoOpenOptions *options,
    char *error, size_t error_capacity);

typedef struct
{
    int v4l2_width;
    int v4l2_height;
    double open_timeout_sec;
    double frame_timeout_sec;
    double frozen_frame_timeout_sec;
    double retry_interval_sec;
    const char *v4l2_fourcc;
} MainVideoConfig;

typedef struct
{
    double x;
    double y;
} MainOffset;

typedef struct
{
    int width;
    int height;
} MainResolution;

typedef struct
{
    double x;
    double y;
} MainPointF;

typedef enum
{
    MAIN_VALUE_NULL,
    MAIN_VALUE_BOOL,
    MAIN_VALUE_NUMBER,
    MAIN_VALUE_STRING,
    MAIN_VALUE_OBJECT,
    MAIN_VALUE_ARRAY
} MainValueType;

typedef struct MainValue MainValue;

typedef struct
{
    const char *key;
    MainValue *value;
} MainObjectEntry;

struct MainValue
{
    MainValueType type;
    union
    {
        bool boolean;
        double number;
        const char *string;
        struct
        {
            MainObjectEntry *entries;
            size_t count;
        } object;
        struct
        {
            MainValue *items;
            size_t count;
        } array;
    } as;
};

typedef struct
{
    int tracker_track_cam_id;
    int thermal_ret_x;
    int thermal_ret_y;
    int low_light_ret_x;
    int low_light_ret_y;
    int day_ret_x;
    int day_ret_y;
    double thermal_fov_deg;
    double low_light_fov_deg;
    double day_fov_deg;
} MainTrackerSnapshot;

typedef struct
{
    const char *label;
    const char *value_path;
    const char *value_format;
} MainImuHudRow;

typedef struct
{
    const char *title;
    const MainImuHudRow *rows;
    size_t row_count;
} MainImuHudSectionConfig;

typedef struct
{
    char label[MAIN_STRING_CAPACITY];
    char value[MAIN_STRING_CAPACITY];
} MainImuHudRowValue;

typedef struct
{
    char title[MAIN_STRING_CAPACITY];
    MainImuHudRowValue rows[MAIN_MAX_ROWS];
    size_t row_count;
} MainImuHudSection;

typedef struct
{
    bool has_value;
    double value;
} MainOptionalDouble;

typedef struct
{
    const char *slot_label;
    const char *status;
} MainArticleStatus;

typedef struct
{
    MainArticleStatus articles[MAIN_MAX_ARTICLES];
    size_t article_count;
    const char *selected_article_location;
    const char *selected_article_status;
    int bcu_counts[MAIN_MAX_BCU_GROUPS];
    bool has_cce_snapshot;
    bool bcu_request;
    const char *fcs_requested_mode;
    const char *fcs_confirmed_mode;
} MainCceSnapshot;

typedef struct
{
    char label[16];
    char status[16];
} MainNamedStatus;

typedef struct
{
    MainNamedStatus article_statuses[MAIN_MAX_ARTICLES];
    size_t article_count;
    MainNamedStatus bcu_statuses[MAIN_MAX_BCU_GROUPS];
    size_t bcu_count;
} MainCceStatuses;

typedef struct
{
    int id;
    const char *name;
    int value;
    bool has_value;
} MainPanelInput;

typedef struct
{
    const MainPanelInput *inputs;
    size_t input_count;
} MainPanelSnapshot;

typedef struct
{
    double day_x;
    double day_y;
    double low_light_x;
    double low_light_y;
    double thermal_x;
    double thermal_y;
} MainCameraGeometryOffsets;

typedef struct
{
    double m1_x;
    double m1_y;
    double m2_x;
    double m2_y;
    double m3_x;
    double m3_y;
    double m4_x;
    double m4_y;
} MainSpotlightOffsets;

typedef struct
{
    bool heading_override_enabled;
    bool gps_override_enabled;
    double heading_deg;
    double latitude_deg;
    double longitude_deg;
    double altitude_m;
} MainNavigationOverride;

typedef struct
{
    const char *name;
    const char *state;
    const char *status;
} MainWcsLink;

typedef struct
{
    const MainWcsLink *links;
    size_t link_count;
    const char *control_tracking_status;
    const char *control_tracker_mode;
    const char *control_slew_source;
    bool control_motion_permitted;
    bool control_estop_active;
} MainWcsSnapshot;

typedef struct
{
    double bearing_deg;
    double tilt_deg;
    const char *squawk;
    const char *callsign;
    bool has_range_km;
    double range_km;
} MainAdsbAircraft;

typedef struct
{
    bool has_snapshot;
    const MainAdsbAircraft *aircraft;
    size_t aircraft_count;
} MainAdsbSnapshot;

typedef struct
{
    double remote_x;
    double remote_y;
    char squawk[MAIN_STRING_CAPACITY];
    char callsign[MAIN_STRING_CAPACITY];
    bool has_range_km;
    double range_km;
    int box_width_px;
    int box_height_px;
    double relative_azimuth_deg;
    double relative_altitude_deg;
} MainAdsbCue;

typedef struct
{
    double latitude_deg;
    double longitude_deg;
    double altitude_m;
    double course_deg;
    double speed_knots;
    double accuracy_m;
    int satellites_used;
} MainNavigationData;

typedef struct
{
    bool (*load_configuration)(void *context, char *error,
                               size_t error_capacity);
    bool (*initialize)(void *context, int argc, char **argv,
                       char *error, size_t error_capacity);
    bool (*step)(void *context, bool *should_quit,
                 char *error, size_t error_capacity);
    void (*shutdown)(void *context);
    void *context;
} MainRuntimeBackend;

#ifdef __cplusplus
extern "C"
#endif
double main_source_retry_backoff_sec(double configured_interval_sec);

#ifdef __cplusplus
extern "C"
#endif
bool main_key_is_f1(int key_code);

#ifdef __cplusplus
extern "C"
#endif
bool main_key_is_f3(int key_code);

#ifdef __cplusplus
extern "C"
#endif
bool main_key_is_menu(int key_code);

#ifdef __cplusplus
extern "C"
#endif
const char *main_resolve_active_camera_key(const char *source_label,
                                           const char *source_path);

#ifdef __cplusplus
extern "C"
#endif
const char *main_track_cam_id_to_camera_key(int track_cam_id);

#ifdef __cplusplus
extern "C"
#endif
int main_camera_key_to_track_cam_id(const char *camera_key);

#ifdef __cplusplus
extern "C"
#endif
int main_resolve_manual_track_cam_id(const char *camera_key);

#ifdef __cplusplus
extern "C"
#endif
const char *main_resolve_effective_camera_key(const char *source_label,
    const char *source_path, int tracker_track_cam_id,
    const char *previous_camera_key);

#ifdef __cplusplus
extern "C"
#endif
const char *main_resolve_coordinate_camera_key(const char *source_label,
    const char *source_path, const MainTrackerSnapshot *snapshot,
    const char *preferred_camera_key);

#ifdef __cplusplus
extern "C"
#endif
const char *main_resolve_tracker_camera_key_for_source(
    const char *source_label, const char *source_path, int track_cam_id,
    const char *fallback_camera_key);

#ifdef __cplusplus
extern "C"
#endif
bool main_get_active_camera_fov_deg(const MainTrackerSnapshot *snapshot,
    const char *camera_key, MainOptionalDouble *fov);

#ifdef __cplusplus
extern "C"
#endif
bool main_get_display_fov_deg(const MainTrackerSnapshot *snapshot,
    const char *camera_key, bool has_window_fov, double window_fov,
    double *display_fov);

#ifdef __cplusplus
extern "C"
#endif
bool main_get_reticle_center_for_camera(const MainTrackerSnapshot *snapshot,
    const char *camera_key, int *x, int *y);

#ifdef __cplusplus
extern "C"
#endif
bool main_get_remote_resolution_from_reticle(int reticle_x, int reticle_y,
    MainResolution fallback, MainResolution *resolution);

#ifdef __cplusplus
extern "C"
#endif
bool main_get_display_source_resolution(const char *source_label,
    const char *source_path, MainResolution fallback, MainResolution *out);

#ifdef __cplusplus
extern "C"
#endif
bool main_get_display_source_label(const char *source_label,
    const char *source_path, const MainTrackerSnapshot *snapshot,
    const char *preferred_camera_key, char *output, size_t capacity);

#ifdef __cplusplus
extern "C"
#endif
bool main_is_rtsp_source(const char *target);

#ifdef __cplusplus
extern "C"
#endif
const char *main_camera_key_to_display_name(const char *camera_key);

#ifdef __cplusplus
extern "C"
#endif
bool main_get_coordinate_resolution(const char *source_label,
    const char *source_path, const MainTrackerSnapshot *snapshot,
    const char *preferred_camera_key, MainResolution fallback,
    MainResolution *resolution);

#ifdef __cplusplus
extern "C"
#endif
bool main_make_source_key(const MainVideoSource *source, char *output,
                          size_t capacity);

#ifdef __cplusplus
extern "C"
#endif
bool main_video_open_options(const MainVideoSource *source,
    const MainVideoConfig *config, MainVideoOpenOptions *options);

#ifdef __cplusplus
extern "C"
#endif
bool main_configure_opencv_ui_backend(const char *platform_name,
                                      const char *configured_backend);

#ifdef __cplusplus
extern "C"
#endif
void *main_open_video_source(const MainVideoSource *source,
    const MainVideoConfig *config, MainVideoOpenCallback open_callback,
    void *context, char *error, size_t error_capacity);

#ifdef __cplusplus
extern "C"
#endif
double main_horizontal_to_vertical_fov_deg(double horizontal_fov_deg,
                                           MainResolution source);

#ifdef __cplusplus
extern "C"
#endif
bool main_project_adsb_target_to_frame(double target_bearing_deg,
    double target_tilt_deg, double heading_deg, double pitch_deg,
    double pan_deg, double tilt_deg, double mount_yaw_deg,
    double mount_pitch_deg, double horizontal_fov_deg,
    double vertical_fov_deg, MainResolution source_resolution,
    double *remote_x, double *remote_y, double *relative_azimuth_deg,
    double *relative_altitude_deg);

#ifdef __cplusplus
extern "C"
#endif
size_t main_build_adsb_cues(const MainAdsbSnapshot *snapshot,
    MainResolution source_resolution, double heading_deg, double pitch_deg,
    double pan_deg, double tilt_deg, double mount_yaw_deg,
    double mount_pitch_deg, double horizontal_fov_deg,
    double guard_margin_deg, int box_width_px, int box_height_px,
    MainAdsbCue *cues, size_t capacity);

#ifdef __cplusplus
extern "C"
#endif
const char *main_format_tracker_mode(int track_mode);

#ifdef __cplusplus
extern "C"
#endif
const char *main_format_tracker_type(int track_type);

#ifdef __cplusplus
extern "C"
#endif
bool main_first_numeric_path(const MainValue *mapping,
    const char *const *paths, size_t path_count, double default_value,
    double *result);

#ifdef __cplusplus
extern "C"
#endif
void main_value_free(MainValue *value);

#ifdef __cplusplus
extern "C"
#endif
bool main_apply_nav_override(const MainValue *snapshot,
    const MainNavigationOverride *config, MainValue **result,
    bool *result_is_owned);

#ifdef __cplusplus
extern "C"
#endif
bool main_format_imu_hud_value(const MainValue *value,
    const char *value_format, char *output, size_t capacity);

#ifdef __cplusplus
extern "C"
#endif
bool main_build_imu_hud_section(const MainValue *snapshot,
    const MainImuHudSectionConfig *config, MainImuHudSection *section);

#ifdef __cplusplus
extern "C"
#endif
bool main_build_cce_statuses(const MainCceSnapshot *snapshot, bool fresh,
                             MainCceStatuses *statuses);

#ifdef __cplusplus
extern "C"
#endif
bool main_should_start_bcu_puncture_timer(
    const MainCceStatuses *previous, const MainCceStatuses *current,
    bool has_previous_bcu_request, bool previous_bcu_request,
    bool current_bcu_request);

#ifdef __cplusplus
extern "C"
#endif
size_t main_articles_activated_from_avl(const MainCceStatuses *previous,
    const MainCceStatuses *current, char (*labels)[16], size_t capacity);

#ifdef __cplusplus
extern "C"
#endif
bool main_get_camera_offset_mm(const MainCameraGeometryOffsets *config,
    const char *camera_key, double *x, double *y);

#ifdef __cplusplus
extern "C"
#endif
bool main_get_spotlight_offset_mm(const MainSpotlightOffsets *config,
    const char *offset_key, double *x, double *y);

#ifdef __cplusplus
extern "C"
#endif
bool main_get_selected_article_reticle_offset_mm(
    const MainSpotlightOffsets *config, const char *selected_article_label,
    double *x, double *y);

#ifdef __cplusplus
extern "C"
#endif
bool main_panel_input_active(const MainPanelSnapshot *snapshot,
                             const char *name);

#ifdef __cplusplus
extern "C"
#endif
const char *main_panel_skr_tgt_spd(const MainPanelSnapshot *snapshot);

#ifdef __cplusplus
extern "C"
#endif
const char *main_panel_skr_chase(const MainPanelSnapshot *snapshot);

#ifdef __cplusplus
extern "C"
#endif
const char *main_panel_skr_heat_fil(const MainPanelSnapshot *snapshot);

#ifdef __cplusplus
extern "C"
#endif
const char *main_panel_engagement_status(const MainPanelSnapshot *snapshot);

#ifdef __cplusplus
extern "C"
#endif
const char *main_panel_launch_status(const MainPanelSnapshot *snapshot);

#ifdef __cplusplus
extern "C"
#endif
const char *main_engagement_status_from_cce(const MainCceSnapshot *snapshot,
    bool fresh, bool *requested_unconfirmed);

#ifdef __cplusplus
extern "C"
#endif
bool main_wcs_link_state_ok(const MainWcsSnapshot *snapshot,
    const char *link_name, bool *has_state);

#ifdef __cplusplus
extern "C"
#endif
const char *main_tracking_status_from_wcs(const char *tracker_mode,
    bool estop_active, bool motion_permitted);

#ifdef __cplusplus
extern "C"
#endif
const char *main_resolved_tracking_status_from_wcs(
    const MainWcsSnapshot *snapshot);

#ifdef __cplusplus
extern "C"
#endif
bool main_wcs_status_link_ok(const MainWcsSnapshot *snapshot, bool fresh);

#ifdef __cplusplus
extern "C"
#endif
bool main_wcs_drive_tracking_active(const MainWcsSnapshot *snapshot,
                                     bool fresh);

#ifdef __cplusplus
extern "C"
#endif
void main_free_video_unavailable_frame(MainBgrImage *frame);

#ifdef __cplusplus
extern "C"
#endif
bool main_build_video_unavailable_frame(int width, int height,
    const char *title, const char *const *detail_lines, size_t detail_count,
    const MainBgrImageView *background, MainBgrImage *frame);

#ifdef __cplusplus
extern "C"
#endif
int main_run_runtime_backend(const MainRuntimeBackend *backend,
                             int argc, char **argv);

#ifdef __cplusplus
extern "C"
#endif
const char *main_format_detection_mode(int detection_mode);

/* ------------------------------------------------------------------------
 * Independent video and telemetry diagnostic services.
 *
 * Owns the video session and the camera/IMU/drive/panel/radar/ADS-B
 * receivers, each on its own worker thread.  Consumers only receive copied,
 * read-only snapshots.  Nothing here feeds tracking control, cueing, external
 * track commands, weapon status links or actuators; WCS/CCE receivers,
 * tracker-control and missile modules are deliberately not started.
 * ------------------------------------------------------------------------ */
#include "config_loader.h"
#include "video_manager.h"
#include "adsb_tracker.h"

#define MAIN_DIAG_MAX_TRACKS 10U
#define MAIN_DIAG_MAX_PANEL_INPUTS 16U
#define MAIN_DIAG_TEXT 96U

typedef struct MainServices MainServices;

typedef enum
{
    MAIN_LINK_DISABLED,  /* turned off in configuration */
    MAIN_LINK_ERROR,     /* service failed to start or reports an error */
    MAIN_LINK_NO_DATA,   /* running, nothing received yet */
    MAIN_LINK_STALE,     /* data older than its staleness limit */
    MAIN_LINK_OK
} MainLinkState;

typedef struct
{
    MainLinkState state;
    double age_sec;              /* < 0: never received */
    uint64_t rx_count;
    uint64_t error_count;
    char detail[MAIN_DIAG_TEXT];
} MainLinkHealth;

typedef struct
{
    char id[32];
    char label[32];
    bool has_range;
    double range_km;
    double bearing_deg;
    bool has_altitude;
    double altitude_m;
    double age_sec;
    bool stale;
} MainDiagTrack;

typedef struct
{
    char name[32];
    int id;
    int value;
} MainDiagPanelInput;

#define MAIN_DIAG_IMU_HUD_ROWS 8U

/* One bottom-strip IMU section: title plus formatted label/value rows. */
typedef struct
{
    char title[32];
    size_t row_count;
    char labels[MAIN_DIAG_IMU_HUD_ROWS][32];
    char values[MAIN_DIAG_IMU_HUD_ROWS][32];
} MainDiagImuHud;

typedef struct
{
    double wall_time;            /* CLOCK_REALTIME s of this snapshot */
    VmSessionStatus video;

    MainLinkHealth camera, imu, drive, panel, radar, adsb;

    bool camera_valid;           /* fresh camera telemetry values below */
    double camera_pan_deg, camera_tilt_deg, camera_lrf_range_m;
    double camera_day_fov_deg, camera_low_light_fov_deg, camera_thermal_fov_deg;

    bool imu_valid;
    bool imu_has_attitude;
    double imu_roll_deg, imu_pitch_deg, imu_heading_deg;
    bool imu_has_position;
    double imu_lat_deg, imu_lon_deg, imu_alt_m;
    /* [imu_hud] primary / secondary (MOTION, NAV): main.py
     * _build_imu_hud_section() of the nav-overridden IMU snapshot.  Like
     * main.py they keep the last received values; no staleness applied. */
    MainDiagImuHud imu_hud[2];

    /* main.py _build_cce_article_statuses() / _build_cce_bcu_statuses():
     * NONE / "----" unless the CCE status is fresh. */
    MainCceStatuses cce_statuses;
    bool cce_fresh, cce_bcu_request;
    /* SKR: _panel_skr_tgt_spd / _chase / _heat_fil of the panel inputs. */
    char skr_tgt_spd[8], skr_chase[8], skr_heat_fil[8];
    /* Gap status pills: _engagement_status_from_cce() (CMBT blinks while
     * COMBAT is requested but unconfirmed) and _panel_launch_status(). */
    char engagement_status[8], launch_status[8];
    bool engagement_blink;

    /* WCS status ([wcs_status_receive]), as main.py uses it: TRACKING
     * STATUS / PROFILE ("NA" / "--" unless fresh), the WCS link pill, the
     * drive link override from links.drive_telemetry, and drive tracking
     * (tracker box colour). */
    MainLinkHealth wcs, cce;
    bool wcs_fresh, wcs_link_ok, wcs_drive_tracking_active;
    bool wcs_has_drive_link, wcs_drive_link_ok;
    char wcs_tracking_status[24], wcs_tracking_profile[32];

    /* Tracker telemetry publish ([tracker_telemetry_publish]): rx_count is
     * datagrams sent, error_count failed sends. */
    MainLinkHealth tracker_publish;
    uint64_t tracker_publish_processed;

    /* Joystick drop listener ([joystick_drop]); main.py has no display use. */
    MainLinkHealth joystick;
    size_t joystick_button_count;
    char joystick_pressed[96];   /* pressed button indices, e.g. "5 7" */

    bool drive_valid;
    double drive_pan_deg, drive_tilt_deg;

    size_t panel_input_count;    /* total inputs reported */
    size_t panel_active_count;   /* inputs with non-zero value */
    MainDiagPanelInput panel_inputs[MAIN_DIAG_MAX_PANEL_INPUTS];
    size_t panel_listed;

    bool own_position_configured; /* nav_override GPS used for ranges */
    MainDiagTrack radar_tracks[MAIN_DIAG_MAX_TRACKS];
    size_t radar_listed, radar_total;
    MainDiagTrack adsb_tracks[MAIN_DIAG_MAX_TRACKS];
    size_t adsb_listed, adsb_total;
} MainDiagnostics;

#ifdef __cplusplus
extern "C"
#endif
const char *main_link_state_name(MainLinkState state);

/* Opens logging and prepares (but does not start) all services. */
#ifdef __cplusplus
extern "C"
#endif
MainServices *main_services_create(const AppConfig *config,
                                   char *error, size_t error_capacity);

/* Starts workers.  Fatal failures roll back everything already started;
 * individual receivers that cannot start are reported as MAIN_LINK_ERROR. */
#ifdef __cplusplus
extern "C"
#endif
bool main_services_start(MainServices *services,
                         char *error, size_t error_capacity);

/* Main-thread housekeeping: merges local camera scan results, applies the
 * internal-camera default.  Cheap; call from the UI timer. */
#ifdef __cplusplus
extern "C"
#endif
void main_services_poll(MainServices *services);

#ifdef __cplusplus
extern "C"
#endif
void main_services_snapshot(MainServices *services, MainDiagnostics *out);

#ifdef __cplusplus
extern "C"
#endif
bool main_services_select_video_source(MainServices *services, int index);

/* Panel input by id is non-zero (main.py panel_snapshot.inputs_by_id). */
#ifdef __cplusplus
extern "C"
#endif
bool main_services_panel_input_pressed(MainServices *services, int id);

/* panel_io.pulse_led(): LED on, then off after duration_ms. */
#ifdef __cplusplus
extern "C"
#endif
bool main_services_pulse_panel_led(MainServices *services, int led_id,
                                   const char *name, int duration_ms);

/* Newest frame (reference held by caller; release with
 * vm_shared_frame_unref) or NULL. */
#ifdef __cplusplus
extern "C"
#endif
VmSharedFrame *main_services_acquire_frame(MainServices *services);

/* Copies source labels; returns the count.  *generation changes whenever
 * the list changes (e.g. local cameras discovered). */
#ifdef __cplusplus
extern "C"
#endif
size_t main_services_video_sources(MainServices *services,
    char (*labels)[VM_NAME_CAPACITY], size_t capacity, uint64_t *generation);

/* ADS-B PPI scope laid out for a width x height surface (independent ADS-B
 * view; radar is never merged in).  False when ADS-B is disabled or not
 * running.  Free with AdsbPpiScene_destroy(). */
#ifdef __cplusplus
extern "C"
#endif
bool main_services_adsb_ppi_scene(MainServices *services, int width, int height,
                                  AdsbPpiScene *scene);

/* True when source `index` was found by the local camera scan (not from
 * config.ini); the in-frame menu groups sources by origin like main.py. */
#ifdef __cplusplus
extern "C"
#endif
bool main_services_video_source_is_local(MainServices *services, size_t index);

/* Target path of source `index` (main.py current_source_path), "" when the
 * source is a device index.  False when index is out of range. */
#ifdef __cplusplus
extern "C"
#endif
bool main_services_video_source_path(MainServices *services, size_t index,
                                     char *output, size_t capacity);

/* Display fields of camera telemetry, as main.py reads
 * telemetry.get_tracker_snapshot() each frame: once older than
 * [tracker_output] stale_after_ms the box and reticle are cleared, while FOVs
 * and LRF range keep their last values. */
typedef struct
{
    bool received;               /* a datagram has been accepted */
    double updated_ms;           /* wall-clock ms of the last datagram */
    bool active;
    int camera_id, track_cam_id, track_mode, track_type, detection_mode;
    int tracker_ret_x, tracker_ret_y, tracker_bb_w, tracker_bb_h;
    int thermal_ret_x, thermal_ret_y;
    int low_light_ret_x, low_light_ret_y;
    int day_ret_x, day_ret_y;
    double thermal_fov_deg, low_light_fov_deg, day_fov_deg;
    double lrf_range_m;
} MainCameraTracker;

/* False (and *out zeroed) when the camera receiver is not running. */
#ifdef __cplusplus
extern "C"
#endif
bool main_services_camera_tracker(MainServices *services,
                                  MainCameraTracker *out);

/* Stops every worker in reverse start order (idempotent). */
#ifdef __cplusplus
extern "C"
#endif
void main_services_stop(MainServices *services);

#ifdef __cplusplus
extern "C"
#endif
void main_services_destroy(MainServices *services);

#endif

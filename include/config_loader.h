#ifndef MAIN_DISPLAY_CONFIG_LOADER_H
#define MAIN_DISPLAY_CONFIG_LOADER_H

#include <stdbool.h>

#include <stddef.h>

#include <stdio.h>

#include <stdlib.h>

#include <string.h>

#include <stdint.h>

#include <ctype.h>

#include <errno.h>

#include <limits.h>

#include <math.h>

#define MAX_INI_OPTIONS 512

#define MAX_INI_SECTION 64

#define MAX_INI_KEY 128

#define MAX_INI_VALUE 4096

/* Maximum distinct [sections] tracked in one file. */
#define MAX_INI_SECTIONS 64

/* Capacity of VideoSettings.source_labels / source_paths.  A configured
 * list longer than this is reported as a load error (never truncated). */
#define APP_CONFIG_MAX_VIDEO_SOURCES 16

typedef struct
{
    bool console_debug;
    char version[64];
} AppSettings;

typedef struct
{
    bool fullscreen;
    int background_blue, background_green, background_red;
    int text_blue, text_green, text_red;
    double font_scale;
    int font_thickness;
    char startup_message[256];
    char background_image[1024];
    char mockup_image[1024];
    char display_mode[32];
    char font_directory[1024];
    char menu_style[16];   /* canvas (in-frame, main.py layout) | gtk (popup) */
} GuiSettings;

typedef struct
{
    int frame_width;
    int frame_height;
    double fov_horizontal;
    double fov_vertical;
    char branding_text[256];
    char branding_Slogan[256];
    char linux_opencv_ui_backend[64];
    bool highgui_mouse_bindings;
    bool show_tracker_telemetry;
    bool show_imu_gps;
    bool artificial_horizon_enabled;
    bool star_field_enabled;
    bool adsb_overlay_enabled;
    bool adsb_cue_overlay_enabled;
    bool radar_cue_overlay_enabled;
    bool hud_adaptive_text_contrast;
    bool hud_text_outline_enabled;
    char graticule_modes[8][256];
    size_t graticule_mode_count;
    char default_graticule_mode[256];
    double status_blink_hz;
    double ui_poll_interval_sec;
} WindowSettings;

typedef struct 
{
    char udp_ip[256];
    int udp_port;
    bool invert_pan_axis;
    bool invert_tilt_axis;
    double mount_yaw_deg;
    double mount_pitch_deg;
    double alpha;
    double udp_timeout;
    int udp_bufsize;
    double adsb_guard_deg;
    int lost_frame_threshold;
}TrackerSettings;

typedef struct 
{
    double retry_interval_sec;
    double open_timeout_sec;
    double frame_timeout_sec;
    double frozen_frame_timeout_sec;
    double internal_enumeration_wait_sec;
    char default_source[256];
    int default_source_index;
    int internal_source_index;
    char internal_source_name[256];
    int v4l2_width;
    int v4l2_height;
    int sdi_canvas_width;
    int sdi_canvas_height;
    char v4l2_fourcc[256];
    char source_labels[APP_CONFIG_MAX_VIDEO_SOURCES][256];
    char source_paths[APP_CONFIG_MAX_VIDEO_SOURCES][256];
    size_t source_count;
    /* After a stream failure on a non-RTSP, non-SDI source, try the next
     * ready source (main.py behaviour).  [video] auto_fallback, default true. */
    bool auto_fallback;
}VideoSettings;

/* [logging] */
typedef struct
{
    char directory[1024];           /* log files; relative to the working dir */
    char fallback_directory[1024];  /* used when directory is unusable; "" = $TMPDIR/main_display_logs */
    char level[16];                 /* debug|info|warning|error|critical */
} LoggingSettings;

/* [diagnostics]: independent, read-only video/telemetry monitoring. */
typedef struct
{
    bool enabled;                   /* start live services at GUI startup */
    int imu_staleness_ms;           /* IMU link freshness window */
    int drive_staleness_ms;         /* drive link freshness window (main.py: 2000) */
    double radar_staleness_sec;     /* 0 = max(2, 2 x radar.request_timeout_sec) */
    double adsb_staleness_sec;      /* 0 = adsb.max_track_age_sec */
    int video_poll_interval_ms;     /* GUI check for a newer video frame */
    double source_notice_sec;       /* source-name banner after switching */
    char default_view[16];          /* off|sensors|radar|adsb */
    bool show_status_band;          /* labelled link badges + bottom-band values */
} DiagnosticsSettings;

typedef struct 
{
    int initial_states[32];
    size_t initial_state_count;
    int led_total;
    double led_update_interval;
    bool led_enabled;
} MissileSettings;

typedef struct 
{
    char group_ip[256];
    int port ;
    char iface[256];
}CameraTelemetrySettings;

typedef struct 
{
    double day_offset_mm[2];
    double low_light_offset_mm[2];
    double thermal_offset_mm[2];
}CameraGeometrySettings;

typedef struct 
{
    double beamwidth_deg;
    double min_range_m;
    double max_range_m;
    double m1_offset_mm[2];
    double m2_offset_mm[2];
    double m3_offset_mm[2];
    double m4_offset_mm[2];

}SpotLightSettings;

typedef struct 
{
    char group_ip[256];
    int port ;
    char iface [256];
}DriveTelemetrySettings;

typedef struct 
{
    char group_ip[256];
    int port ;
    char iface [256];   
}ImuTelemetrySettings;

typedef struct 
{
    char label[256];
    char value_path[256];
    char value_format[256];
}ImuHudRowSettings;

typedef struct 
{
    char title[256];
    ImuHudRowSettings rows[32];
    size_t row_count;
}ImuHudSectionSettings;

typedef struct 
{
    ImuHudSectionSettings primary;
    ImuHudSectionSettings secondary;
}ImuHudSettings;

typedef struct 
{
 bool heading_override_enabled;
 double heading_deg;
 bool gps_override_enabled;
 double lat ;
 double lon ;
 double alt_m;
}NavOverrideSettings;

typedef struct 
{
    bool enabled;
    char group_ip[256];
    int port ;
    int ttl ;
    char iface [256];
}ExternalTrackSettings ;

typedef struct 
{
    bool enabled;
    char udp_host[256];
    int udp_port ;
    double max_track_age_sec;
    double max_radius_km;
    double display_smoothing_sec;
    double display_prediction_hold_sec;
    double display_drop_after_sec;
    char geometry_mode[256];
    bool altitude_shim_enabled;
    double qnh_hpa;
    double baro_bias_ft;
    double geoid_sep_m;
    double clamp_ft_min;
    double clamp_ft_max;
    bool ppi_north_up ;
    int ppi_center_x ;
    int ppi_center_y ;
    double ppi_radius_km ;
    double ppi_pixels_per_km ;
    int ppi_diameter_px ;
    double ppi_opacity ;
    int ppi_ring_count  ;
    bool ppi_show_labels ;
    bool cue_enabled ;
    double cue_guard_margin_deg  ;
    int cue_box_width_px ;
    int cue_box_height_px ;
}AdsbSettings;

typedef struct
{
    bool enabled;
    char group_ip[256];
    int port;
    char iface[256];
    int staleness_ms;
} TargetGeneratorSettings;

typedef struct 
{
    bool enabled;
    char host[256];
    int port ;
    char path[256];
    double poll_interval_sec ;
    double request_timeout_sec ;
    double max_track_age_sec;
    double max_radius_km ;
    char altitude_reference[256];
    double display_smoothing_sec ;
    double display_prediction_hold_sec ;
    double display_drop_after_sec  ;
}RadarSettings;

typedef struct 
{
    char group_ip[256];
    int port ;
    char iface [256];
    int staleness_ms ;
}PanelIoSettings;

typedef struct 
{
    bool enabled ;
    char group_ip[256];
    int port ;
    int ttl ;
    char iface [256];
    bool loopback ;
    double period_sec ;
}TrackerTelemetryPublishSettings;

typedef struct
{
    char jitter_reduction_mode[64];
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

typedef struct 
{
    int default_box_width_px ;
    int default_box_height_px ;
}ManualTrackSettings;

typedef struct 
{
    bool enabled ;
    char group_ip[256];
    int port ;
    char iface [256];
    int staleness_ms ;
}WcsStatusReceiveSettings;

typedef struct 
{
    bool enabled ;
    char group_ip[256];
    int port ;
    char iface [256];
    int staleness_ms ;
    int bcu_request_flash_period_ms ;
}CceStatusReceiveSettings;

/* Joystick drop button listener (modules/joystick_drop_listener.py defaults). */
typedef struct
{
    bool enabled;
    char group_ip[256];
    int port;
    char iface[256];
    int staleness_ms;
}JoystickDropSettings;

typedef struct 
{
    bool first_left ;
    bool first_right ;
    bool second_left ;
    bool second_right ;
}UlmSettings;

typedef struct 
{
    bool iers_auto_max_age_has_value;
    double iers_auto_max_age_days;
}AstropySettings;

typedef struct 
{
    AppSettings app;
    GuiSettings gui;
    WindowSettings window;
    TrackerSettings tracker;
    VideoSettings video;
    MissileSettings missile;
    CameraTelemetrySettings camera_telemetry;
    CameraGeometrySettings camera_geometry;
    SpotLightSettings spot_light;
    DriveTelemetrySettings drive_telemetry;
    ImuTelemetrySettings imu_telemetry;
    ImuHudSettings imu_hud;
    NavOverrideSettings nav_override;
    ExternalTrackSettings external_track;
    AdsbSettings adsb;
    TargetGeneratorSettings target_generator;
    RadarSettings radar;
    PanelIoSettings panel_io;
    TrackerTelemetryPublishSettings tracker_telemetry_publish;
    TrackerOutputSettings tracker_output;
    ManualTrackSettings manual_track;
    WcsStatusReceiveSettings wcs_status_receive;
    CceStatusReceiveSettings cce_status_receive;
    JoystickDropSettings joystick_drop;
    UlmSettings ulm;
    AstropySettings astropy;
    LoggingSettings logging;
    DiagnosticsSettings diagnostics;
}AppConfig;

typedef struct
{
    bool has_value;
    double value;
} OptionalFloat;

typedef struct 
{
    AppConfig config;
    bool success;
    char error[256];
} loadconfig;

typedef struct
{
    char section[MAX_INI_SECTION];
    char key[MAX_INI_KEY];
    char value[MAX_INI_VALUE];
} IniOption;

typedef struct
{
    IniOption options[MAX_INI_OPTIONS];
    size_t count;
    size_t line_number;
    char error[256];
    /* Section headers seen (including empty sections). */
    char sections[MAX_INI_SECTIONS][MAX_INI_SECTION];
    size_t section_count;
} IniConfig;

#ifdef __cplusplus
extern "C"
#endif
const char *app_config_path(void);

#ifdef __cplusplus
extern "C"
#endif
bool app_resource_path(const char *path, char *output, size_t capacity);

#ifdef __cplusplus
extern "C"
#endif
const AppConfig *app_config_current(void);

#ifdef __cplusplus
extern "C"
#endif
AppSettings app_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
WindowSettings window_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
TrackerSettings tracker_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
VideoSettings video_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
MissileSettings missile_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
CameraTelemetrySettings camera_telemetry_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
CameraGeometrySettings camera_geometry_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
SpotLightSettings spot_light_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
DriveTelemetrySettings drive_telemetry_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
ImuTelemetrySettings imu_telemetry_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
ImuHudRowSettings imu_hud_row_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
ImuHudSectionSettings imu_hud_section_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
ImuHudSettings imu_hud_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
NavOverrideSettings nav_override_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
ExternalTrackSettings external_track_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
TrackerOutputSettings tracker_output_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
AdsbSettings adsb_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
RadarSettings radar_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
PanelIoSettings panel_io_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
TrackerTelemetryPublishSettings tracker_telemetry_publish_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
ManualTrackSettings manual_track_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
WcsStatusReceiveSettings wcs_status_receive_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
CceStatusReceiveSettings cce_status_receive_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
JoystickDropSettings joystick_drop_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
UlmSettings ulm_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
AstropySettings astropy_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
LoggingSettings logging_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
DiagnosticsSettings diagnostics_settings_init(void);

#ifdef __cplusplus
extern "C"
#endif
AppConfig app_config_init(void);

#ifdef __cplusplus
extern "C"
#endif
OptionalFloat parse_optional_float( const char *value, bool has_input,OptionalFloat fallback);

#ifdef __cplusplus
extern "C"
#endif
loadconfig load_app_config(const char *path);

/* Defaults for the C-only [gui] section. */
#ifdef __cplusplus
extern "C"
#endif
GuiSettings gui_settings_init(void);

/*
 * Range/format checks on a loaded configuration.  Returns true when the
 * configuration is usable; otherwise writes the first problem found
 * ("[section] key: reason") into error and returns false.  Checks video
 * timeouts and sources, telemetry ports (1-65535), multicast group and
 * interface IPv4 syntax, staleness values, ADS-B and radar ports,
 * intervals and timeouts, plus a few display sanity checks.
 */
#ifdef __cplusplus
extern "C"
#endif
bool app_config_validate(const AppConfig *config, char *error,
                         size_t capacity);

#endif

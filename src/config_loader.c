
#include "config_loader.h"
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
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>

static AppConfig current_config;
static bool current_config_valid;

const AppConfig *app_config_current(void)
{
    return current_config_valid ? &current_config : NULL;
}

const char *app_config_path(void)
{
    const char *path = getenv("MAIN_DISPLAY_CONFIG");
    const char *relative = "config/config.ini";
    static char resolved[MAX_INI_VALUE];
    char executable[MAX_INI_VALUE];
    if (path != NULL && path[0] != '\0') return path;
    if (access(relative, R_OK) == 0) return relative;
    ssize_t length = readlink("/proc/self/exe", executable, sizeof(executable) - 1);
    if (length > 0 && (size_t)length < sizeof(executable) - 1) {
        executable[length] = '\0';
        char *separator = strrchr(executable, '/');
        if (separator != NULL) {
            *separator = '\0';
            int written = snprintf(resolved, sizeof(resolved), "%s/../%s", executable, relative);
            if (written > 0 && (size_t)written < sizeof(resolved) && access(resolved, R_OK) == 0)
                return resolved;
            written = snprintf(resolved, sizeof(resolved), "%s/../share/main-display/%s", executable, relative);
            if (written > 0 && (size_t)written < sizeof(resolved) && access(resolved, R_OK) == 0)
                return resolved;
        }
    }
    return relative;
}

bool app_resource_path(const char *path, char *output, size_t capacity)
{
    char directory[MAX_INI_VALUE];
    char executable[MAX_INI_VALUE];
    if (path == NULL || path[0] == '\0' || output == NULL || capacity == 0)
        return false;
    int written = snprintf(output, capacity, "%s", path);
    if (written > 0 && (size_t)written < capacity && access(output, R_OK) == 0)
        return true;
    if (path[0] == '/') return false;
    written = snprintf(directory, sizeof(directory), "%s", app_config_path());
    if (written > 0 && (size_t)written < sizeof(directory)) {
        char *separator = strrchr(directory, '/');
        if (separator) *separator = '\0';
        else (void)snprintf(directory, sizeof(directory), ".");
        written = snprintf(output, capacity, "%s/%s", directory, path);
        if (written > 0 && (size_t)written < capacity && access(output, R_OK) == 0)
            return true;
        written = snprintf(output, capacity, "%s/../%s", directory, path);
        if (written > 0 && (size_t)written < capacity && access(output, R_OK) == 0)
            return true;
    }
    ssize_t length = readlink("/proc/self/exe", executable, sizeof(executable) - 1);
    if (length > 0 && (size_t)length < sizeof(executable) - 1) {
        executable[length] = '\0';
        char *separator = strrchr(executable, '/');
        if (separator) {
            *separator = '\0';
            written = snprintf(output, capacity, "%s/../share/main-display/%s", executable, path);
            if (written > 0 && (size_t)written < capacity && access(output, R_OK) == 0)
                return true;
        }
    }
    (void)snprintf(output, capacity, "%s", path);
    return false;
}

/* ------------------------------------------------------------------
 * Defaults.  Values mirror the dataclass defaults in config_loader.py
 * (and tracker_measurement.py for TrackerOutputSettings).  Fields that
 * exist only in the C port ([app] version, [gui], linux_opencv_ui_backend,
 * sdi_canvas_*) use the values of the shipped config/config.ini.
 * ------------------------------------------------------------------ */

static void copy_default(char *target, size_t capacity, const char *value)
{
    (void)snprintf(target, capacity, "%s", value);
}

#define SET_TEXT(field, value) copy_default(field, sizeof(field), value)

AppSettings app_settings_init(void)
{
    AppSettings settings = {0};
    settings.console_debug = false;
    SET_TEXT(settings.version, "unknown");
    return settings;
}

GuiSettings gui_settings_init(void)
{
    GuiSettings settings = {0};
    settings.fullscreen = false;
    settings.background_blue = 14;
    settings.background_green = 12;
    settings.background_red = 10;
    settings.text_blue = 235;
    settings.text_green = 235;
    settings.text_red = 235;
    settings.font_scale = 0.8;
    settings.font_thickness = 2;
    SET_TEXT(settings.startup_message,
             "Display ready - live runtime modules are not connected");
    SET_TEXT(settings.background_image, "assets/background.png");
    SET_TEXT(settings.mockup_image, "assets/mockup.png");
    SET_TEXT(settings.display_mode, "hud");
    SET_TEXT(settings.font_directory, "assets/fonts");
    SET_TEXT(settings.menu_style, "canvas");
    return settings;
}

WindowSettings window_settings_init(void)
{
    static const char *const modes[] = {
        "Horizontal", "Vertical", "Both", "Crosshair", "CircleCrosshair",
        "Blank"
    };
    WindowSettings settings = {0};
    size_t index;
    settings.frame_width = 1920;
    settings.frame_height = 1080;
    settings.fov_horizontal = 83.1;
    settings.fov_vertical = 53.0;
    SET_TEXT(settings.branding_text, "CROSSHAIR");
    SET_TEXT(settings.branding_Slogan, "AIR DEFENCE SYSTEM");
    SET_TEXT(settings.linux_opencv_ui_backend, "auto");
    settings.highgui_mouse_bindings = true;
    settings.show_tracker_telemetry = true;
    settings.show_imu_gps = true;
    settings.artificial_horizon_enabled = false;
    settings.star_field_enabled = false;
    settings.adsb_overlay_enabled = false;
    settings.adsb_cue_overlay_enabled = true;
    settings.radar_cue_overlay_enabled = true;
    settings.hud_adaptive_text_contrast = true;
    settings.hud_text_outline_enabled = false;
    for (index = 0; index < sizeof(modes) / sizeof(modes[0]); ++index)
        SET_TEXT(settings.graticule_modes[index], modes[index]);
    settings.graticule_mode_count = sizeof(modes) / sizeof(modes[0]);
    SET_TEXT(settings.default_graticule_mode, "Blank");
    settings.status_blink_hz = 2.0;
    settings.ui_poll_interval_sec = 0.10;
    return settings;
}

TrackerSettings tracker_settings_init(void)
{
    TrackerSettings settings = {0};
    SET_TEXT(settings.udp_ip, "0.0.0.0");
    settings.udp_port = 5005;
    settings.invert_pan_axis = false;
    settings.invert_tilt_axis = true;
    settings.mount_yaw_deg = 0.0;
    settings.mount_pitch_deg = 0.0;
    settings.alpha = 0.3;
    settings.udp_timeout = 0.5;
    settings.udp_bufsize = 1024;
    settings.adsb_guard_deg = 2.0;
    settings.lost_frame_threshold = 100;
    return settings;
}

VideoSettings video_settings_init(void)
{
    static const char *const labels[] = {
        "SDI", "RTSP:LOW_LIGHT", "RTSP:DAY", "RTSP:THERMAL"
    };
    static const char *const paths[] = {
        "/dev/video0",
        "rtsp://192.168.1.103:554/day1",
        "rtsp://192.168.1.103:554/day2",
        "rtsp://192.168.1.103:554/thermal"
    };
    VideoSettings settings = {0};
    size_t index;
    settings.retry_interval_sec = 5.0;
    settings.open_timeout_sec = 10.0;
    settings.frame_timeout_sec = 2.0;
    settings.frozen_frame_timeout_sec = 3.0;
    settings.internal_enumeration_wait_sec = 5.0;
    settings.default_source[0] = '\0';
    settings.default_source_index = 0;
    settings.internal_source_index = -1;
    settings.internal_source_name[0] = '\0';
    settings.v4l2_width = 0;
    settings.v4l2_height = 0;
    settings.sdi_canvas_width = 2048;
    settings.sdi_canvas_height = 1080;
    settings.auto_fallback = true;
    settings.v4l2_fourcc[0] = '\0';
    for (index = 0; index < sizeof(labels) / sizeof(labels[0]); ++index)
    {
        SET_TEXT(settings.source_labels[index], labels[index]);
        SET_TEXT(settings.source_paths[index], paths[index]);
    }
    settings.source_count = sizeof(labels) / sizeof(labels[0]);
    return settings;
}

MissileSettings missile_settings_init(void)
{
    MissileSettings settings = {0};
    settings.initial_states[0] = 0;
    settings.initial_states[1] = 1;
    settings.initial_states[2] = 2;
    settings.initial_states[3] = 5;
    settings.initial_state_count = 4;
    settings.led_total = 30;
    settings.led_update_interval = 1.0;
    settings.led_enabled = true;
    return settings;
}

CameraTelemetrySettings camera_telemetry_settings_init(void)
{
    CameraTelemetrySettings settings = {0};
    SET_TEXT(settings.group_ip, "239.255.2.4");
    settings.port = 50104;
    return settings;
}

CameraGeometrySettings camera_geometry_settings_init(void)
{
    return (CameraGeometrySettings){{0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}};
}

SpotLightSettings spot_light_settings_init(void)
{
    SpotLightSettings settings = {0};
    settings.beamwidth_deg = 1.0;
    settings.min_range_m = 100.0;
    settings.max_range_m = 10000.0;
    settings.m1_offset_mm[0] = 220.0;
    settings.m1_offset_mm[1] = 70.0;
    settings.m2_offset_mm[0] = -220.0;
    settings.m2_offset_mm[1] = 70.0;
    settings.m3_offset_mm[0] = 220.0;
    settings.m3_offset_mm[1] = -70.0;
    settings.m4_offset_mm[0] = -220.0;
    settings.m4_offset_mm[1] = -70.0;
    return settings;
}

DriveTelemetrySettings drive_telemetry_settings_init(void)
{
    DriveTelemetrySettings settings = {0};
    SET_TEXT(settings.group_ip, "239.255.0.1");
    settings.port = 50100;
    return settings;
}

ImuTelemetrySettings imu_telemetry_settings_init(void)
{
    ImuTelemetrySettings settings = {0};
    SET_TEXT(settings.group_ip, "239.255.0.2");
    settings.port = 50000;
    return settings;
}

static ImuHudRowSettings imu_hud_row(const char *label, const char *path,
                                     const char *format)
{
    ImuHudRowSettings row = {0};
    SET_TEXT(row.label, label);
    SET_TEXT(row.value_path, path);
    SET_TEXT(row.value_format, format);
    return row;
}

ImuHudRowSettings imu_hud_row_settings_init(void)
{
    return imu_hud_row("ROLL", "nav_para1.euler_deg.0", "signed_deg");
}

ImuHudSectionSettings imu_hud_section_settings_init(void)
{
    ImuHudSectionSettings section = {0};
    SET_TEXT(section.title, "MOTION");
    section.rows[0] = imu_hud_row("ROLL", "nav_para1.euler_deg.0", "signed_deg");
    section.rows[1] = imu_hud_row("PITCH", "nav_para1.euler_deg.1", "signed_deg");
    section.rows[2] = imu_hud_row("YAW", "nav_para1.euler_deg.2", "unsigned_deg");
    section.row_count = 3;
    return section;
}

ImuHudSettings imu_hud_settings_init(void)
{
    ImuHudSettings settings = {0};
    settings.primary = imu_hud_section_settings_init();
    SET_TEXT(settings.secondary.title, "NAV");
    settings.secondary.rows[0] = imu_hud_row("COG", "gps_para.cog_deg", "unsigned_deg");
    settings.secondary.rows[1] = imu_hud_row("SOG", "gps_para.sog_kn", "knots");
    settings.secondary.row_count = 2;
    return settings;
}

NavOverrideSettings nav_override_settings_init(void)
{
    return (NavOverrideSettings){false, 0.0, false, 0.0, 0.0, 0.0};
}

ExternalTrackSettings external_track_settings_init(void)
{
    ExternalTrackSettings settings = {0};
    settings.enabled = true;
    SET_TEXT(settings.group_ip, "239.255.2.5");
    settings.port = 50105;
    settings.ttl = 1;
    return settings;
}

TrackerOutputSettings tracker_output_settings_init(void)
{
    TrackerOutputSettings settings = {0};
    SET_TEXT(settings.jitter_reduction_mode, "none");
    settings.publish_period_ms = 50;
    settings.pixel_deadband_px = 4.0;
    settings.pixel_hold_band_px = 8.0;
    settings.angular_deadband_deg = 0.03;
    settings.max_pan_error_deg = 5.0;
    settings.max_tilt_error_deg = 5.0;
    settings.measurement_lowpass_alpha = 0.35;
    settings.max_measurement_jump_deg = 1.0;
    settings.reject_impossible_angular_jump = true;
    settings.publish_when_lost = true;
    settings.lost_publish_period_ms = 250;
    settings.stale_after_ms = 300;
    settings.include_tracker_metadata = true;
    settings.tracker_pan_invert = false;
    settings.tracker_tilt_invert = false;
    settings.one_euro_min_cutoff_hz = 1.0;
    settings.one_euro_beta = 0.0;
    settings.one_euro_derivative_cutoff_hz = 1.0;
    return settings;
}

AdsbSettings adsb_settings_init(void)
{
    AdsbSettings settings = {0};
    settings.enabled = false;
    SET_TEXT(settings.udp_host, "0.0.0.0");
    settings.udp_port = 30003;
    settings.max_track_age_sec = 15.0;
    settings.max_radius_km = 20.0;
    settings.display_smoothing_sec = 0.35;
    settings.display_prediction_hold_sec = 10.0;
    settings.display_drop_after_sec = 10.0;
    SET_TEXT(settings.geometry_mode, "ecef");
    settings.altitude_shim_enabled = true;
    settings.qnh_hpa = 1013.25;
    settings.baro_bias_ft = 0.0;
    settings.geoid_sep_m = 0.0;
    settings.clamp_ft_min = -2000.0;
    settings.clamp_ft_max = 60000.0;
    settings.ppi_north_up = true;
    settings.ppi_center_x = -1;
    settings.ppi_center_y = -1;
    settings.ppi_radius_km = 20.0;
    settings.ppi_pixels_per_km = 0.0;
    settings.ppi_diameter_px = 0;
    settings.ppi_opacity = 0.75;
    settings.ppi_ring_count = 3;
    settings.ppi_show_labels = true;
    settings.cue_enabled = true;
    settings.cue_guard_margin_deg = 2.0;
    settings.cue_box_width_px = 140;
    settings.cue_box_height_px = 140;
    return settings;
}

static TargetGeneratorSettings target_generator_settings_init(void)
{
    TargetGeneratorSettings settings = {0};
    settings.enabled = true;
    SET_TEXT(settings.group_ip, "239.255.2.10");
    settings.port = 50110;
    SET_TEXT(settings.iface, "0.0.0.0");
    settings.staleness_ms = 3000;
    return settings;
}

RadarSettings radar_settings_init(void)
{
    RadarSettings settings = {0};
    settings.enabled = false;
    SET_TEXT(settings.host, "127.0.0.1");
    settings.port = 8080;
    SET_TEXT(settings.path, "/tracks");
    settings.poll_interval_sec = 0.5;
    settings.request_timeout_sec = 1.0;
    settings.max_track_age_sec = 5.0;
    settings.max_radius_km = 100.0;
    SET_TEXT(settings.altitude_reference, "agl");
    settings.display_smoothing_sec = 0.35;
    settings.display_prediction_hold_sec = 3.0;
    settings.display_drop_after_sec = 3.0;
    return settings;
}

PanelIoSettings panel_io_settings_init(void)
{
    PanelIoSettings settings = {0};
    SET_TEXT(settings.group_ip, "239.255.2.3");
    settings.port = 50103;
    settings.staleness_ms = 1500;
    return settings;
}

TrackerTelemetryPublishSettings tracker_telemetry_publish_settings_init(void)
{
    TrackerTelemetryPublishSettings settings = {0};
    settings.enabled = true;
    SET_TEXT(settings.group_ip, "239.255.2.6");
    settings.port = 50106;
    settings.ttl = 1;
    settings.loopback = true;
    settings.period_sec = 0.1;
    return settings;
}

ManualTrackSettings manual_track_settings_init(void)
{
    return (ManualTrackSettings){20, 20};
}

WcsStatusReceiveSettings wcs_status_receive_settings_init(void)
{
    WcsStatusReceiveSettings settings = {0};
    settings.enabled = true;
    SET_TEXT(settings.group_ip, "239.255.2.7");
    settings.port = 50107;
    settings.staleness_ms = 2000;
    return settings;
}

CceStatusReceiveSettings cce_status_receive_settings_init(void)
{
    CceStatusReceiveSettings settings = {0};
    settings.enabled = true;
    SET_TEXT(settings.group_ip, "239.255.0.8");
    settings.port = 50108;
    settings.staleness_ms = 2000;
    settings.bcu_request_flash_period_ms = 500;
    return settings;
}

JoystickDropSettings joystick_drop_settings_init(void)
{
    JoystickDropSettings settings = {0};
    settings.enabled = true;
    SET_TEXT(settings.group_ip, "239.255.2.2");
    settings.port = 50101;
    settings.staleness_ms = 1500;
    return settings;
}

UlmSettings ulm_settings_init(void)
{
    return (UlmSettings){false, false, false, false};
}

AstropySettings astropy_settings_init(void)
{
    return (AstropySettings){true, 30.0};
}

LoggingSettings logging_settings_init(void)
{
    LoggingSettings settings = {0};
    SET_TEXT(settings.directory, "logs");
    SET_TEXT(settings.level, "info");
    return settings;
}

DiagnosticsSettings diagnostics_settings_init(void)
{
    DiagnosticsSettings settings = {0};
    settings.enabled = true;
    settings.imu_staleness_ms = 1000;
    settings.drive_staleness_ms = 2000;
    settings.radar_staleness_sec = 0.0;
    settings.adsb_staleness_sec = 0.0;
    settings.video_poll_interval_ms = 15;
    settings.source_notice_sec = 2.0;
    SET_TEXT(settings.default_view, "off");
    settings.show_status_band = false;
    return settings;
}

#undef SET_TEXT

AppConfig app_config_init(void)
{
    AppConfig config = {
        .app = app_settings_init(),
        .gui = gui_settings_init(),
        .window = window_settings_init(),
        .tracker = tracker_settings_init(),
        .video = video_settings_init(),
        .missile = missile_settings_init(),
        .camera_telemetry = camera_telemetry_settings_init(),
        .camera_geometry = camera_geometry_settings_init(),
        .spot_light = spot_light_settings_init(),
        .drive_telemetry = drive_telemetry_settings_init(),
        .imu_telemetry = imu_telemetry_settings_init(),
        .imu_hud = imu_hud_settings_init(),
        .nav_override = nav_override_settings_init(),
        .external_track = external_track_settings_init(),
        .adsb = adsb_settings_init(),
        .target_generator = target_generator_settings_init(),
        .radar = radar_settings_init(),
        .panel_io = panel_io_settings_init(),
        .tracker_telemetry_publish = tracker_telemetry_publish_settings_init(),
        .tracker_output = tracker_output_settings_init(),
        .manual_track = manual_track_settings_init(),
        .wcs_status_receive = wcs_status_receive_settings_init(),
        .cce_status_receive = cce_status_receive_settings_init(),
        .joystick_drop = joystick_drop_settings_init(),
        .ulm = ulm_settings_init(),
        .astropy = astropy_settings_init(),
        .logging = logging_settings_init(),
        .diagnostics = diagnostics_settings_init()
    };
    return config;
}

/* Remove leading and trailing whitespace in place. */
static char *trim(char *text)
{
    char *end;

    while (isspace((unsigned char)*text))
        text++;

    if (*text == '\0')
        return text;

    end = text + strlen(text) - 1;

    while (end > text && isspace((unsigned char)*end))
        *end-- = '\0';

    return text;
}

/*
 * Convert a string to an optional float.
 *
 * has_input=false represents Python None.
 * fallback is returned for empty or invalid input.
 * The text "none" (case-insensitive) represents None.
 */
OptionalFloat parse_optional_float( const char *value, bool has_input,OptionalFloat fallback)
{
    OptionalFloat result;
    char *end;
    double number;
    char buffer[256];
    size_t length;
    size_t i;

    if (!has_input || value == NULL)
        return fallback;

    length = strlen(value);

    if (length >= sizeof(buffer))
        return fallback;

    memcpy(buffer, value, length + 1);
    char *text = trim(buffer);

    if (*text == '\0')
        return fallback;

    if (strlen(text) == 4)
    {
        const char *none_text = "none";

        for (i = 0; i < 4; i++)
        {
            if (tolower((unsigned char)text[i]) != none_text[i])
                break;
        }

        if (i == 4)
        {
            result.has_value = false;
            result.value = 0.0;
            return result;
        }


    }

    errno = 0;
    number = strtod(text, &end);

    while (isspace((unsigned char)*end))
        end++;

    if (end == text || *end != '\0' || errno == ERANGE)
        return fallback;

    result.has_value = true;
    result.value = number;

    return result;
}

static void set_ini_error(IniConfig *ini, const char *message)
{
    if (ini != NULL && ini->error[0] == '\0')
    {
        if (ini->line_number != 0)
            (void)snprintf(ini->error, sizeof(ini->error), "%s (line %zu)",
                           message, ini->line_number);
        else
            (void)snprintf(ini->error, sizeof(ini->error), "%s", message);
    }
}

/* Error that names the offending option; used after parsing. */
static void set_option_error(IniConfig *ini, const char *section,
                             const char *key, const char *message)
{
    if (ini != NULL && ini->error[0] == '\0')
        (void)snprintf(ini->error, sizeof(ini->error), "[%s] %s: %s",
                       section, key, message);
}

static bool ini_equals_ignore_case(const char *left, const char *right)
{
    while (*left != '\0' && *right != '\0')
    {
        if (tolower((unsigned char)*left) != tolower((unsigned char)*right))
            return false;
        ++left;
        ++right;
    }
    return *left == '\0' && *right == '\0';
}

static bool ini_section_exists(const IniConfig *ini, const char *section)
{
    size_t index;
    for (index = 0; index < ini->section_count; ++index)
        if (strcmp(ini->sections[index], section) == 0)
            return true;
    return false;
}

/*
 * Parse the INI subset accepted by Python's
 * ConfigParser(inline_comment_prefixes=("#", ";")) in strict mode:
 * '=' or ':' delimiters, case-insensitive option names, case-sensitive
 * section names, duplicate sections/options rejected, inline comments
 * only after whitespace, and indented continuation lines appended to
 * the previous value with '\n'.
 */
static bool parse_ini_file(FILE *file, IniConfig *ini)
{
    char line[MAX_INI_VALUE + MAX_INI_KEY + 64];
    char section[MAX_INI_SECTION] = "";
    bool have_last_option = false;

    while (fgets(line, sizeof(line), file) != NULL)
    {
        char *text;
        char *comment;
        char *delimiter;
        char *key;
        char *value;
        size_t index;
        bool indented;

        ini->line_number++;
        if (strchr(line, '\n') == NULL && !feof(file))
        {
            set_ini_error(ini, "Configuration line is too long");
            return false;
        }
        indented = line[0] == ' ' || line[0] == '\t';

        text = trim(line);
        if (*text == '\0')
            continue;

        for (comment = text; *comment != '\0'; ++comment)
        {
            if ((*comment == '#' || *comment == ';') &&
                (comment == text || isspace((unsigned char)comment[-1])))
            {
                *comment = '\0';
                break;
            }
        }
        text = trim(text);
        if (*text == '\0')
            continue;

        if (indented && have_last_option)
        {
            IniOption *last = &ini->options[ini->count - 1];
            size_t used = strlen(last->value);
            size_t extra = strlen(text);
            if (used + 1 + extra >= sizeof(last->value))
            {
                set_ini_error(ini, "Configuration option value is too long");
                return false;
            }
            last->value[used] = '\n';
            memcpy(last->value + used + 1, text, extra + 1);
            continue;
        }

        if (*text == '[')
        {
            char *closing = strchr(text + 1, ']');
            if (closing == NULL)
            {
                set_ini_error(ini, "Malformed configuration section header");
                return false;
            }
            *closing = '\0';
            text = trim(text + 1);
            if (*text == '\0' || *trim(closing + 1) != '\0' ||
                strlen(text) >= sizeof(section))
            {
                set_ini_error(ini, "Invalid configuration section header");
                return false;
            }
            if (ini_section_exists(ini, text))
            {
                set_ini_error(ini, "Duplicate configuration section");
                return false;
            }
            if (ini->section_count == MAX_INI_SECTIONS)
            {
                set_ini_error(ini, "Configuration contains too many sections");
                return false;
            }
            (void)strcpy(ini->sections[ini->section_count++], text);
            (void)strcpy(section, text);
            have_last_option = false;
            continue;
        }

        if (section[0] == '\0')
        {
            set_ini_error(ini, "Configuration option appears before a section");
            return false;
        }

        delimiter = strpbrk(text, "=:");
        if (delimiter == NULL)
        {
            set_ini_error(ini, "Configuration option is missing '=' or ':'");
            return false;
        }
        *delimiter = '\0';
        key = trim(text);
        value = trim(delimiter + 1);
        if (*key == '\0' || strlen(key) >= MAX_INI_KEY ||
            strlen(value) >= MAX_INI_VALUE)
        {
            set_ini_error(ini, "Configuration option name or value is too long");
            return false;
        }

        for (index = 0; index < ini->count; ++index)
        {
            if (strcmp(ini->options[index].section, section) == 0 &&
                ini_equals_ignore_case(ini->options[index].key, key))
            {
                set_ini_error(ini, "Duplicate configuration option");
                return false;
            }
        }
        if (ini->count == MAX_INI_OPTIONS)
        {
            set_ini_error(ini, "Configuration contains too many options");
            return false;
        }

        (void)strcpy(ini->options[ini->count].section, section);
        (void)strcpy(ini->options[ini->count].key, key);
        (void)strcpy(ini->options[ini->count].value, value);
        ini->count++;
        have_last_option = true;
    }

    if (ferror(file))
    {
        set_ini_error(ini, "Error while reading configuration file");
        return false;
    }
    ini->line_number = 0;
    return true;
}

/*
 * Look up an option.  A missing section or option returns NULL, which
 * callers treat as "keep the default" (Python _get fallback).  As in
 * ConfigParser, options in [DEFAULT] apply to every existing section.
 */
static const char *ini_find(
    IniConfig *ini,
    const char *section,
    const char *key)
{
    size_t index;
    for (index = 0; index < ini->count; ++index)
    {
        if (strcmp(ini->options[index].section, section) == 0 &&
            ini_equals_ignore_case(ini->options[index].key, key))
            return ini->options[index].value;
    }
    if (strcmp(section, "DEFAULT") != 0 && ini_section_exists(ini, section))
    {
        for (index = 0; index < ini->count; ++index)
        {
            if (strcmp(ini->options[index].section, "DEFAULT") == 0 &&
                ini_equals_ignore_case(ini->options[index].key, key))
                return ini->options[index].value;
        }
    }
    return NULL;
}

static bool ini_read_string(
    IniConfig *ini,
    const char *section,
    const char *key,
    char *output,
    size_t capacity)
{
    const char *value = ini_find(ini, section, key);
    if (value == NULL)
        return true;
    if (strlen(value) >= capacity)
    {
        set_option_error(ini, section, key,
                         "string does not fit its C field");
        return false;
    }
    (void)strcpy(output, value);
    return true;
}

static bool ini_read_bool(
    IniConfig *ini,
    const char *section,
    const char *key,
    bool *output)
{
    const char *value = ini_find(ini, section, key);
    if (value == NULL)
        return true;
    if (ini_equals_ignore_case(value, "true") ||
        ini_equals_ignore_case(value, "yes") ||
        ini_equals_ignore_case(value, "on") ||
        strcmp(value, "1") == 0)
    {
        *output = true;
        return true;
    }
    if (ini_equals_ignore_case(value, "false") ||
        ini_equals_ignore_case(value, "no") ||
        ini_equals_ignore_case(value, "off") ||
        strcmp(value, "0") == 0)
    {
        *output = false;
        return true;
    }
    set_option_error(ini, section, key, "invalid boolean value");
    return false;
}

static bool parse_integer(const char *text, int *output)
{
    char *end;
    long value;
    errno = 0;
    value = strtol(text, &end, 10);
    while (isspace((unsigned char)*end))
        ++end;
    if (end == text || *end != '\0' || errno == ERANGE ||
        value < INT_MIN || value > INT_MAX)
        return false;
    *output = (int)value;
    return true;
}

static bool parse_double(const char *text, double *output)
{
    char *end;
    double value;
    errno = 0;
    value = strtod(text, &end);
    while (isspace((unsigned char)*end))
        ++end;
    if (end == text || *end != '\0' || errno == ERANGE)
        return false;
    *output = value;
    return true;
}

static bool ini_read_int(
    IniConfig *ini,
    const char *section,
    const char *key,
    int *output)
{
    const char *value = ini_find(ini, section, key);
    if (value == NULL)
        return true;
    if (!parse_integer(value, output))
    {
        set_option_error(ini, section, key, "invalid integer value");
        return false;
    }
    return true;
}

static bool ini_read_double(
    IniConfig *ini,
    const char *section,
    const char *key,
    double *output)
{
    const char *value = ini_find(ini, section, key);
    if (value == NULL)
        return true;
    if (!parse_double(value, output))
    {
        set_option_error(ini, section, key, "invalid floating-point value");
        return false;
    }
    return true;
}

static bool parse_int_list(
    IniConfig *ini,
    const char *section,
    const char *key,
    const char *value,
    int *output,
    size_t capacity,
    size_t *count)
{
    char buffer[MAX_INI_VALUE];
    char *cursor;
    *count = 0;
    (void)snprintf(buffer, sizeof(buffer), "%s", value);
    cursor = buffer;
    while (cursor != NULL)
    {
        char *next = strchr(cursor, ',');
        char *part;
        int parsed;
        if (next != NULL)
            *next++ = '\0';
        part = trim(cursor);
        if (*part != '\0')
        {
            if (*count == capacity)
            {
                set_option_error(ini, section, key,
                                 "too many values in integer list");
                return false;
            }
            if (!parse_integer(part, &parsed))
            {
                set_option_error(ini, section, key,
                                 "invalid integer in list");
                return false;
            }
            output[(*count)++] = parsed;
        }
        cursor = next;
    }
    return true;
}

static bool parse_string_list(
    IniConfig *ini,
    const char *section,
    const char *key,
    const char *value,
    char output[][256],
    size_t capacity,
    size_t *count)
{
    char buffer[MAX_INI_VALUE];
    char *cursor;
    *count = 0;
    (void)snprintf(buffer, sizeof(buffer), "%s", value);
    cursor = buffer;
    while (cursor != NULL)
    {
        char *next = strchr(cursor, ',');
        char *part;
        if (next != NULL)
            *next++ = '\0';
        part = trim(cursor);
        if (*part != '\0')
        {
            if (*count == capacity)
            {
                char message[96];
                (void)snprintf(message, sizeof(message),
                               "more than %zu entries (C capacity)",
                               capacity);
                set_option_error(ini, section, key, message);
                return false;
            }
            if (strlen(part) >= sizeof(output[0]))
            {
                set_option_error(ini, section, key,
                                 "list entry longer than 255 bytes");
                return false;
            }
            (void)strcpy(output[(*count)++], part);
        }
        cursor = next;
    }
    return true;
}

/* Python _parse_tuple(float) + "len != 2 -> default". */
static bool ini_read_two_floats(
    IniConfig *ini,
    const char *section,
    const char *key,
    double output[2])
{
    const char *value = ini_find(ini, section, key);
    char buffer[MAX_INI_VALUE];
    char *cursor;
    double parsed[2] = {0.0, 0.0};
    size_t count = 0;
    if (value == NULL)
        return true;
    (void)snprintf(buffer, sizeof(buffer), "%s", value);
    cursor = buffer;
    while (cursor != NULL)
    {
        char *next = strchr(cursor, ',');
        char *part;
        double number;
        if (next != NULL)
            *next++ = '\0';
        part = trim(cursor);
        if (*part != '\0')
        {
            if (!parse_double(part, &number))
            {
                set_option_error(ini, section, key,
                                 "invalid number in tuple");
                return false;
            }
            if (count < 2)
                parsed[count] = number;
            count++;
        }
        cursor = next;
    }
    if (count == 2)
    {
        output[0] = parsed[0];
        output[1] = parsed[1];
    }
    return true;
}

/* Python _parse_imu_hud_rows: "LABEL|path|format" entries split on ','. */
static bool ini_read_imu_hud_rows(
    IniConfig *ini,
    const char *key,
    ImuHudSectionSettings *section)
{
    const char *value = ini_find(ini, "imu_hud", key);
    char buffer[MAX_INI_VALUE];
    char *cursor;
    ImuHudRowSettings rows[32];
    size_t count = 0;
    if (value == NULL)
        return true;
    (void)snprintf(buffer, sizeof(buffer), "%s", value);
    cursor = buffer;
    while (cursor != NULL)
    {
        char *next = strchr(cursor, ',');
        char *first;
        char *second;
        char *third;
        char *label;
        if (next != NULL)
            *next++ = '\0';
        first = trim(cursor);
        if (*first != '\0')
        {
            second = strchr(first, '|');
            if (second != NULL)
            {
                const char *row_label;
                const char *row_format;
                *second++ = '\0';
                third = strchr(second, '|');
                if (third != NULL)
                {
                    char *extra;
                    *third++ = '\0';
                    extra = strchr(third, '|');
                    if (extra != NULL)
                        *extra = '\0';
                    third = trim(third);
                }
                label = trim(first);
                second = trim(second);
                row_label = *label == '\0' ? "VALUE" : label;
                row_format = third == NULL || *third == '\0' ? "text" : third;
                if (count == 32 ||
                    strlen(row_label) >= sizeof(rows[0].label) ||
                    strlen(second) >= sizeof(rows[0].value_path) ||
                    strlen(row_format) >= sizeof(rows[0].value_format))
                {
                    set_option_error(ini, "imu_hud", key,
                                     "row exceeds C storage limits");
                    return false;
                }
                (void)strcpy(rows[count].label, row_label);
                (void)strcpy(rows[count].value_path, second);
                (void)strcpy(rows[count].value_format, row_format);
                count++;
            }
        }
        cursor = next;
    }
    if (count != 0)
    {
        memcpy(section->rows, rows, count * sizeof(rows[0]));
        section->row_count = count;
    }
    return true;
}

#define READ_BOOL(section, key, field) \
    do { if (!ini_read_bool(ini, section, key, &result.config.field)) goto invalid; } while (0)
#define READ_INT(section, key, field) \
    do { if (!ini_read_int(ini, section, key, &result.config.field)) goto invalid; } while (0)
#define READ_FLOAT(section, key, field) \
    do { if (!ini_read_double(ini, section, key, &result.config.field)) goto invalid; } while (0)
#define READ_DOUBLE(section, key, field) \
    do { if (!ini_read_double(ini, section, key, &result.config.field)) goto invalid; } while (0)
#define READ_STRING(section, key, field) \
    do { if (!ini_read_string(ini, section, key, result.config.field, sizeof(result.config.field))) goto invalid; } while (0)
#define READ_PAIR(section, key, field) \
    do { if (!ini_read_two_floats(ini, section, key, result.config.field)) goto invalid; } while (0)

static void lowercase(char *text)
{
    for (; *text != '\0'; ++text)
        *text = (char)tolower((unsigned char)*text);
}

loadconfig load_app_config(const char *path)
{
    loadconfig result = {0};
    IniConfig *ini;
    FILE *file;
    const char *value;

    result.config = app_config_init();
    if (path == NULL)
        path = app_config_path();

    /* ~2.3 MB: keep it off the stack. */
    ini = (IniConfig *)calloc(1, sizeof(*ini));
    if (ini == NULL)
    {
        (void)snprintf(result.error, sizeof(result.error),
                       "Out of memory while loading configuration");
        return result;
    }

    file = fopen(path, "r");
    if (file == NULL)
    {
        (void)snprintf(result.error, sizeof(result.error),
                       "Cannot open configuration file '%s'", path);
        free(ini);
        return result;
    }
    if (!parse_ini_file(file, ini))
    {
        (void)fclose(file);
        goto invalid;
    }
    (void)fclose(file);

    READ_BOOL("app", "console_debug", app.console_debug);
    READ_STRING("app", "version", app.version);
    READ_BOOL("gui", "fullscreen", gui.fullscreen);
    READ_INT("gui", "background_blue", gui.background_blue);
    READ_INT("gui", "background_green", gui.background_green);
    READ_INT("gui", "background_red", gui.background_red);
    READ_INT("gui", "text_blue", gui.text_blue);
    READ_INT("gui", "text_green", gui.text_green);
    READ_INT("gui", "text_red", gui.text_red);
    READ_DOUBLE("gui", "font_scale", gui.font_scale);
    READ_INT("gui", "font_thickness", gui.font_thickness);
    READ_STRING("gui", "startup_message", gui.startup_message);
    READ_STRING("gui", "background_image", gui.background_image);
    READ_STRING("gui", "mockup_image", gui.mockup_image);
    READ_STRING("gui", "display_mode", gui.display_mode);
    READ_STRING("gui", "font_directory", gui.font_directory);

    READ_INT("window", "frame_width", window.frame_width);
    READ_INT("window", "frame_height", window.frame_height);
    READ_FLOAT("window", "fov_horizontal", window.fov_horizontal);
    READ_FLOAT("window", "fov_vertical", window.fov_vertical);
    READ_STRING("window", "branding_text", window.branding_text);
    READ_STRING("window", "branding_slogan", window.branding_Slogan);
    READ_STRING("window", "linux_opencv_ui_backend", window.linux_opencv_ui_backend);
    READ_BOOL("window", "highgui_mouse_bindings", window.highgui_mouse_bindings);
    READ_BOOL("window", "show_tracker_telemetry", window.show_tracker_telemetry);
    READ_BOOL("window", "show_imu_gps", window.show_imu_gps);
    READ_BOOL("window", "artificial_horizon_enabled", window.artificial_horizon_enabled);
    READ_BOOL("window", "star_field_enabled", window.star_field_enabled);
    READ_BOOL("window", "adsb_overlay_enabled", window.adsb_overlay_enabled);
    READ_BOOL("window", "adsb_cue_overlay_enabled", window.adsb_cue_overlay_enabled);
    READ_BOOL("window", "radar_cue_overlay_enabled", window.radar_cue_overlay_enabled);
    READ_BOOL("window", "hud_adaptive_text_contrast", window.hud_adaptive_text_contrast);
    READ_BOOL("window", "hud_text_outline_enabled", window.hud_text_outline_enabled);
    READ_STRING("window", "default_graticule_mode", window.default_graticule_mode);
    READ_FLOAT("window", "status_blink_hz", window.status_blink_hz);
    READ_FLOAT("window", "ui_poll_interval_sec", window.ui_poll_interval_sec);
    value = ini_find(ini, "window", "graticule_modes");
    if (value != NULL)
    {
        char modes[8][256];
        size_t mode_count = 0;
        if (!parse_string_list(ini, "window", "graticule_modes", value,
                               modes, 8, &mode_count))
            goto invalid;
        /* Python: empty list falls back to the default modes. */
        if (mode_count != 0)
        {
            memcpy(result.config.window.graticule_modes, modes,
                   sizeof(modes));
            result.config.window.graticule_mode_count = mode_count;
        }
    }

    READ_STRING("tracker", "udp_ip", tracker.udp_ip);
    READ_INT("tracker", "udp_port", tracker.udp_port);
    READ_BOOL("tracker", "invert_pan_axis", tracker.invert_pan_axis);
    READ_BOOL("tracker", "invert_tilt_axis", tracker.invert_tilt_axis);
    READ_FLOAT("tracker", "mount_yaw_deg", tracker.mount_yaw_deg);
    READ_FLOAT("tracker", "mount_pitch_deg", tracker.mount_pitch_deg);
    READ_FLOAT("tracker", "alpha", tracker.alpha);
    READ_FLOAT("tracker", "udp_timeout", tracker.udp_timeout);
    READ_INT("tracker", "udp_bufsize", tracker.udp_bufsize);
    READ_FLOAT("tracker", "adsb_guard_deg", tracker.adsb_guard_deg);
    READ_INT("tracker", "lost_frame_threshold", tracker.lost_frame_threshold);

    READ_FLOAT("video", "retry_interval_sec", video.retry_interval_sec);
    READ_FLOAT("video", "open_timeout_sec", video.open_timeout_sec);
    READ_FLOAT("video", "frame_timeout_sec", video.frame_timeout_sec);
    READ_FLOAT("video", "frozen_frame_timeout_sec", video.frozen_frame_timeout_sec);
    READ_FLOAT("video", "internal_enumeration_wait_sec", video.internal_enumeration_wait_sec);
    READ_BOOL("video", "auto_fallback", video.auto_fallback);
    READ_STRING("video", "default_source", video.default_source);
    READ_INT("video", "default_source_index", video.default_source_index);
    READ_INT("video", "internal_source_index", video.internal_source_index);
    READ_STRING("video", "internal_source_name", video.internal_source_name);
    READ_INT("video", "v4l2_width", video.v4l2_width);
    READ_INT("video", "v4l2_height", video.v4l2_height);
    READ_INT("video", "sdi_canvas_width", video.sdi_canvas_width);
    READ_INT("video", "sdi_canvas_height", video.sdi_canvas_height);
    READ_STRING("video", "v4l2_fourcc", video.v4l2_fourcc);
    {
        /*
         * Python: each list falls back to its default independently when
         * the key is missing; if either list is empty or the lengths
         * differ, both revert to the defaults.  Lists longer than the C
         * capacity are a load error instead of being truncated.
         */
        VideoSettings defaults = video_settings_init();
        char labels[APP_CONFIG_MAX_VIDEO_SOURCES][256];
        char paths[APP_CONFIG_MAX_VIDEO_SOURCES][256];
        size_t label_count = defaults.source_count;
        size_t path_count = defaults.source_count;
        memcpy(labels, defaults.source_labels, sizeof(labels));
        memcpy(paths, defaults.source_paths, sizeof(paths));
        value = ini_find(ini, "video", "source_labels");
        if (value != NULL &&
            !parse_string_list(ini, "video", "source_labels", value, labels,
                               APP_CONFIG_MAX_VIDEO_SOURCES, &label_count))
            goto invalid;
        value = ini_find(ini, "video", "source_paths");
        if (value != NULL &&
            !parse_string_list(ini, "video", "source_paths", value, paths,
                               APP_CONFIG_MAX_VIDEO_SOURCES, &path_count))
            goto invalid;
        if (label_count != 0 && path_count != 0 && label_count == path_count)
        {
            memset(result.config.video.source_labels, 0,
                   sizeof(result.config.video.source_labels));
            memset(result.config.video.source_paths, 0,
                   sizeof(result.config.video.source_paths));
            memcpy(result.config.video.source_labels, labels,
                   label_count * sizeof(labels[0]));
            memcpy(result.config.video.source_paths, paths,
                   path_count * sizeof(paths[0]));
            result.config.video.source_count = label_count;
        }
        else
        {
            memcpy(result.config.video.source_labels, defaults.source_labels,
                   sizeof(defaults.source_labels));
            memcpy(result.config.video.source_paths, defaults.source_paths,
                   sizeof(defaults.source_paths));
            result.config.video.source_count = defaults.source_count;
        }
        if (result.config.video.default_source_index < 0 ||
            (size_t)result.config.video.default_source_index >= result.config.video.source_count)
            result.config.video.default_source_index = defaults.default_source_index;
    }

    value = ini_find(ini, "missile", "initial_states");
    if (value != NULL)
    {
        int states[32];
        size_t count;
        if (!parse_int_list(ini, "missile", "initial_states", value, states,
                            32, &count))
            goto invalid;
        if (count != 0)
        {
            memset(result.config.missile.initial_states, 0,
                   sizeof(result.config.missile.initial_states));
            memcpy(result.config.missile.initial_states, states,
                   count * sizeof(states[0]));
            result.config.missile.initial_state_count = count;
        }
    }
    READ_INT("missile", "led_total", missile.led_total);
    READ_FLOAT("missile", "led_update_interval", missile.led_update_interval);
    READ_BOOL("missile", "led_enabled", missile.led_enabled);

    READ_STRING("camera_telemetry", "group_ip", camera_telemetry.group_ip);
    READ_INT("camera_telemetry", "port", camera_telemetry.port);
    READ_STRING("camera_telemetry", "iface", camera_telemetry.iface);
    READ_PAIR("camera_geometry", "day_offset_mm", camera_geometry.day_offset_mm);
    READ_PAIR("camera_geometry", "low_light_offset_mm", camera_geometry.low_light_offset_mm);
    READ_PAIR("camera_geometry", "thermal_offset_mm", camera_geometry.thermal_offset_mm);

    READ_FLOAT("spot_light", "beamwidth_deg", spot_light.beamwidth_deg);
    READ_FLOAT("spot_light", "min_range_m", spot_light.min_range_m);
    READ_FLOAT("spot_light", "max_range_m", spot_light.max_range_m);
    READ_PAIR("spot_light", "m1_offset_mm", spot_light.m1_offset_mm);
    READ_PAIR("spot_light", "m2_offset_mm", spot_light.m2_offset_mm);
    READ_PAIR("spot_light", "m3_offset_mm", spot_light.m3_offset_mm);
    READ_PAIR("spot_light", "m4_offset_mm", spot_light.m4_offset_mm);
    if (result.config.spot_light.max_range_m < result.config.spot_light.min_range_m)
    {
        double swap = result.config.spot_light.min_range_m;
        result.config.spot_light.min_range_m = result.config.spot_light.max_range_m;
        result.config.spot_light.max_range_m = swap;
    }

    READ_STRING("drive_telemetry", "group_ip", drive_telemetry.group_ip);
    READ_INT("drive_telemetry", "port", drive_telemetry.port);
    READ_STRING("drive_telemetry", "iface", drive_telemetry.iface);
    READ_STRING("imu_telemetry", "group_ip", imu_telemetry.group_ip);
    READ_INT("imu_telemetry", "port", imu_telemetry.port);
    READ_STRING("imu_telemetry", "iface", imu_telemetry.iface);

    {
        /* Python: title.strip() or default title. */
        ImuHudSettings defaults = imu_hud_settings_init();
        READ_STRING("imu_hud", "primary_title", imu_hud.primary.title);
        READ_STRING("imu_hud", "secondary_title", imu_hud.secondary.title);
        if (result.config.imu_hud.primary.title[0] == '\0')
            (void)strcpy(result.config.imu_hud.primary.title, defaults.primary.title);
        if (result.config.imu_hud.secondary.title[0] == '\0')
            (void)strcpy(result.config.imu_hud.secondary.title, defaults.secondary.title);
    }
    if (!ini_read_imu_hud_rows(ini, "primary_rows", &result.config.imu_hud.primary) ||
        !ini_read_imu_hud_rows(ini, "secondary_rows", &result.config.imu_hud.secondary))
        goto invalid;

    READ_BOOL("nav_override", "heading_override_enabled", nav_override.heading_override_enabled);
    READ_FLOAT("nav_override", "heading_deg", nav_override.heading_deg);
    READ_BOOL("nav_override", "gps_override_enabled", nav_override.gps_override_enabled);
    READ_FLOAT("nav_override", "lat", nav_override.lat);
    READ_FLOAT("nav_override", "lon", nav_override.lon);
    READ_FLOAT("nav_override", "alt_m", nav_override.alt_m);
    /* Python: heading % 360.0 (result in [0, 360)), lat/lon clamped. */
    result.config.nav_override.heading_deg =
        fmod(result.config.nav_override.heading_deg, 360.0);
    if (result.config.nav_override.heading_deg < 0.0)
        result.config.nav_override.heading_deg += 360.0;
    if (result.config.nav_override.heading_deg >= 360.0)
        result.config.nav_override.heading_deg = 0.0;
    if (result.config.nav_override.lat < -90.0) result.config.nav_override.lat = -90.0;
    if (result.config.nav_override.lat > 90.0) result.config.nav_override.lat = 90.0;
    if (result.config.nav_override.lon < -180.0) result.config.nav_override.lon = -180.0;
    if (result.config.nav_override.lon > 180.0) result.config.nav_override.lon = 180.0;

    READ_BOOL("external_track", "enabled", external_track.enabled);
    READ_STRING("external_track", "group_ip", external_track.group_ip);
    READ_INT("external_track", "port", external_track.port);
    READ_INT("external_track", "ttl", external_track.ttl);
    READ_STRING("external_track", "iface", external_track.iface);

    READ_BOOL("target_generator", "enabled", target_generator.enabled);
    READ_STRING("target_generator", "group_ip", target_generator.group_ip);
    READ_INT("target_generator", "port", target_generator.port);
    READ_STRING("target_generator", "iface", target_generator.iface);
    READ_INT("target_generator", "staleness_ms", target_generator.staleness_ms);

    READ_BOOL("adsb", "enabled", adsb.enabled);
    READ_STRING("adsb", "udp_host", adsb.udp_host);
    READ_INT("adsb", "udp_port", adsb.udp_port);
    READ_FLOAT("adsb", "max_track_age_sec", adsb.max_track_age_sec);
    READ_FLOAT("adsb", "max_radius_km", adsb.max_radius_km);
    READ_FLOAT("adsb", "display_smoothing_sec", adsb.display_smoothing_sec);
    READ_FLOAT("adsb", "display_prediction_hold_sec", adsb.display_prediction_hold_sec);
    READ_FLOAT("adsb", "display_drop_after_sec", adsb.display_drop_after_sec);
    READ_STRING("adsb", "geometry_mode", adsb.geometry_mode);
    READ_BOOL("adsb", "altitude_shim_enabled", adsb.altitude_shim_enabled);
    READ_FLOAT("adsb", "qnh_hpa", adsb.qnh_hpa);
    READ_FLOAT("adsb", "baro_bias_ft", adsb.baro_bias_ft);
    READ_FLOAT("adsb", "geoid_sep_m", adsb.geoid_sep_m);
    READ_FLOAT("adsb", "clamp_ft_min", adsb.clamp_ft_min);
    READ_FLOAT("adsb", "clamp_ft_max", adsb.clamp_ft_max);
    READ_BOOL("adsb", "ppi_north_up", adsb.ppi_north_up);
    READ_INT("adsb", "ppi_center_x", adsb.ppi_center_x);
    READ_INT("adsb", "ppi_center_y", adsb.ppi_center_y);
    READ_FLOAT("adsb", "ppi_radius_km", adsb.ppi_radius_km);
    READ_FLOAT("adsb", "ppi_pixels_per_km", adsb.ppi_pixels_per_km);
    READ_INT("adsb", "ppi_diameter_px", adsb.ppi_diameter_px);
    READ_FLOAT("adsb", "ppi_opacity", adsb.ppi_opacity);
    READ_INT("adsb", "ppi_ring_count", adsb.ppi_ring_count);
    READ_BOOL("adsb", "ppi_show_labels", adsb.ppi_show_labels);
    READ_BOOL("adsb", "cue_enabled", adsb.cue_enabled);
    READ_FLOAT("adsb", "cue_guard_margin_deg", adsb.cue_guard_margin_deg);
    READ_INT("adsb", "cue_box_width_px", adsb.cue_box_width_px);
    READ_INT("adsb", "cue_box_height_px", adsb.cue_box_height_px);
    if (result.config.adsb.geometry_mode[0] == '\0')
        (void)strcpy(result.config.adsb.geometry_mode, "ecef");

    READ_BOOL("radar", "enabled", radar.enabled);
    READ_STRING("radar", "host", radar.host);
    READ_INT("radar", "port", radar.port);
    READ_STRING("radar", "path", radar.path);
    READ_FLOAT("radar", "poll_interval_sec", radar.poll_interval_sec);
    READ_FLOAT("radar", "request_timeout_sec", radar.request_timeout_sec);
    READ_FLOAT("radar", "max_track_age_sec", radar.max_track_age_sec);
    READ_FLOAT("radar", "max_radius_km", radar.max_radius_km);
    READ_STRING("radar", "altitude_reference", radar.altitude_reference);
    READ_FLOAT("radar", "display_smoothing_sec", radar.display_smoothing_sec);
    READ_FLOAT("radar", "display_prediction_hold_sec", radar.display_prediction_hold_sec);
    READ_FLOAT("radar", "display_drop_after_sec", radar.display_drop_after_sec);
    if (result.config.radar.host[0] == '\0')
        (void)strcpy(result.config.radar.host, "127.0.0.1");
    lowercase(result.config.radar.altitude_reference);
    if (result.config.radar.altitude_reference[0] == '\0')
        (void)strcpy(result.config.radar.altitude_reference, "agl");

    READ_STRING("panel_io", "group_ip", panel_io.group_ip);
    READ_INT("panel_io", "port", panel_io.port);
    READ_STRING("panel_io", "iface", panel_io.iface);
    READ_INT("panel_io", "staleness_ms", panel_io.staleness_ms);
    READ_BOOL("tracker_telemetry_publish", "enabled", tracker_telemetry_publish.enabled);
    READ_STRING("tracker_telemetry_publish", "group_ip", tracker_telemetry_publish.group_ip);
    READ_INT("tracker_telemetry_publish", "port", tracker_telemetry_publish.port);
    READ_INT("tracker_telemetry_publish", "ttl", tracker_telemetry_publish.ttl);
    READ_STRING("tracker_telemetry_publish", "iface", tracker_telemetry_publish.iface);
    READ_BOOL("tracker_telemetry_publish", "loopback", tracker_telemetry_publish.loopback);
    READ_FLOAT("tracker_telemetry_publish", "period_sec", tracker_telemetry_publish.period_sec);

    READ_STRING("tracker_output", "jitter_reduction_mode", tracker_output.jitter_reduction_mode);
    READ_INT("tracker_output", "publish_period_ms", tracker_output.publish_period_ms);
    READ_DOUBLE("tracker_output", "pixel_deadband_px", tracker_output.pixel_deadband_px);
    READ_DOUBLE("tracker_output", "pixel_hold_band_px", tracker_output.pixel_hold_band_px);
    READ_DOUBLE("tracker_output", "angular_deadband_deg", tracker_output.angular_deadband_deg);
    READ_DOUBLE("tracker_output", "max_pan_error_deg", tracker_output.max_pan_error_deg);
    READ_DOUBLE("tracker_output", "max_tilt_error_deg", tracker_output.max_tilt_error_deg);
    READ_DOUBLE("tracker_output", "measurement_lowpass_alpha", tracker_output.measurement_lowpass_alpha);
    READ_DOUBLE("tracker_output", "max_measurement_jump_deg", tracker_output.max_measurement_jump_deg);
    READ_BOOL("tracker_output", "reject_impossible_angular_jump", tracker_output.reject_impossible_angular_jump);
    READ_BOOL("tracker_output", "publish_when_lost", tracker_output.publish_when_lost);
    READ_INT("tracker_output", "lost_publish_period_ms", tracker_output.lost_publish_period_ms);
    READ_INT("tracker_output", "stale_after_ms", tracker_output.stale_after_ms);
    READ_BOOL("tracker_output", "include_tracker_metadata", tracker_output.include_tracker_metadata);
    READ_BOOL("tracker_output", "tracker_pan_invert", tracker_output.tracker_pan_invert);
    READ_BOOL("tracker_output", "tracker_tilt_invert", tracker_output.tracker_tilt_invert);
    READ_DOUBLE("tracker_output", "one_euro_min_cutoff_hz", tracker_output.one_euro_min_cutoff_hz);
    READ_DOUBLE("tracker_output", "one_euro_beta", tracker_output.one_euro_beta);
    READ_DOUBLE("tracker_output", "one_euro_derivative_cutoff_hz", tracker_output.one_euro_derivative_cutoff_hz);

    READ_INT("manual_track", "default_box_width_px", manual_track.default_box_width_px);
    READ_INT("manual_track", "default_box_height_px", manual_track.default_box_height_px);
    /* Python: max(4, value). */
    if (result.config.manual_track.default_box_width_px < 4)
        result.config.manual_track.default_box_width_px = 4;
    if (result.config.manual_track.default_box_height_px < 4)
        result.config.manual_track.default_box_height_px = 4;
    READ_BOOL("wcs_status_receive", "enabled", wcs_status_receive.enabled);
    READ_STRING("wcs_status_receive", "group_ip", wcs_status_receive.group_ip);
    READ_INT("wcs_status_receive", "port", wcs_status_receive.port);
    READ_STRING("wcs_status_receive", "iface", wcs_status_receive.iface);
    READ_INT("wcs_status_receive", "staleness_ms", wcs_status_receive.staleness_ms);
    READ_BOOL("cce_status_receive", "enabled", cce_status_receive.enabled);
    READ_STRING("cce_status_receive", "group_ip", cce_status_receive.group_ip);
    READ_INT("cce_status_receive", "port", cce_status_receive.port);
    READ_STRING("cce_status_receive", "iface", cce_status_receive.iface);
    READ_INT("cce_status_receive", "staleness_ms", cce_status_receive.staleness_ms);
    READ_INT("cce_status_receive", "bcu_request_flash_period_ms", cce_status_receive.bcu_request_flash_period_ms);
    if (result.config.cce_status_receive.bcu_request_flash_period_ms < 1)
        result.config.cce_status_receive.bcu_request_flash_period_ms = 1;
    READ_BOOL("joystick_drop", "enabled", joystick_drop.enabled);
    READ_STRING("joystick_drop", "group_ip", joystick_drop.group_ip);
    READ_INT("joystick_drop", "port", joystick_drop.port);
    READ_STRING("joystick_drop", "iface", joystick_drop.iface);
    READ_INT("joystick_drop", "staleness_ms", joystick_drop.staleness_ms);

    READ_BOOL("ULM", "First_Left", ulm.first_left);
    READ_BOOL("ULM", "First_Right", ulm.first_right);
    READ_BOOL("ULM", "Second_Left", ulm.second_left);
    READ_BOOL("ULM", "Second_Right", ulm.second_right);

    value = ini_find(ini, "astropy", "iers_auto_max_age_days");
    if (value != NULL)
    {
        OptionalFloat fallback = {
            result.config.astropy.iers_auto_max_age_has_value,
            result.config.astropy.iers_auto_max_age_days
        };
        OptionalFloat parsed = parse_optional_float(value, true, fallback);
        result.config.astropy.iers_auto_max_age_has_value = parsed.has_value;
        result.config.astropy.iers_auto_max_age_days = parsed.value;
    }

    READ_STRING("gui", "menu_style", gui.menu_style);
    lowercase(result.config.gui.menu_style);

    READ_STRING("logging", "directory", logging.directory);
    READ_STRING("logging", "fallback_directory", logging.fallback_directory);
    READ_STRING("logging", "level", logging.level);
    lowercase(result.config.logging.level);
    if (result.config.logging.directory[0] == '\0')
        (void)strcpy(result.config.logging.directory, "logs");

    READ_BOOL("diagnostics", "enabled", diagnostics.enabled);
    READ_INT("diagnostics", "imu_staleness_ms", diagnostics.imu_staleness_ms);
    READ_INT("diagnostics", "drive_staleness_ms", diagnostics.drive_staleness_ms);
    READ_DOUBLE("diagnostics", "radar_staleness_sec", diagnostics.radar_staleness_sec);
    READ_DOUBLE("diagnostics", "adsb_staleness_sec", diagnostics.adsb_staleness_sec);
    READ_INT("diagnostics", "video_poll_interval_ms", diagnostics.video_poll_interval_ms);
    READ_DOUBLE("diagnostics", "source_notice_sec", diagnostics.source_notice_sec);
    READ_STRING("diagnostics", "default_view", diagnostics.default_view);
    READ_BOOL("diagnostics", "show_status_band", diagnostics.show_status_band);
    lowercase(result.config.diagnostics.default_view);

    if (ini->error[0] != '\0') goto invalid;
    free(ini);
    current_config = result.config;
    current_config_valid = true;
    result.success = true;
    result.error[0] = '\0';
    return result;

invalid:
    if (ini->error[0] != '\0')
        (void)snprintf(result.error, sizeof(result.error), "%s", ini->error);
    else
        (void)snprintf(result.error, sizeof(result.error),
                       "Invalid configuration at line %zu", ini->line_number);
    free(ini);
    return result;
}

#undef READ_BOOL
#undef READ_INT
#undef READ_FLOAT
#undef READ_DOUBLE
#undef READ_STRING
#undef READ_PAIR

/* ------------------------------------------------------------------
 * Validation
 * ------------------------------------------------------------------ */

typedef struct
{
    char *error;
    size_t capacity;
    bool ok;
} Validator;

static bool fail(Validator *validator, const char *section, const char *key,
                 const char *reason)
{
    if (validator->ok)
    {
        if (validator->error != NULL && validator->capacity != 0)
            (void)snprintf(validator->error, validator->capacity,
                           "[%s] %s: %s", section, key, reason);
        validator->ok = false;
    }
    return false;
}

static bool check_port(Validator *v, const char *section, const char *key,
                       int port)
{
    if (port < 1 || port > 65535)
        return fail(v, section, key, "port must be in 1..65535");
    return true;
}

static bool check_ipv4(Validator *v, const char *section, const char *key,
                       const char *text, bool multicast, bool allow_empty)
{
    struct in_addr address;
    if (text[0] == '\0')
        return allow_empty ? true
                           : fail(v, section, key, "IPv4 address is empty");
    if (inet_pton(AF_INET, text, &address) != 1)
        return fail(v, section, key, "not a dotted-quad IPv4 address");
    if (multicast && !IN_MULTICAST(ntohl(address.s_addr)))
        return fail(v, section, key,
                    "not an IPv4 multicast address (224.0.0.0/4)");
    return true;
}

/* finite and lower < value (or <= when inclusive) and value <= upper */
static bool check_range(Validator *v, const char *section, const char *key,
                        double value, double lower, bool lower_inclusive,
                        double upper)
{
    char reason[128];
    if (!isfinite(value))
        return fail(v, section, key, "value is not finite");
    if ((lower_inclusive ? value < lower : value <= lower) || value > upper)
    {
        (void)snprintf(reason, sizeof(reason), "value %g outside %s%g, %g]",
                       value, lower_inclusive ? "[" : "(", lower, upper);
        return fail(v, section, key, reason);
    }
    return true;
}

#define POSITIVE(v, s, k, x) check_range(v, s, k, x, 0.0, false, 1e9)
#define NON_NEGATIVE(v, s, k, x) check_range(v, s, k, x, 0.0, true, 1e9)

static bool check_multicast_endpoint(Validator *v, const char *section,
                                     const char *group, int port,
                                     const char *iface)
{
    return check_ipv4(v, section, "group_ip", group, true, false) &&
           check_port(v, section, "port", port) &&
           check_ipv4(v, section, "iface", iface, false, true);
}

static bool one_of(const char *text, const char *const *choices, size_t count)
{
    size_t index;
    for (index = 0; index < count; ++index)
        if (strcmp(text, choices[index]) == 0)
            return true;
    return false;
}

bool app_config_validate(const AppConfig *config, char *error,
                         size_t capacity)
{
    static const char *const geometry_modes[] = {"ecef", "spherical"};
    static const char *const altitude_references[] = {"agl", "msl"};
    static const char *const display_modes[] = {"hud", "mockup"};
    Validator validator = {error, capacity, true};
    Validator *v = &validator;
    size_t index;

    if (error != NULL && capacity != 0)
        error[0] = '\0';
    if (config == NULL)
    {
        if (error != NULL && capacity != 0)
            (void)snprintf(error, capacity, "configuration is NULL");
        return false;
    }

    /* [gui] / [window] display sanity. */
    if (!one_of(config->gui.display_mode, display_modes, 2))
        return fail(v, "gui", "display_mode", "must be hud or mockup");
    if (!POSITIVE(v, "gui", "font_scale", config->gui.font_scale))
        return false;
    if (config->window.frame_width <= 0)
        return fail(v, "window", "frame_width", "must be > 0");
    if (config->window.frame_height <= 0)
        return fail(v, "window", "frame_height", "must be > 0");
    if (!check_range(v, "window", "fov_horizontal",
                     config->window.fov_horizontal, 0.0, false, 180.0) ||
        !check_range(v, "window", "fov_vertical",
                     config->window.fov_vertical, 0.0, false, 180.0) ||
        !NON_NEGATIVE(v, "window", "status_blink_hz",
                      config->window.status_blink_hz) ||
        !POSITIVE(v, "window", "ui_poll_interval_sec",
                  config->window.ui_poll_interval_sec))
        return false;
    if (config->window.graticule_mode_count == 0 ||
        config->window.graticule_mode_count > 8)
        return fail(v, "window", "graticule_modes", "needs 1..8 modes");

    /* [video] */
    if (!POSITIVE(v, "video", "retry_interval_sec",
                  config->video.retry_interval_sec) ||
        !POSITIVE(v, "video", "open_timeout_sec",
                  config->video.open_timeout_sec) ||
        !POSITIVE(v, "video", "frame_timeout_sec",
                  config->video.frame_timeout_sec) ||
        !NON_NEGATIVE(v, "video", "frozen_frame_timeout_sec",
                      config->video.frozen_frame_timeout_sec) ||
        !NON_NEGATIVE(v, "video", "internal_enumeration_wait_sec",
                      config->video.internal_enumeration_wait_sec))
        return false;
    if (config->video.source_count == 0 ||
        config->video.source_count > APP_CONFIG_MAX_VIDEO_SOURCES)
        return fail(v, "video", "source_labels",
                    "source count must be 1..16");
    for (index = 0; index < config->video.source_count; ++index)
    {
        if (config->video.source_labels[index][0] == '\0')
            return fail(v, "video", "source_labels", "empty label");
        if (config->video.source_paths[index][0] == '\0')
            return fail(v, "video", "source_paths", "empty path");
    }
    if (config->video.default_source_index < 0 ||
        (size_t)config->video.default_source_index >= config->video.source_count)
        return fail(v, "video", "default_source_index", "out of range");
    if (config->video.v4l2_width < 0 || config->video.v4l2_height < 0)
        return fail(v, "video", "v4l2_width", "must be >= 0");
    if (config->video.sdi_canvas_width < 0 || config->video.sdi_canvas_height < 0)
        return fail(v, "video", "sdi_canvas_width", "must be >= 0");

    /* [tracker] UDP input */
    if (!check_ipv4(v, "tracker", "udp_ip", config->tracker.udp_ip, false,
                    false) ||
        !check_port(v, "tracker", "udp_port", config->tracker.udp_port) ||
        !POSITIVE(v, "tracker", "udp_timeout", config->tracker.udp_timeout))
        return false;
    if (config->tracker.udp_bufsize <= 0)
        return fail(v, "tracker", "udp_bufsize", "must be > 0");

    /* Multicast telemetry endpoints. */
    if (!check_multicast_endpoint(v, "camera_telemetry",
                                  config->camera_telemetry.group_ip,
                                  config->camera_telemetry.port,
                                  config->camera_telemetry.iface) ||
        !check_multicast_endpoint(v, "drive_telemetry",
                                  config->drive_telemetry.group_ip,
                                  config->drive_telemetry.port,
                                  config->drive_telemetry.iface) ||
        !check_multicast_endpoint(v, "imu_telemetry",
                                  config->imu_telemetry.group_ip,
                                  config->imu_telemetry.port,
                                  config->imu_telemetry.iface) ||
        !check_multicast_endpoint(v, "external_track",
                                  config->external_track.group_ip,
                                  config->external_track.port,
                                  config->external_track.iface) ||
        !check_multicast_endpoint(v, "panel_io", config->panel_io.group_ip,
                                  config->panel_io.port,
                                  config->panel_io.iface) ||
        !check_multicast_endpoint(v, "tracker_telemetry_publish",
                                  config->tracker_telemetry_publish.group_ip,
                                  config->tracker_telemetry_publish.port,
                                  config->tracker_telemetry_publish.iface) ||
        !check_multicast_endpoint(v, "wcs_status_receive",
                                  config->wcs_status_receive.group_ip,
                                  config->wcs_status_receive.port,
                                  config->wcs_status_receive.iface) ||
        !check_multicast_endpoint(v, "cce_status_receive",
                                  config->cce_status_receive.group_ip,
                                  config->cce_status_receive.port,
                                  config->cce_status_receive.iface))
        return false;
    if (config->external_track.ttl < 0 || config->external_track.ttl > 255)
        return fail(v, "external_track", "ttl", "must be in 0..255");
    if (config->tracker_telemetry_publish.ttl < 0 ||
        config->tracker_telemetry_publish.ttl > 255)
        return fail(v, "tracker_telemetry_publish", "ttl",
                    "must be in 0..255");
    if (!POSITIVE(v, "tracker_telemetry_publish", "period_sec",
                  config->tracker_telemetry_publish.period_sec))
        return false;

    /* Staleness windows. */
    if (config->panel_io.staleness_ms <= 0)
        return fail(v, "panel_io", "staleness_ms", "must be > 0");
    if (config->wcs_status_receive.staleness_ms <= 0)
        return fail(v, "wcs_status_receive", "staleness_ms", "must be > 0");
    if (config->cce_status_receive.staleness_ms <= 0)
        return fail(v, "cce_status_receive", "staleness_ms", "must be > 0");
    if (config->cce_status_receive.bcu_request_flash_period_ms <= 0)
        return fail(v, "cce_status_receive", "bcu_request_flash_period_ms",
                    "must be > 0");

    /* [adsb] */
    if (!check_ipv4(v, "adsb", "udp_host", config->adsb.udp_host, false,
                    false) ||
        !check_port(v, "adsb", "udp_port", config->adsb.udp_port) ||
        !POSITIVE(v, "adsb", "max_track_age_sec",
                  config->adsb.max_track_age_sec) ||
        !POSITIVE(v, "adsb", "max_radius_km", config->adsb.max_radius_km) ||
        !NON_NEGATIVE(v, "adsb", "display_smoothing_sec",
                      config->adsb.display_smoothing_sec) ||
        !NON_NEGATIVE(v, "adsb", "display_prediction_hold_sec",
                      config->adsb.display_prediction_hold_sec) ||
        !NON_NEGATIVE(v, "adsb", "display_drop_after_sec",
                      config->adsb.display_drop_after_sec) ||
        !check_range(v, "adsb", "qnh_hpa", config->adsb.qnh_hpa, 800.0,
                     true, 1100.0) ||
        !check_range(v, "adsb", "baro_bias_ft", config->adsb.baro_bias_ft,
                     -10000.0, true, 10000.0) ||
        !check_range(v, "adsb", "geoid_sep_m", config->adsb.geoid_sep_m,
                     -200.0, true, 200.0) ||
        !check_range(v, "adsb", "clamp_ft_min", config->adsb.clamp_ft_min,
                     -100000.0, true, 1e6) ||
        !check_range(v, "adsb", "clamp_ft_max", config->adsb.clamp_ft_max,
                     -100000.0, true, 1e6) ||
        !POSITIVE(v, "adsb", "ppi_radius_km", config->adsb.ppi_radius_km) ||
        !NON_NEGATIVE(v, "adsb", "ppi_pixels_per_km",
                      config->adsb.ppi_pixels_per_km) ||
        !check_range(v, "adsb", "ppi_opacity", config->adsb.ppi_opacity, 0.0,
                     true, 1.0) ||
        !NON_NEGATIVE(v, "adsb", "cue_guard_margin_deg",
                      config->adsb.cue_guard_margin_deg))
        return false;
    if (!one_of(config->adsb.geometry_mode, geometry_modes, 2))
        return fail(v, "adsb", "geometry_mode", "must be ecef or spherical");
    if (!(config->adsb.clamp_ft_min < config->adsb.clamp_ft_max))
        return fail(v, "adsb", "clamp_ft_min", "must be < clamp_ft_max");
    if (config->adsb.ppi_diameter_px < 0)
        return fail(v, "adsb", "ppi_diameter_px", "must be >= 0");
    if (config->adsb.ppi_ring_count < 0)
        return fail(v, "adsb", "ppi_ring_count", "must be >= 0");
    if (config->adsb.cue_box_width_px <= 0)
        return fail(v, "adsb", "cue_box_width_px", "must be > 0");
    if (config->adsb.cue_box_height_px <= 0)
        return fail(v, "adsb", "cue_box_height_px", "must be > 0");

    /* [radar] (HTTP polling, display/correlation only) */
    if (config->radar.host[0] == '\0' ||
        strpbrk(config->radar.host, " \t/") != NULL)
        return fail(v, "radar", "host", "must be a bare host name or IP");
    if (!check_port(v, "radar", "port", config->radar.port))
        return false;
    if (config->radar.path[0] != '\0' && config->radar.path[0] != '/')
        return fail(v, "radar", "path", "must start with '/'");
    if (!POSITIVE(v, "radar", "poll_interval_sec",
                  config->radar.poll_interval_sec) ||
        !POSITIVE(v, "radar", "request_timeout_sec",
                  config->radar.request_timeout_sec) ||
        !POSITIVE(v, "radar", "max_track_age_sec",
                  config->radar.max_track_age_sec) ||
        !POSITIVE(v, "radar", "max_radius_km", config->radar.max_radius_km) ||
        !NON_NEGATIVE(v, "radar", "display_smoothing_sec",
                      config->radar.display_smoothing_sec) ||
        !NON_NEGATIVE(v, "radar", "display_prediction_hold_sec",
                      config->radar.display_prediction_hold_sec) ||
        !NON_NEGATIVE(v, "radar", "display_drop_after_sec",
                      config->radar.display_drop_after_sec))
        return false;
    if (!one_of(config->radar.altitude_reference, altitude_references, 2))
        return fail(v, "radar", "altitude_reference", "must be agl or msl");

    /* [nav_override], [spot_light], [astropy] */
    if (!check_range(v, "nav_override", "heading_deg",
                     config->nav_override.heading_deg, 0.0, true, 360.0) ||
        !check_range(v, "nav_override", "lat", config->nav_override.lat,
                     -90.0, true, 90.0) ||
        !check_range(v, "nav_override", "lon", config->nav_override.lon,
                     -180.0, true, 180.0) ||
        !check_range(v, "nav_override", "alt_m", config->nav_override.alt_m,
                     -1000.0, true, 100000.0) ||
        !POSITIVE(v, "spot_light", "beamwidth_deg",
                  config->spot_light.beamwidth_deg) ||
        !NON_NEGATIVE(v, "spot_light", "min_range_m",
                      config->spot_light.min_range_m) ||
        !NON_NEGATIVE(v, "spot_light", "max_range_m",
                      config->spot_light.max_range_m))
        return false;
    if (config->astropy.iers_auto_max_age_has_value &&
        !NON_NEGATIVE(v, "astropy", "iers_auto_max_age_days",
                      config->astropy.iers_auto_max_age_days))
        return false;

    /* [gui] menu_style */
    {
        static const char *const styles[] = {"canvas", "gtk"};
        if (!one_of(config->gui.menu_style, styles, 2))
            return fail(v, "gui", "menu_style", "must be canvas or gtk");
    }

    /* [logging] */
    {
        static const char *const levels[] = {
            "debug", "info", "warning", "error", "critical"};
        if (!one_of(config->logging.level, levels, 5))
            return fail(v, "logging", "level",
                        "must be debug, info, warning, error or critical");
    }

    /* [diagnostics] */
    {
        static const char *const views[] = {"off", "sensors", "radar", "adsb"};
        const DiagnosticsSettings *d = &config->diagnostics;
        if (!check_range(v, "diagnostics", "imu_staleness_ms",
                         d->imu_staleness_ms, 1.0, true, 600000.0) ||
            !check_range(v, "diagnostics", "drive_staleness_ms",
                         d->drive_staleness_ms, 1.0, true, 600000.0) ||
            !check_range(v, "diagnostics", "radar_staleness_sec",
                         d->radar_staleness_sec, 0.0, true, 3600.0) ||
            !check_range(v, "diagnostics", "adsb_staleness_sec",
                         d->adsb_staleness_sec, 0.0, true, 3600.0) ||
            !check_range(v, "diagnostics", "video_poll_interval_ms",
                         d->video_poll_interval_ms, 5.0, true, 1000.0) ||
            !check_range(v, "diagnostics", "source_notice_sec",
                         d->source_notice_sec, 0.0, true, 60.0))
            return false;
        if (!one_of(d->default_view, views, 4))
            return fail(v, "diagnostics", "default_view",
                        "must be off, sensors, radar or adsb");
    }

    return true;
}

#undef POSITIVE
#undef NON_NEGATIVE

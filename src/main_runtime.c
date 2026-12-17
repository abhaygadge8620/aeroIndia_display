#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "main.h"
#include "config_loader.h"
#include "adsb_tracker.h"
#include "bgr_draw.h"
#include "logger.h"
#include "multicast_telemetry.h"
#include "panel_io.h"
#include "joystick_drop_listener.h"
#include "tracker_publish.h"
#include "radar_tracker.h"
#include "video_manager.h"
#include "video_sources.h"

#include <pthread.h>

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


static const int main_key_f1_codes[] = {7340032, 0x700000, 65470};
static const int main_key_f3_codes[] = {7471104, 0x720000, 65472};
static const int main_key_menu_codes[] = {'m', 'M', 121};

static void main_value_clear(MainValue *value);
void main_value_free(MainValue *value);

static bool main_string_copy(char *dst, size_t capacity, const char *src)
{
    size_t length;
    if (dst == NULL || capacity == 0U || src == NULL)
        return false;
    length = strlen(src);
    if (length >= capacity)
        return false;
    memcpy(dst, src, length + 1U);
    return true;
}

static double main_python_min(double first, double second)
{
    return second < first ? second : first;
}

static double main_python_max(double first, double second)
{
    return second > first ? second : first;
}

double main_source_retry_backoff_sec(double configured_interval_sec)
{
    return fmax(0.1, configured_interval_sec);
}

static bool main_string_trim(char *dst, size_t capacity, const char *src)
{
    const unsigned char *first;
    const unsigned char *last;
    size_t length;
    if (dst == NULL || capacity == 0U)
        return false;
    dst[0] = '\0';
    if (src == NULL)
        return true;
    first = (const unsigned char *)src;
    while (*first != '\0' && isspace(*first))
        ++first;
    last = first + strlen((const char *)first);
    while (last > first && isspace(last[-1]))
        --last;
    length = (size_t)(last - first);
    if (length >= capacity)
        return false;
    memcpy(dst, first, length);
    dst[length] = '\0';
    return true;
}

static void main_ascii_upper(char *text)
{
    if (text == NULL)
        return;
    for (unsigned char *p = (unsigned char *)text; *p != '\0'; ++p)
        *p = (unsigned char)toupper(*p);
}

static bool main_equal_ci(const char *a, const char *b)
{
    if (a == NULL || b == NULL)
        return false;
    while (*a != '\0' && *b != '\0')
    {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

bool main_key_is_f1(int key_code)
{
    for (size_t i = 0U; i < sizeof(main_key_f1_codes) /
            sizeof(main_key_f1_codes[0]); ++i)
        if (key_code == main_key_f1_codes[i])
            return true;
    return false;
}

bool main_key_is_f3(int key_code)
{
    for (size_t i = 0U; i < sizeof(main_key_f3_codes) /
            sizeof(main_key_f3_codes[0]); ++i)
        if (key_code == main_key_f3_codes[i])
            return true;
    return false;
}

bool main_key_is_menu(int key_code)
{
    for (size_t i = 0U; i < sizeof(main_key_menu_codes) /
            sizeof(main_key_menu_codes[0]); ++i)
        if (key_code == main_key_menu_codes[i])
            return true;
    return false;
}

static bool main_is_sdi(const char *label, const char *path)
{
    char normalized[MAIN_STRING_CAPACITY];
    if (!main_string_trim(normalized, sizeof(normalized), label))
        return false;
    main_ascii_upper(normalized);
    if (strcmp(normalized, "SDI") == 0 ||
        strncmp(normalized, "SDI:", 4U) == 0)
        return true;
    return path != NULL && strncmp(path, "/dev/video", 10U) == 0;
}

const char *main_resolve_active_camera_key(const char *source_label,
                                           const char *source_path)
{
    char label[MAIN_STRING_CAPACITY], path[MAIN_STRING_CAPACITY];
    char combined[MAIN_STRING_CAPACITY * 2U + 2U];
    if (!main_string_copy(label, sizeof(label),
            source_label != NULL ? source_label : "") ||
        !main_string_copy(path, sizeof(path),
            source_path != NULL ? source_path : ""))
        return "unknown";
    main_ascii_upper(label);
    main_ascii_upper(path);
    (void)snprintf(combined, sizeof(combined), "%s %s", label, path);
    if (strstr(combined, "THERMAL") != NULL)
        return "thermal";
    if (strstr(combined, "LOW_LIGHT") != NULL ||
        strstr(combined, "LOW LIGHT") != NULL ||
        strstr(combined, "DAY1") != NULL ||
        strstr(combined, "DAY 1") != NULL)
        return "low_light";
    if (strstr(combined, "DAY2") != NULL ||
        strstr(combined, "DAY 2") != NULL)
        return "day";
    return "unknown";
}

const char *main_track_cam_id_to_camera_key(int track_cam_id)
{
    if (track_cam_id == 1)
        return "thermal";
    if (track_cam_id == 2)
        return "low_light";
    if (track_cam_id == 3)
        return "day";
    return "unknown";
}

int main_camera_key_to_track_cam_id(const char *camera_key)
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

int main_resolve_manual_track_cam_id(const char *camera_key)
{
    int camera_id = main_camera_key_to_track_cam_id(camera_key);
    return camera_id != 0 ? camera_id : 3;
}

const char *main_resolve_effective_camera_key(const char *source_label,
    const char *source_path, int tracker_track_cam_id,
    const char *previous_camera_key)
{
    const char *source_key = main_resolve_active_camera_key(source_label,
                                                             source_path);
    if (strcmp(source_key, "unknown") != 0)
        return source_key;
    if (main_is_sdi(source_label, source_path))
    {
        const char *tracker_key =
            main_track_cam_id_to_camera_key(tracker_track_cam_id);
        if (strcmp(tracker_key, "unknown") != 0)
            return tracker_key;
    }
    if (previous_camera_key != NULL && previous_camera_key[0] != '\0' &&
        strcmp(previous_camera_key, "unknown") != 0)
        return previous_camera_key;
    return "unknown";
}

const char *main_resolve_coordinate_camera_key(const char *source_label,
    const char *source_path, const MainTrackerSnapshot *snapshot,
    const char *preferred_camera_key)
{
    const char *source_key = main_resolve_active_camera_key(source_label,
                                                             source_path);
    if (strcmp(source_key, "unknown") != 0)
        return source_key;
    if (main_is_sdi(source_label, source_path) && snapshot != NULL)
    {
        const char *tracker_key =
            main_track_cam_id_to_camera_key(snapshot->tracker_track_cam_id);
        if (strcmp(tracker_key, "unknown") != 0)
            return tracker_key;
    }
    if (preferred_camera_key != NULL && preferred_camera_key[0] != '\0' &&
        strcmp(preferred_camera_key, "unknown") != 0)
        return preferred_camera_key;
    return "unknown";
}

const char *main_resolve_tracker_camera_key_for_source(
    const char *source_label, const char *source_path, int track_cam_id,
    const char *fallback_camera_key)
{
    const char *source_key = main_resolve_active_camera_key(source_label,
                                                             source_path);
    const char *tracker_key;
    if (!main_is_sdi(source_label, source_path))
    {
        if (strcmp(source_key, "unknown") != 0)
            return source_key;
        if (fallback_camera_key != NULL && fallback_camera_key[0] != '\0' &&
            strcmp(fallback_camera_key, "unknown") != 0)
            return fallback_camera_key;
        return "unknown";
    }
    tracker_key = main_track_cam_id_to_camera_key(track_cam_id);
    if (strcmp(tracker_key, "unknown") != 0)
        return tracker_key;
    if (strcmp(source_key, "unknown") != 0)
        return source_key;
    if (fallback_camera_key != NULL && fallback_camera_key[0] != '\0' &&
        strcmp(fallback_camera_key, "unknown") != 0)
        return fallback_camera_key;
    return "unknown";
}

static bool main_starts_with_ci(const char *text, const char *prefix);

bool main_get_active_camera_fov_deg(const MainTrackerSnapshot *snapshot,
    const char *camera_key, MainOptionalDouble *fov)
{
    if (snapshot == NULL || fov == NULL)
        return false;
    fov->has_value = true;
    if (camera_key != NULL && strcmp(camera_key, "thermal") == 0)
        fov->value = snapshot->thermal_fov_deg;
    else if (camera_key != NULL && strcmp(camera_key, "day") == 0)
        fov->value = snapshot->day_fov_deg;
    else if (camera_key != NULL && strcmp(camera_key, "low_light") == 0)
        fov->value = snapshot->low_light_fov_deg;
    else
        fov->has_value = false;
    return true;
}

bool main_get_display_fov_deg(const MainTrackerSnapshot *snapshot,
    const char *camera_key, bool has_window_fov, double window_fov,
    double *display_fov)
{
    MainOptionalDouble active;
    if (display_fov == NULL)
        return false;
    if (!main_get_active_camera_fov_deg(snapshot, camera_key, &active))
        return false;
    if (active.has_value && active.value > 0.0)
        *display_fov = active.value;
    else if (has_window_fov && window_fov > 0.0)
        *display_fov = window_fov;
    else
        *display_fov = 1.0;
    return true;
}

bool main_get_reticle_center_for_camera(const MainTrackerSnapshot *snapshot,
    const char *camera_key, int *x, int *y)
{
    if (snapshot == NULL || x == NULL || y == NULL)
        return false;
    if (camera_key != NULL && strcmp(camera_key, "thermal") == 0)
    {
        *x = snapshot->thermal_ret_x;
        *y = snapshot->thermal_ret_y;
    }
    else if (camera_key != NULL && strcmp(camera_key, "low_light") == 0)
    {
        *x = snapshot->low_light_ret_x;
        *y = snapshot->low_light_ret_y;
    }
    else if (camera_key != NULL && strcmp(camera_key, "day") == 0)
    {
        *x = snapshot->day_ret_x;
        *y = snapshot->day_ret_y;
    }
    else
    {
        *x = 0;
        *y = 0;
    }
    return true;
}

bool main_get_remote_resolution_from_reticle(int reticle_x, int reticle_y,
    MainResolution fallback, MainResolution *resolution)
{
    static const int standards[] = {640, 720, 1080, 1280, 1920, 2048, 3840};
    int width, height;
    if (resolution == NULL)
        return false;
    width = reticle_x > 0 ? reticle_x * 2 : fallback.width;
    height = reticle_y > 0 ? reticle_y * 2 : fallback.height;
    if (width < 1)
        width = 1;
    if (height < 1)
        height = 1;
    for (size_t i = 0U; i < sizeof(standards) / sizeof(standards[0]); ++i)
    {
        if (abs(width - standards[i]) <= 2)
        {
            width = standards[i];
            break;
        }
    }
    for (size_t i = 0U; i < sizeof(standards) / sizeof(standards[0]); ++i)
    {
        if (abs(height - standards[i]) <= 2)
        {
            height = standards[i];
            break;
        }
    }
    resolution->width = width;
    resolution->height = height;
    return true;
}

bool main_get_display_source_resolution(const char *source_label,
    const char *source_path, MainResolution fallback, MainResolution *out)
{
    if (out == NULL)
        return false;
    *out = fallback;
    if (main_is_sdi(source_label, source_path)) {
        const AppConfig *config = app_config_current();
        if (config == NULL) return false;
        *out = (MainResolution){config->video.sdi_canvas_width, config->video.sdi_canvas_height};
    }
    return true;
}

bool main_get_display_source_label(const char *source_label,
    const char *source_path, const MainTrackerSnapshot *snapshot,
    const char *preferred_camera_key, char *output, size_t capacity)
{
    char base[MAIN_STRING_CAPACITY];
    const char *key;
    const char *display_name;
    if (output == NULL || capacity == 0U)
        return false;
    if (!main_string_trim(base, sizeof(base),
        source_label != NULL && source_label[0] != '\0'
            ? source_label : "DAY"))
        return false;
    main_ascii_upper(base);
    if (!main_is_sdi(source_label, source_path))
        return main_string_copy(output, capacity, base);
    key = main_resolve_coordinate_camera_key(source_label, source_path,
        snapshot, preferred_camera_key);
    if (strcmp(key, "unknown") == 0)
        return main_string_copy(output, capacity, "SDI");
    display_name = strcmp(key, "thermal") == 0 ? "THERMAL" :
        (strcmp(key, "low_light") == 0 ? "LOW LIGHT" :
         (strcmp(key, "day") == 0 ? "DAY" : "UNKNOWN"));
    return snprintf(output, capacity, "SDI:%s", display_name) >= 0 &&
        strlen(display_name) + sizeof("SDI:") <= capacity;
}

bool main_is_rtsp_source(const char *target)
{
    return target != NULL && strlen(target) >= 7U &&
        main_starts_with_ci(target, "rtsp://");
}

const char *main_camera_key_to_display_name(const char *camera_key)
{
    if (camera_key != NULL && strcmp(camera_key, "thermal") == 0)
        return "THERMAL";
    if (camera_key != NULL && strcmp(camera_key, "low_light") == 0)
        return "LOW LIGHT";
    if (camera_key != NULL && strcmp(camera_key, "day") == 0)
        return "DAY";
    return "UNKNOWN";
}

bool main_get_coordinate_resolution(const char *source_label,
    const char *source_path, const MainTrackerSnapshot *snapshot,
    const char *preferred_camera_key, MainResolution fallback,
    MainResolution *resolution)
{
    const char *camera_key;
    int reticle_x, reticle_y;
    if (resolution == NULL)
        return false;
    camera_key = main_resolve_coordinate_camera_key(source_label, source_path,
        snapshot, preferred_camera_key);
    if (!main_get_reticle_center_for_camera(snapshot, camera_key,
            &reticle_x, &reticle_y))
        return false;
    return main_get_remote_resolution_from_reticle(reticle_x, reticle_y,
                                                    fallback, resolution);
}

static bool main_starts_with_ci(const char *text, const char *prefix)
{
    if (text == NULL || prefix == NULL)
        return false;
    while (*prefix != '\0')
    {
        if (*text == '\0' ||
            tolower((unsigned char)*text) != tolower((unsigned char)*prefix))
            return false;
        ++text;
        ++prefix;
    }
    return true;
}

bool main_make_source_key(const MainVideoSource *source, char *output,
                          size_t capacity)
{
    char escaped[MAIN_PATH_CAPACITY];
    char quote = '\'';
    size_t used = 0U;
    if (source == NULL || output == NULL || capacity == 0U)
        return false;
    output[0] = '\0';
    if (source->target == NULL)
        return snprintf(output, capacity, "%s|None",
            source->label != NULL ? source->label : "None") >= 0 &&
            strlen(output) < capacity;
    if (source->target_repr != NULL)
        return snprintf(output, capacity, "%s|%s",
            source->label != NULL ? source->label : "None",
            source->target_repr) >= 0 && strlen(output) < capacity;
    if (strchr(source->target, '\'') != NULL &&
        strchr(source->target, '"') == NULL)
        quote = '"';
    for (const unsigned char *p = (const unsigned char *)source->target;
         *p != '\0'; ++p)
    {
        const char *replacement = NULL;
        if (*p == (unsigned char)quote)
            replacement = quote == '\'' ? "\\'" : "\\\"";
        else if (*p == '\\')
            replacement = "\\\\";
        else if (*p == '\n')
            replacement = "\\n";
        else if (*p == '\r')
            replacement = "\\r";
        else if (*p == '\t')
            replacement = "\\t";
        if (replacement != NULL)
        {
            size_t length = strlen(replacement);
            if (used + length >= sizeof(escaped))
                return false;
            memcpy(escaped + used, replacement, length);
            used += length;
        }
        else
        {
            if (used + 1U >= sizeof(escaped))
                return false;
            escaped[used++] = (char)*p;
        }
    }
    escaped[used] = '\0';
    return snprintf(output, capacity, "%s|%c%s%c",
        source->label != NULL ? source->label : "None", quote, escaped,
        quote) >= 0 && strlen(output) < capacity;
}

bool main_video_open_options(const MainVideoSource *source,
    const MainVideoConfig *config, MainVideoOpenOptions *options)
{
    bool is_v4l2;
    if (source == NULL || config == NULL || options == NULL)
        return false;
    memset(options, 0, sizeof(*options));
    is_v4l2 = source->target != NULL &&
        strncmp(source->target, "/dev/video", 10U) == 0;
    options->low_latency = main_is_rtsp_source(source->target);
    options->buffer_size = 1;
    options->drain_grabs = is_v4l2 ? 0 : 4;
    options->threaded = true;
    options->grab_latest = true;
    options->open_timeout_sec = config->open_timeout_sec;
    options->frame_timeout_sec = config->frame_timeout_sec;
    options->frozen_frame_timeout_sec = is_v4l2
        ? config->frozen_frame_timeout_sec : 0.0;
    options->requested_fourcc = "";
    if (is_v4l2)
    {
        options->requested_width = config->v4l2_width;
        options->requested_height = config->v4l2_height;
        if (main_is_sdi(source->label, source->target) &&
            options->requested_width <= 0 && options->requested_height <= 0)
        {
            const AppConfig *display_config = app_config_current();
            if (display_config == NULL) return false;
            options->requested_width = display_config->video.sdi_canvas_width;
            options->requested_height = display_config->video.sdi_canvas_height;
        }
        options->requested_fourcc = config->v4l2_fourcc != NULL
            ? config->v4l2_fourcc : "";
    }
    return true;
}

static bool main_set_environment(const char *name, const char *value,
                                bool overwrite)
{
    return setenv(name, value, overwrite ? 1 : 0) == 0;
}

bool main_configure_opencv_ui_backend(const char *platform_name,
                                      const char *configured_backend)
{
    char backend[32];
    if (!main_equal_ci(platform_name != NULL ? platform_name : "", "linux"))
        return true;
    if (!main_string_trim(backend, sizeof(backend),
            configured_backend != NULL ? configured_backend : "auto"))
        return false;
    main_ascii_upper(backend);
    if (backend[0] == '\0' || strcmp(backend, "AUTO") == 0)
        return true;
    if (strcmp(backend, "GTK") == 0)
        (void)main_string_copy(backend, sizeof(backend), "GTK3");
    if (strcmp(backend, "GTK3") != 0 &&
        strcmp(backend, "GTK2") != 0 &&
        strcmp(backend, "QT") != 0)
    {
        (void)fprintf(stderr,
            "[WARN] Unsupported linux_opencv_ui_backend='%s'; using OpenCV default backend selection.\n",
            configured_backend != NULL ? configured_backend : "");
        return true;
    }
    if (!main_set_environment("OPENCV_UI_BACKEND", backend, true))
    {
        (void)fprintf(stderr,
            "[ERROR] Failed to set OPENCV_UI_BACKEND: %s\n",
            strerror(errno));
        return false;
    }
    if (strncmp(backend, "GTK", 3U) == 0 &&
        getenv("OPENCV_UI_PRIORITY_LIST") == NULL &&
        !main_set_environment("OPENCV_UI_PRIORITY_LIST", "GTK3,GTK2,GTK",
                              false))
    {
        (void)fprintf(stderr,
            "[ERROR] Failed to set OPENCV_UI_PRIORITY_LIST: %s\n",
            strerror(errno));
        return false;
    }
    return true;
}

void *main_open_video_source(const MainVideoSource *source,
    const MainVideoConfig *config, MainVideoOpenCallback open_callback,
    void *context, char *error, size_t error_capacity)
{
    MainVideoOpenOptions options;
    if (error != NULL && error_capacity > 0U)
        error[0] = '\0';
    if (source == NULL || config == NULL || open_callback == NULL ||
        source->target == NULL)
    {
        if (error != NULL && error_capacity > 0U)
            (void)main_string_copy(error, error_capacity,
                "video source, configuration, target, and open callback are required");
        return NULL;
    }
    if (!main_video_open_options(source, config, &options))
    {
        if (error != NULL && error_capacity > 0U)
            (void)main_string_copy(error, error_capacity,
                                   "could not determine video open options");
        return NULL;
    }
    return open_callback(context, source, &options, error, error_capacity);
}

static double main_wrap_angle_delta(double value, double target)
{
    double delta = fmod(value - target + 180.0, 360.0);
    if (delta < 0.0)
        delta += 360.0;
    return delta - 180.0;
}

double main_horizontal_to_vertical_fov_deg(double horizontal_fov_deg,
                                           MainResolution source)
{
    double width = fmax(1.0, (double)source.width);
    double height = fmax(1.0, (double)source.height);
    double half_horizontal = horizontal_fov_deg *
        (3.14159265358979323846 / 360.0);
    return atan(tan(half_horizontal) * (height / width)) *
        (360.0 / 3.14159265358979323846);
}

bool main_project_adsb_target_to_frame(double target_bearing_deg,
    double target_tilt_deg, double heading_deg, double pitch_deg,
    double pan_deg, double tilt_deg, double mount_yaw_deg,
    double mount_pitch_deg, double horizontal_fov_deg,
    double vertical_fov_deg, MainResolution source_resolution,
    double *remote_x, double *remote_y, double *relative_azimuth_deg,
    double *relative_altitude_deg)
{
    double camera_azimuth, camera_altitude, relative_azimuth;
    double relative_altitude, width, height, half_width, half_height;
    double tangent_h, tangent_v;
    if (remote_x == NULL || remote_y == NULL ||
        relative_azimuth_deg == NULL || relative_altitude_deg == NULL)
        return false;
    camera_azimuth = fmod(heading_deg + mount_yaw_deg + pan_deg, 360.0);
    if (camera_azimuth < 0.0)
        camera_azimuth += 360.0;
    camera_altitude = pitch_deg + mount_pitch_deg - tilt_deg;
    relative_azimuth = main_wrap_angle_delta(target_bearing_deg,
                                              camera_azimuth);
    relative_altitude = target_tilt_deg - camera_altitude;
    width = fmax(1.0, (double)source_resolution.width);
    height = fmax(1.0, (double)source_resolution.height);
    half_width = width * 0.5;
    half_height = height * 0.5;
    tangent_h = fmax(1e-6, tan(horizontal_fov_deg *
        (3.14159265358979323846 / 360.0)));
    tangent_v = fmax(1e-6, tan(vertical_fov_deg *
        (3.14159265358979323846 / 360.0)));
    *remote_x = half_width + half_width *
        (tan(relative_azimuth * (3.14159265358979323846 / 180.0)) /
         tangent_h);
    *remote_y = half_height - half_height *
        (tan(relative_altitude * (3.14159265358979323846 / 180.0)) /
         tangent_v);
    *relative_azimuth_deg = relative_azimuth;
    *relative_altitude_deg = relative_altitude;
    return true;
}

size_t main_build_adsb_cues(const MainAdsbSnapshot *snapshot,
    MainResolution source_resolution, double heading_deg, double pitch_deg,
    double pan_deg, double tilt_deg, double mount_yaw_deg,
    double mount_pitch_deg, double horizontal_fov_deg,
    double guard_margin_deg, int box_width_px, int box_height_px,
    MainAdsbCue *cues, size_t capacity)
{
    size_t count = 0U;
    double vertical_fov, half_horizontal, half_vertical;
    double width, height, guard;
    if (snapshot == NULL || !snapshot->has_snapshot ||
        (snapshot->aircraft_count > 0U && snapshot->aircraft == NULL) ||
        (capacity > 0U && cues == NULL))
        return 0U;
    vertical_fov = main_horizontal_to_vertical_fov_deg(horizontal_fov_deg,
                                                       source_resolution);
    half_horizontal = horizontal_fov_deg * 0.5;
    half_vertical = vertical_fov * 0.5;
    guard = fmax(0.0, guard_margin_deg);
    width = fmax(1.0, (double)source_resolution.width);
    height = fmax(1.0, (double)source_resolution.height);
    for (size_t i = 0U; i < snapshot->aircraft_count; ++i)
    {
        const MainAdsbAircraft *row = &snapshot->aircraft[i];
        MainAdsbCue cue;
        double x, y, relative_azimuth, relative_altitude;
        if (!main_project_adsb_target_to_frame(row->bearing_deg,
            row->tilt_deg, heading_deg, pitch_deg, pan_deg, tilt_deg,
            mount_yaw_deg, mount_pitch_deg, horizontal_fov_deg,
            vertical_fov, source_resolution, &x, &y, &relative_azimuth,
            &relative_altitude))
            continue;
        if (fabs(relative_azimuth) > half_horizontal + guard ||
            fabs(relative_altitude) > half_vertical + guard)
            continue;
        if (count >= capacity)
            break;
        memset(&cue, 0, sizeof(cue));
        cue.remote_x = main_python_min(main_python_max(x, 0.0), width - 1.0);
        cue.remote_y = main_python_min(main_python_max(y, 0.0), height - 1.0);
        if (!main_string_copy(cue.squawk, sizeof(cue.squawk),
                row->squawk != NULL ? row->squawk : "") ||
            !main_string_copy(cue.callsign, sizeof(cue.callsign),
                row->callsign != NULL ? row->callsign : ""))
            continue;
        cue.has_range_km = row->has_range_km &&
            isfinite(row->range_km);
        cue.range_km = row->range_km;
        cue.box_width_px = box_width_px;
        cue.box_height_px = box_height_px;
        cue.relative_azimuth_deg = relative_azimuth;
        cue.relative_altitude_deg = relative_altitude;
        cues[count++] = cue;
    }
    return count;
}

const char *main_format_tracker_mode(int track_mode)
{
    return track_mode != 0 ? "TRACKING" : "OFF";
}

const char *main_format_tracker_type(int track_type)
{
    switch (track_type)
    {
    case 0x01: return "CORRELATION";
    case 0x02: return "EDGE";
    case 0x03: return "CENTROID";
    default: return "NA";
    }
}

static MainValue *main_object_get(const MainValue *value, const char *key)
{
    if (value == NULL || value->type != MAIN_VALUE_OBJECT || key == NULL)
        return NULL;
    for (size_t i = 0U; i < value->as.object.count; ++i)
    {
        MainObjectEntry *entry = &value->as.object.entries[i];
        if (entry->key != NULL && strcmp(entry->key, key) == 0)
            return entry->value;
    }
    for (size_t i = 0U; i < value->as.object.count; ++i)
    {
        MainObjectEntry *entry = &value->as.object.entries[i];
        if (entry->key != NULL && main_equal_ci(entry->key, key))
            return entry->value;
    }
    return NULL;
}

static MainValue *main_resolve_mapping_path(const MainValue *mapping,
                                             const char *path)
{
    char local[MAIN_PATH_CAPACITY];
    char *token, *next;
    MainValue *current = (MainValue *)mapping;
    if (path == NULL || !main_string_copy(local, sizeof(local), path))
        return NULL;
    token = local;
    while (token != NULL)
    {
        next = strchr(token, '.');
        if (next != NULL)
            *next++ = '\0';
        while (isspace((unsigned char)*token))
            ++token;
        size_t token_length = strlen(token);
        while (token_length > 0U &&
            isspace((unsigned char)token[token_length - 1U]))
            token[--token_length] = '\0';
        if (token_length == 0U || current == NULL)
            return NULL;
        if (current->type == MAIN_VALUE_OBJECT)
        {
            current = main_object_get(current, token);
        }
        else if (current->type == MAIN_VALUE_ARRAY)
        {
            char *end = NULL;
            long index;
            errno = 0;
            index = strtol(token, &end, 10);
            if (errno != 0 || end == token || *end != '\0' ||
                index < 0 || (size_t)index >= current->as.array.count)
                return NULL;
            current = &current->as.array.items[index];
        }
        else
        {
            return NULL;
        }
        token = next;
    }
    return current;
}

static bool main_value_as_double(const MainValue *value, double *number)
{
    if (value == NULL || number == NULL)
        return false;
    if (value->type == MAIN_VALUE_NUMBER)
    {
        *number = value->as.number;
        return true;
    }
    if (value->type == MAIN_VALUE_STRING && value->as.string != NULL)
    {
        char *end = NULL;
        double parsed;
        errno = 0;
        parsed = strtod(value->as.string, &end);
        while (end != NULL && isspace((unsigned char)*end))
            ++end;
        if (errno == 0 && end != value->as.string && end != NULL &&
            *end == '\0')
        {
            *number = parsed;
            return true;
        }
    }
    return false;
}

bool main_first_numeric_path(const MainValue *mapping,
    const char *const *paths, size_t path_count, double default_value,
    double *result)
{
    if (result == NULL || (path_count > 0U && paths == NULL))
        return false;
    for (size_t i = 0U; i < path_count; ++i)
    {
        MainValue *value = main_resolve_mapping_path(mapping, paths[i]);
        if (value != NULL && value->type != MAIN_VALUE_BOOL &&
            main_value_as_double(value, result))
            return true;
    }
    *result = default_value;
    return true;
}

static MainValue *main_value_clone(const MainValue *value)
{
    MainValue *copy;
    if (value == NULL)
        return NULL;
    copy = (MainValue *)calloc(1U, sizeof(*copy));
    if (copy == NULL)
        return NULL;
    copy->type = value->type;
    switch (value->type)
    {
    case MAIN_VALUE_NULL:
        break;
    case MAIN_VALUE_BOOL:
        copy->as.boolean = value->as.boolean;
        break;
    case MAIN_VALUE_NUMBER:
        copy->as.number = value->as.number;
        break;
    case MAIN_VALUE_STRING:
        copy->as.string = value->as.string;
        break;
    case MAIN_VALUE_OBJECT:
        copy->as.object.count = value->as.object.count;
        if (copy->as.object.count > 0U)
        {
            copy->as.object.entries = (MainObjectEntry *)calloc(
                copy->as.object.count, sizeof(MainObjectEntry));
            if (copy->as.object.entries == NULL)
            {
                free(copy);
                return NULL;
            }
            for (size_t i = 0U; i < copy->as.object.count; ++i)
            {
                const MainObjectEntry *source = &value->as.object.entries[i];
                copy->as.object.entries[i].key = source->key;
                copy->as.object.entries[i].value =
                    main_value_clone(source->value);
                if (source->value != NULL &&
                    copy->as.object.entries[i].value == NULL)
                {
                    for (size_t j = 0U; j < i; ++j)
                        main_value_free(copy->as.object.entries[j].value);
                    free(copy->as.object.entries);
                    free(copy);
                    return NULL;
                }
            }
        }
        break;
    case MAIN_VALUE_ARRAY:
        copy->as.array.count = value->as.array.count;
        if (copy->as.array.count > 0U)
        {
            copy->as.array.items = (MainValue *)calloc(
                copy->as.array.count, sizeof(MainValue));
            if (copy->as.array.items == NULL)
            {
                free(copy);
                return NULL;
            }
            for (size_t i = 0U; i < copy->as.array.count; ++i)
            {
                MainValue *item = main_value_clone(&value->as.array.items[i]);
                if (item == NULL)
                {
                    for (size_t j = 0U; j < i; ++j)
                        main_value_clear(&copy->as.array.items[j]);
                    free(copy->as.array.items);
                    free(copy);
                    return NULL;
                }
                copy->as.array.items[i] = *item;
                free(item);
            }
        }
        break;
    }
    return copy;
}

static void main_value_clear(MainValue *value)
{
    if (value == NULL)
        return;
    if (value->type == MAIN_VALUE_OBJECT)
    {
        for (size_t i = 0U; i < value->as.object.count; ++i)
            main_value_free(value->as.object.entries[i].value);
        free(value->as.object.entries);
    }
    else if (value->type == MAIN_VALUE_ARRAY)
    {
        for (size_t i = 0U; i < value->as.array.count; ++i)
            main_value_clear(&value->as.array.items[i]);
        free(value->as.array.items);
    }
    memset(value, 0, sizeof(*value));
}

void main_value_free(MainValue *value)
{
    if (value == NULL)
        return;
    main_value_clear(value);
    free(value);
}

static bool main_object_set_number(MainValue *object, const char *key,
                                   double number)
{
    MainValue *new_value;
    if (object == NULL || object->type != MAIN_VALUE_OBJECT || key == NULL)
        return false;
    for (size_t i = 0U; i < object->as.object.count; ++i)
    {
        if (object->as.object.entries[i].key != NULL &&
            strcmp(object->as.object.entries[i].key, key) == 0)
        {
            new_value = (MainValue *)calloc(1U, sizeof(*new_value));
            if (new_value == NULL)
                return false;
            new_value->type = MAIN_VALUE_NUMBER;
            new_value->as.number = number;
            main_value_free(object->as.object.entries[i].value);
            object->as.object.entries[i].value = new_value;
            return true;
        }
    }
    MainObjectEntry *entries = (MainObjectEntry *)realloc(
        object->as.object.entries,
        (object->as.object.count + 1U) * sizeof(MainObjectEntry));
    if (entries == NULL)
        return false;
    object->as.object.entries = entries;
    new_value = (MainValue *)calloc(1U, sizeof(*new_value));
    if (new_value == NULL)
        return false;
    new_value->type = MAIN_VALUE_NUMBER;
    new_value->as.number = number;
    object->as.object.entries[object->as.object.count].key = key;
    object->as.object.entries[object->as.object.count].value = new_value;
    ++object->as.object.count;
    return true;
}

static bool main_object_set_child(MainValue *object, const char *key,
                                  MainValue *child)
{
    if (object == NULL || object->type != MAIN_VALUE_OBJECT || key == NULL ||
        child == NULL)
        return false;
    for (size_t i = 0U; i < object->as.object.count; ++i)
    {
        if (object->as.object.entries[i].key != NULL &&
            strcmp(object->as.object.entries[i].key, key) == 0)
        {
            main_value_free(object->as.object.entries[i].value);
            object->as.object.entries[i].value = child;
            return true;
        }
    }
    MainObjectEntry *entries = (MainObjectEntry *)realloc(
        object->as.object.entries,
        (object->as.object.count + 1U) * sizeof(MainObjectEntry));
    if (entries == NULL)
        return false;
    object->as.object.entries = entries;
    object->as.object.entries[object->as.object.count].key = key;
    object->as.object.entries[object->as.object.count].value = child;
    ++object->as.object.count;
    return true;
}

static MainValue *main_empty_object(void)
{
    MainValue *value = (MainValue *)calloc(1U, sizeof(*value));
    if (value != NULL)
        value->type = MAIN_VALUE_OBJECT;
    return value;
}

static bool main_ensure_object_child(MainValue *parent, const char *key,
                                     MainValue **child)
{
    MainValue *existing = main_object_get(parent, key);
    if (existing != NULL && existing->type == MAIN_VALUE_OBJECT)
    {
        *child = existing;
        return true;
    }
    MainValue *replacement = main_empty_object();
    if (replacement == NULL)
        return false;
    if (!main_object_set_child(parent, key, replacement))
    {
        main_value_free(replacement);
        return false;
    }
    *child = replacement;
    return true;
}

static bool main_override_angles(MainValue *root, const char *topic_key,
                                 const char *angles_key, double heading)
{
    MainValue *body;
    MainValue *old_angles;
    MainValue *angles;
    size_t count = 3U;
    if (!main_ensure_object_child(root, topic_key, &body))
        return false;
    old_angles = main_object_get(body, angles_key);
    if (old_angles != NULL && old_angles->type == MAIN_VALUE_ARRAY &&
        old_angles->as.array.count > count)
        count = old_angles->as.array.count;
    angles = (MainValue *)calloc(1U, sizeof(*angles));
    if (angles == NULL)
        return false;
    angles->type = MAIN_VALUE_ARRAY;
    angles->as.array.items = (MainValue *)calloc(count, sizeof(MainValue));
    if (angles->as.array.items == NULL)
    {
        free(angles);
        return false;
    }
    angles->as.array.count = count;
    for (size_t i = 0U; i < count; ++i)
    {
        MainValue *item = old_angles != NULL &&
            old_angles->type == MAIN_VALUE_ARRAY &&
            i < old_angles->as.array.count
            ? main_value_clone(&old_angles->as.array.items[i]) : NULL;
        if (old_angles != NULL && old_angles->type == MAIN_VALUE_ARRAY &&
            i < old_angles->as.array.count && item == NULL)
        {
            main_value_free(angles);
            return false;
        }
        if (item != NULL)
        {
            angles->as.array.items[i] = *item;
            free(item);
        }
        else
        {
            angles->as.array.items[i].type = MAIN_VALUE_NULL;
        }
    }
    angles->as.array.items[2].type = MAIN_VALUE_NUMBER;
    angles->as.array.items[2].as.number = heading;
    if (!main_object_set_child(body, angles_key, angles))
    {
        main_value_free(angles);
        return false;
    }
    return true;
}

static bool main_override_position(MainValue *root, const char *topic_key,
                                   const MainNavigationOverride *config)
{
    MainValue *body, *position;
    if (!main_ensure_object_child(root, topic_key, &body) ||
        !main_ensure_object_child(body, "wgs84", &position))
        return false;
    return main_object_set_number(position, "lat", config->latitude_deg) &&
        main_object_set_number(position, "lon", config->longitude_deg) &&
        main_object_set_number(position, "alt_m", config->altitude_m);
}

bool main_apply_nav_override(const MainValue *snapshot,
    const MainNavigationOverride *config, MainValue **result,
    bool *result_is_owned)
{
    MainValue *copy;
    double heading;
    if (snapshot == NULL || config == NULL || result == NULL ||
        result_is_owned == NULL)
        return false;
    if (!config->heading_override_enabled && !config->gps_override_enabled)
    {
        *result = (MainValue *)snapshot;
        *result_is_owned = false;
        return true;
    }
    copy = main_value_clone(snapshot);
    if (copy == NULL)
        return false;
    heading = fmod(config->heading_deg, 360.0);
    if (heading < 0.0)
        heading += 360.0;
    if (config->heading_override_enabled &&
        (!main_override_angles(copy, "pure_ins", "angles_deg", heading) ||
         !main_override_angles(copy, "nav_para1", "euler_deg", heading) ||
         !main_object_set_number(copy, "heading", heading)))
    {
        main_value_free(copy);
        return false;
    }
    if (config->gps_override_enabled &&
        (!main_override_position(copy, "gps_para", config) ||
         !main_override_position(copy, "nav_para1", config) ||
         !main_object_set_number(copy, "lat", config->latitude_deg) ||
         !main_object_set_number(copy, "lon", config->longitude_deg) ||
         !main_object_set_number(copy, "alt_m", config->altitude_m)))
    {
        main_value_free(copy);
        return false;
    }
    *result = copy;
    *result_is_owned = true;
    return true;
}

bool main_format_imu_hud_value(const MainValue *value,
    const char *value_format, char *output, size_t capacity)
{
    char format[32];
    double number;
    if (output == NULL || capacity == 0U)
        return false;
    output[0] = '\0';
    if (!main_string_trim(format, sizeof(format),
            value_format != NULL ? value_format : "text"))
        return false;
    main_ascii_upper(format);
    if (value == NULL || value->type == MAIN_VALUE_NULL)
        return main_string_copy(output, capacity, "--");
    if (strcmp(format, "TEXT") == 0)
    {
        if (value->type == MAIN_VALUE_STRING)
        {
            if (!main_string_trim(output, capacity, value->as.string))
                return false;
            if (output[0] == '\0')
                return main_string_copy(output, capacity, "--");
            return true;
        }
        if (value->type == MAIN_VALUE_BOOL)
            return main_string_copy(output, capacity,
                value->as.boolean ? "True" : "False");
        if (value->type == MAIN_VALUE_NUMBER)
            return snprintf(output, capacity, "%.15g", value->as.number) >= 0 &&
                strlen(output) < capacity;
        return main_string_copy(output, capacity, "--");
    }
    if (value->type == MAIN_VALUE_BOOL)
        number = value->as.boolean ? 1.0 : 0.0;
    else if (!main_value_as_double(value, &number))
    {
        if (value->type == MAIN_VALUE_STRING &&
            main_string_trim(output, capacity, value->as.string))
        {
            if (output[0] == '\0')
                return main_string_copy(output, capacity, "--");
            return true;
        }
        return main_string_copy(output, capacity, "--");
    }
    if (strcmp(format, "SIGNED_DEG") == 0)
        return snprintf(output, capacity, "%+05.1f\xc2\xb0", number) >= 0 &&
            strlen(output) < capacity;
    if (strcmp(format, "UNSIGNED_DEG") == 0)
        return snprintf(output, capacity, "%05.1f\xc2\xb0", number) >= 0 &&
            strlen(output) < capacity;
    if (strcmp(format, "FLOAT1") == 0)
        return snprintf(output, capacity, "%04.1f", number) >= 0 &&
            strlen(output) < capacity;
    if (strcmp(format, "FLOAT2") == 0)
        return snprintf(output, capacity, "%05.2f", number) >= 0 &&
            strlen(output) < capacity;
    if (strcmp(format, "KNOTS") == 0)
        return snprintf(output, capacity, "%04.1f kn", number) >= 0 &&
            strlen(output) < capacity;
    if (strcmp(format, "INT") == 0)
        return snprintf(output, capacity, "%.0f", nearbyint(number)) >= 0 &&
            strlen(output) < capacity;
    if (strcmp(format, "LAT") == 0)
        return snprintf(output, capacity, "%+08.4f", number) >= 0 &&
            strlen(output) < capacity;
    if (strcmp(format, "LON") == 0)
        return snprintf(output, capacity, "%+09.4f", number) >= 0 &&
            strlen(output) < capacity;
    return snprintf(output, capacity, "%.2f", number) >= 0 &&
        strlen(output) < capacity;
}

bool main_build_imu_hud_section(const MainValue *snapshot,
    const MainImuHudSectionConfig *config, MainImuHudSection *section)
{
    if (snapshot == NULL || config == NULL || section == NULL ||
        (config->row_count > 0U && config->rows == NULL) ||
        config->row_count > MAIN_MAX_ROWS)
        return false;
    memset(section, 0, sizeof(*section));
    if (!main_string_copy(section->title, sizeof(section->title),
        config->title != NULL && config->title[0] != '\0'
            ? config->title : "IMU"))
        return false;
    main_ascii_upper(section->title);
    section->row_count = config->row_count;
    for (size_t i = 0U; i < config->row_count; ++i)
    {
        const MainImuHudRow *source = &config->rows[i];
        MainImuHudRowValue *target = &section->rows[i];
        if (!main_string_copy((char *)target->label,
                sizeof(target->label),
                source->label != NULL && source->label[0] != '\0'
                    ? source->label : "VALUE"))
            return false;
        main_ascii_upper(target->label);
        if (!main_format_imu_hud_value(
            main_resolve_mapping_path(snapshot, source->value_path),
            source->value_format, target->value, sizeof(target->value)))
            return false;
    }
    return true;
}

static bool main_status_normalize_into(const char *status,
    const char *fallback, char *output, size_t capacity)
{
    if (output == NULL || capacity == 0U)
        return false;
    if (status == NULL || status[0] == '\0')
        return main_string_copy(output, capacity, fallback);
    if (!main_string_trim(output, capacity, status))
        return false;
    main_ascii_upper(output);
    if (output[0] == '\0')
        return main_string_copy(output, capacity, fallback);
    return true;
}

static const char *main_status_normalize(const char *status,
                                         const char *fallback)
{
    static char normalized[MAIN_STRING_CAPACITY];
    if (!main_status_normalize_into(status, fallback, normalized,
                                    sizeof(normalized)))
        return fallback;
    return normalized;
}

bool main_build_cce_statuses(const MainCceSnapshot *snapshot, bool fresh,
                             MainCceStatuses *statuses)
{
    static const char *const article_labels[] = {
        "M1.4", "M1.2", "M1.1", "M1.3",
        "M2.4", "M2.2", "M2.1", "M2.3"
    };
    static const char *const bcu_labels[] = {
        "TOP_LFT", "TOP_RGHT", "BTM_LFT", "BTM_RGHT"
    };
    if (statuses == NULL)
        return false;
    memset(statuses, 0, sizeof(*statuses));
    statuses->article_count = sizeof(article_labels) / sizeof(article_labels[0]);
    statuses->bcu_count = sizeof(bcu_labels) / sizeof(bcu_labels[0]);
    for (size_t i = 0U; i < statuses->article_count; ++i)
    {
        (void)main_string_copy(statuses->article_statuses[i].label,
            sizeof(statuses->article_statuses[i].label), article_labels[i]);
        (void)main_string_copy(statuses->article_statuses[i].status,
            sizeof(statuses->article_statuses[i].status), "NONE");
    }
    for (size_t i = 0U; i < statuses->bcu_count; ++i)
    {
        (void)main_string_copy(statuses->bcu_statuses[i].label,
            sizeof(statuses->bcu_statuses[i].label), bcu_labels[i]);
        (void)main_string_copy(statuses->bcu_statuses[i].status,
            sizeof(statuses->bcu_statuses[i].status), "----");
    }
    if (!fresh || snapshot == NULL)
        return true;
    for (size_t i = 0U; i < snapshot->article_count &&
         i < MAIN_MAX_ARTICLES; ++i)
    {
        const char *label = snapshot->articles[i].slot_label;
        const char *status = main_status_normalize(
            snapshot->articles[i].status, "NONE");
        if (label == NULL ||
            !(strcmp(status, "NONE") == 0 || strcmp(status, "AVL") == 0 ||
              strcmp(status, "ACTIVE") == 0 ||
              strcmp(status, "MISFIRE") == 0))
            continue;
        for (size_t j = 0U; j < statuses->article_count; ++j)
        {
            if (main_equal_ci(label, statuses->article_statuses[j].label))
            {
                (void)main_string_copy(statuses->article_statuses[j].status,
                    sizeof(statuses->article_statuses[j].status), status);
                break;
            }
        }
    }
    if (snapshot->has_cce_snapshot)
    {
        const char *selected_location = snapshot->selected_article_location;
        const char *selected_status = main_status_normalize(
            snapshot->selected_article_status, "NONE");
        if (selected_location != NULL &&
            (strcmp(selected_status, "NONE") == 0 ||
             strcmp(selected_status, "AVL") == 0 ||
             strcmp(selected_status, "ACTIVE") == 0 ||
             strcmp(selected_status, "MISFIRE") == 0))
        {
            for (size_t i = 0U; i < statuses->article_count; ++i)
            {
                if (main_equal_ci(selected_location,
                                  statuses->article_statuses[i].label))
                {
                    (void)main_string_copy(
                        statuses->article_statuses[i].status,
                        sizeof(statuses->article_statuses[i].status),
                        selected_status);
                    break;
                }
            }
        }
    }
    static const size_t bcu_index_for_source[] = {0U, 1U, 2U, 3U};
    for (size_t i = 0U; i < statuses->bcu_count; ++i)
    {
        int count = snapshot->bcu_counts[bcu_index_for_source[i]];
        if (count >= 0)
            (void)snprintf(statuses->bcu_statuses[i].status,
                sizeof(statuses->bcu_statuses[i].status), "%d", count);
    }
    return true;
}

bool main_should_start_bcu_puncture_timer(
    const MainCceStatuses *previous, const MainCceStatuses *current,
    bool has_previous_bcu_request, bool previous_bcu_request,
    bool current_bcu_request)
{
    if (previous == NULL || current == NULL || !has_previous_bcu_request ||
        !previous_bcu_request || current_bcu_request)
        return false;
    for (size_t i = 0U; i < current->article_count; ++i)
    {
        const MainNamedStatus *now = &current->article_statuses[i];
        for (size_t j = 0U; j < previous->article_count; ++j)
        {
            const MainNamedStatus *before = &previous->article_statuses[j];
            if (main_equal_ci(now->label, before->label) &&
                strcmp(before->status, "AVL") == 0 &&
                strcmp(now->status, "ACTIVE") == 0)
                return true;
        }
    }
    return false;
}

size_t main_articles_activated_from_avl(const MainCceStatuses *previous,
    const MainCceStatuses *current, char (*labels)[16], size_t capacity)
{
    size_t count = 0U;
    if (previous == NULL || current == NULL ||
        (capacity > 0U && labels == NULL))
        return 0U;
    for (size_t i = 0U; i < current->article_count; ++i)
    {
        const MainNamedStatus *now = &current->article_statuses[i];
        for (size_t j = 0U; j < previous->article_count; ++j)
        {
            const MainNamedStatus *before = &previous->article_statuses[j];
            if (main_equal_ci(now->label, before->label) &&
                strcmp(before->status, "AVL") == 0 &&
                strcmp(now->status, "ACTIVE") == 0)
            {
                if (count < capacity)
                {
                    (void)main_string_copy(labels[count], 16U, now->label);
                    main_ascii_upper(labels[count]);
                }
                ++count;
                break;
            }
        }
    }
    return count;
}

bool main_get_camera_offset_mm(const MainCameraGeometryOffsets *config,
    const char *camera_key, double *x, double *y)
{
    if (config == NULL || x == NULL || y == NULL)
        return false;
    if (camera_key != NULL && strcmp(camera_key, "day") == 0)
    {
        *x = config->day_x;
        *y = config->day_y;
    }
    else if (camera_key != NULL && strcmp(camera_key, "low_light") == 0)
    {
        *x = config->low_light_x;
        *y = config->low_light_y;
    }
    else if (camera_key != NULL && strcmp(camera_key, "thermal") == 0)
    {
        *x = config->thermal_x;
        *y = config->thermal_y;
    }
    else
    {
        *x = 0.0;
        *y = 0.0;
    }
    return true;
}

bool main_get_spotlight_offset_mm(const MainSpotlightOffsets *config,
    const char *offset_key, double *x, double *y)
{
    if (config == NULL || x == NULL || y == NULL)
        return false;
    if (offset_key != NULL && strcmp(offset_key, "M1") == 0)
    {
        *x = config->m1_x;
        *y = config->m1_y;
    }
    else if (offset_key != NULL && strcmp(offset_key, "M2") == 0)
    {
        *x = config->m2_x;
        *y = config->m2_y;
    }
    else if (offset_key != NULL && strcmp(offset_key, "M3") == 0)
    {
        *x = config->m3_x;
        *y = config->m3_y;
    }
    else if (offset_key != NULL && strcmp(offset_key, "M4") == 0)
    {
        *x = config->m4_x;
        *y = config->m4_y;
    }
    else
    {
        return false;
    }
    return true;
}

bool main_get_selected_article_reticle_offset_mm(
    const MainSpotlightOffsets *config, const char *selected_article_label,
    double *x, double *y)
{
    static const char *const labels[] = {
        "M1.4", "M1.2", "M1.1", "M1.3",
        "M2.4", "M2.2", "M2.1", "M2.3"
    };
    static const char *const keys[] = {
        "M2", "M2", "M1", "M1", "M4", "M4", "M3", "M3"
    };
    char normalized[16];
    if (selected_article_label == NULL ||
        !main_string_trim(normalized, sizeof(normalized),
                          selected_article_label))
        return false;
    main_ascii_upper(normalized);
    for (size_t i = 0U; i < sizeof(labels) / sizeof(labels[0]); ++i)
    {
        if (strcmp(normalized, labels[i]) == 0)
            return main_get_spotlight_offset_mm(config, keys[i], x, y);
    }
    return false;
}

static const char *main_lookup_panel_input(const MainPanelSnapshot *snapshot,
                                            const char *name, int *value)
{
    if (snapshot == NULL || name == NULL ||
        (snapshot->input_count > 0U && snapshot->inputs == NULL))
        return NULL;
    for (size_t i = 0U; i < snapshot->input_count; ++i)
    {
        const MainPanelInput *input = &snapshot->inputs[i];
        if (input->name != NULL && main_equal_ci(input->name, name))
        {
            if (value != NULL)
                *value = input->has_value ? input->value : 0;
            return input->name;
        }
    }
    return NULL;
}

bool main_panel_input_active(const MainPanelSnapshot *snapshot,
                             const char *name)
{
    int value = 0;
    return main_lookup_panel_input(snapshot, name, &value) != NULL &&
        value != 0;
}

const char *main_panel_skr_tgt_spd(const MainPanelSnapshot *snapshot)
{
    if (main_panel_input_active(snapshot, "TARGET_SPEED_FAST"))
        return "FAST";
    if (main_panel_input_active(snapshot, "TARGET_SPEED_SLOW"))
        return "SLOW";
    return "OFF";
}

const char *main_panel_skr_chase(const MainPanelSnapshot *snapshot)
{
    if (main_panel_input_active(snapshot, "CHASE_HEAD"))
        return "HEAD";
    if (main_panel_input_active(snapshot, "CHASE_TAIL"))
        return "TAIL";
    return "OFF";
}

const char *main_panel_skr_heat_fil(const MainPanelSnapshot *snapshot)
{
    return main_panel_input_active(snapshot, "HEAT_FILTER_ON") ? "ON" : "OFF";
}

const char *main_panel_engagement_status(const MainPanelSnapshot *snapshot)
{
    return main_panel_input_active(snapshot, "COMBAT") ? "CMBT" : "STBY";
}

const char *main_panel_launch_status(const MainPanelSnapshot *snapshot)
{
    return main_panel_input_active(snapshot, "LAUNCH_KEY_EN") ? "ARMD" : "SAFE";
}

const char *main_engagement_status_from_cce(const MainCceSnapshot *snapshot,
    bool fresh, bool *requested_unconfirmed)
{
    const char *requested;
    const char *confirmed;
    if (requested_unconfirmed == NULL)
        return "STBY";
    *requested_unconfirmed = false;
    if (!fresh || snapshot == NULL)
        return "STBY";
    requested = main_status_normalize(snapshot->fcs_requested_mode,
                                      "UNKNOWN");
    char confirmed_copy[MAIN_STRING_CAPACITY];
    if (!main_status_normalize_into(snapshot->fcs_confirmed_mode, "UNKNOWN",
                                    confirmed_copy, sizeof(confirmed_copy)))
        return "STBY";
    confirmed = confirmed_copy;
    if (strcmp(requested, "COMBAT") == 0 &&
        strcmp(confirmed, "COMBAT") != 0)
    {
        *requested_unconfirmed = true;
        return "CMBT";
    }
    return strcmp(confirmed, "COMBAT") == 0 ? "CMBT" : "STBY";
}

static const char *main_wcs_link_state(const MainWcsSnapshot *snapshot,
                                       const char *name)
{
    if (snapshot == NULL || name == NULL ||
        (snapshot->link_count > 0U && snapshot->links == NULL))
        return NULL;
    for (size_t i = 0U; i < snapshot->link_count; ++i)
    {
        const MainWcsLink *link = &snapshot->links[i];
        /* main.py: links.get(link_name), an exact key match. */
        if (link->name != NULL && strcmp(name, link->name) == 0)
            return link->state != NULL && link->state[0] != '\0'
                ? link->state : link->status;
    }
    return NULL;
}

bool main_wcs_link_state_ok(const MainWcsSnapshot *snapshot,
    const char *link_name, bool *has_state)
{
    static const char *const ok_states[] = {
        "OK", "GOOD", "CONNECTED", "ONLINE", "UP", "TRUE", "1"};
    static const char *const bad_states[] = {
        "STALE", "LOST", "DISABLED", "UNKNOWN", "DOWN", "FALSE", "0"};
    char state[MAIN_STRING_CAPACITY];
    const char *raw = main_wcs_link_state(snapshot, link_name);
    if (has_state != NULL)
        *has_state = false;
    if (raw == NULL || !main_string_trim(state, sizeof(state), raw))
        return false;
    main_ascii_upper(state);
    /* main.py _wcs_link_state_ok(): any other text is None (no state). */
    for (size_t i = 0U; i < sizeof(ok_states) / sizeof(ok_states[0]); ++i)
        if (strcmp(state, ok_states[i]) == 0)
        {
            if (has_state != NULL)
                *has_state = true;
            return true;
        }
    for (size_t i = 0U; i < sizeof(bad_states) / sizeof(bad_states[0]); ++i)
        if (strcmp(state, bad_states[i]) == 0)
        {
            if (has_state != NULL)
                *has_state = true;
            return false;
        }
    return false;
}

const char *main_tracking_status_from_wcs(const char *tracker_mode,
    bool estop_active, bool motion_permitted)
{
    char mode[MAIN_STRING_CAPACITY];
    static const char *const accepted[] = {
        "OFF", "WAITING", "TRACKING", "HOLDING", "LOST_TRACK",
        "INVALID", "DISABLED"
    };
    if (tracker_mode == NULL ||
        !main_string_trim(mode, sizeof(mode), tracker_mode))
        return "NA";
    main_ascii_upper(mode);
    for (size_t i = 0U; i < sizeof(accepted) / sizeof(accepted[0]); ++i)
        if (strcmp(mode, accepted[i]) == 0)
            return accepted[i];
    if (estop_active || !motion_permitted)
        return "NA";
    return "NA";
}

const char *main_resolved_tracking_status_from_wcs(
    const MainWcsSnapshot *snapshot)
{
    const char *status;
    static const char *const valid[] = {
        "LOCKED", "ALIGNING", "TRACKING", "HOLDING", "WAITING",
        "LOST_TRACK", "OFF", "DISABLED", "INVALID", "NA"
    };
    if (snapshot == NULL)
        return "NA";
    status = snapshot->control_tracking_status;
    if (status != NULL)
    {
        char normalized[MAIN_STRING_CAPACITY];
        if (main_string_trim(normalized, sizeof(normalized), status))
        {
            main_ascii_upper(normalized);
            for (size_t i = 0U; i < sizeof(valid) / sizeof(valid[0]); ++i)
                if (strcmp(normalized, valid[i]) == 0)
                    return main_tracking_status_from_wcs(status,
                        snapshot->control_estop_active,
                        snapshot->control_motion_permitted);
        }
    }
    return main_tracking_status_from_wcs(
        snapshot->control_tracker_mode != NULL
            ? snapshot->control_tracker_mode : "OFF",
        snapshot->control_estop_active,
        snapshot->control_motion_permitted);
}

bool main_wcs_status_link_ok(const MainWcsSnapshot *snapshot, bool fresh)
{
    return fresh && snapshot != NULL;
}

bool main_wcs_drive_tracking_active(const MainWcsSnapshot *snapshot,
                                     bool fresh)
{
    return fresh && snapshot != NULL &&
        snapshot->control_tracker_mode != NULL &&
        main_equal_ci(snapshot->control_tracker_mode, "TRACKING") &&
        snapshot->control_slew_source != NULL &&
        main_equal_ci(snapshot->control_slew_source, "TRACKER") &&
        snapshot->control_motion_permitted &&
        !snapshot->control_estop_active;
}

void main_free_video_unavailable_frame(MainBgrImage *frame)
{
    if (frame == NULL)
        return;
    free(frame->pixels);
    memset(frame, 0, sizeof(*frame));
}

static unsigned char main_interpolate_channel(const MainBgrImageView *image,
    int x0, int x1, int y0, int y1, double fx, double fy, size_t channel)
{
    double p00 = image->pixels[(size_t)y0 * image->stride +
        (size_t)x0 * 3U + channel];
    double p10 = image->pixels[(size_t)y0 * image->stride +
        (size_t)x1 * 3U + channel];
    double p01 = image->pixels[(size_t)y1 * image->stride +
        (size_t)x0 * 3U + channel];
    double p11 = image->pixels[(size_t)y1 * image->stride +
        (size_t)x1 * 3U + channel];
    double top = p00 + (p10 - p00) * fx;
    double bottom = p01 + (p11 - p01) * fx;
    double value = top + (bottom - top) * fy;
    return (unsigned char)fmin(255.0, fmax(0.0, nearbyint(value)));
}

/* Text and backing are drawn with the shared bgr_draw module (5x7 font). */
#define MAIN_GLYPH_H BGR_GLYPH_H

static BgrCanvas main_canvas(MainBgrImage *frame)
{
    BgrCanvas canvas = {.pixels = frame->pixels, .width = frame->width,
                        .height = frame->height, .stride = frame->stride};
    return canvas;
}

static int main_text_width_px(const char *text, int scale)
{
    return bgr_text_width(text, scale);
}

/* Largest scale (<= preferred, >= 1) at which `text` fits `max_width`. */
static int main_text_fit_scale(const char *text, int preferred, int max_width)
{
    int scale = preferred > 0 ? preferred : 1;
    while (scale > 1 && main_text_width_px(text, scale) > max_width)
        --scale;
    return scale;
}

/* Darkens a rectangle to 45 % (a translucent backing, like the HUD banner). */
static void main_frame_darken(MainBgrImage *frame, int x, int y, int w, int h)
{
    BgrCanvas canvas = main_canvas(frame);
    bgr_darken_rect(&canvas, x, y, w, h, 45U);
}

/* Draws `text` with its top-left at (x, y); clipped to the frame. */
static void main_frame_text(MainBgrImage *frame, const char *text, int x, int y,
                            int scale, const unsigned char bgr[3])
{
    BgrCanvas canvas = main_canvas(frame);
    bgr_text(&canvas, text, x, y, scale, bgr);
}

/* Title (large, white) and detail lines (smaller, light grey), centred as one
 * block on a darkened backing.  Skipped when the block cannot fit vertically,
 * so tiny frames stay background-only. */
static void main_draw_unavailable_text(MainBgrImage *frame, const char *title,
    const char *const *detail_lines, size_t detail_count)
{
    static const unsigned char white[3] = {255U, 255U, 255U};
    static const unsigned char grey[3] = {200U, 206U, 206U};
    bool has_title = title != NULL && title[0] != '\0';
    int max_width = frame->width * 9 / 10;
    int title_scale = main_text_fit_scale(title, frame->height / 135, max_width);
    int detail_scale = title_scale / 2 > 0 ? title_scale / 2 : 1;
    int lines = 0, block_width = 0, block_height = 0;

    for (size_t i = 0U; i < detail_count; ++i)
        if (detail_lines[i] != NULL && detail_lines[i][0] != '\0')
        {
            int fit = main_text_fit_scale(detail_lines[i], detail_scale, max_width);
            if (fit < detail_scale)
                detail_scale = fit;
            ++lines;
        }
    if (!has_title && lines == 0)
        return;
    if (has_title)
    {
        block_width = main_text_width_px(title, title_scale);
        block_height = MAIN_GLYPH_H * title_scale;
    }
    for (size_t i = 0U; i < detail_count; ++i)
        if (detail_lines[i] != NULL && detail_lines[i][0] != '\0')
        {
            int width = main_text_width_px(detail_lines[i], detail_scale);
            if (width > block_width)
                block_width = width;
        }
    if (lines > 0)
        block_height += (has_title ? 4 * title_scale : 0) +
                        lines * MAIN_GLYPH_H * detail_scale +
                        (lines - 1) * 4 * detail_scale;

    int pad = 3 * title_scale;
    if (block_height + 2 * pad > frame->height)
        return;
    int y = (frame->height - block_height) / 2;
    main_frame_darken(frame, (frame->width - block_width) / 2 - pad, y - pad,
                      block_width + 2 * pad, block_height + 2 * pad);
    if (has_title)
    {
        main_frame_text(frame, title,
                        (frame->width - main_text_width_px(title, title_scale)) / 2,
                        y, title_scale, white);
        y += MAIN_GLYPH_H * title_scale + 4 * title_scale;
    }
    for (size_t i = 0U; i < detail_count; ++i)
    {
        const char *line = detail_lines[i];
        if (line == NULL || line[0] == '\0')
            continue;
        main_frame_text(frame, line,
                        (frame->width - main_text_width_px(line, detail_scale)) / 2,
                        y, detail_scale, grey);
        y += MAIN_GLYPH_H * detail_scale + 4 * detail_scale;
    }
}

bool main_build_video_unavailable_frame(int width, int height,
    const char *title, const char *const *detail_lines, size_t detail_count,
    const MainBgrImageView *background, MainBgrImage *frame)
{
    int frame_width = width > 0 ? width : 1;
    int frame_height = height > 0 ? height : 1;
    size_t stride;
    size_t byte_count;
    bool has_background;
    if (frame == NULL || (detail_count > 0U && detail_lines == NULL) ||
        (size_t)frame_width > SIZE_MAX / 3U)
        return false;
    stride = (size_t)frame_width * 3U;
    if ((size_t)frame_height > SIZE_MAX / stride)
        return false;
    byte_count = stride * (size_t)frame_height;
    memset(frame, 0, sizeof(*frame));
    frame->pixels = (unsigned char *)malloc(byte_count);
    if (frame->pixels == NULL)
        return false;
    frame->width = frame_width;
    frame->height = frame_height;
    frame->stride = stride;
    has_background = background != NULL && background->pixels != NULL &&
        background->width > 0 && background->height > 0 &&
        background->channels >= 3 &&
        background->stride >= (size_t)background->width * 3U;
    for (size_t i = 0U; i < byte_count; i += 3U)
    {
        frame->pixels[i] = has_background ? 0U : 24U;
        frame->pixels[i + 1U] = has_background ? 0U : 18U;
        frame->pixels[i + 2U] = has_background ? 0U : 18U;
    }
    if (!has_background)
    {
        main_draw_unavailable_text(frame, title, detail_lines, detail_count);
        return true;
    }
    double scale = fmin((double)frame_width / (double)background->width,
                        (double)frame_height / (double)background->height);
    int scaled_width = (int)nearbyint((double)background->width * scale);
    int scaled_height = (int)nearbyint((double)background->height * scale);
    if (scaled_width < 1)
        scaled_width = 1;
    if (scaled_height < 1)
        scaled_height = 1;
    if (scaled_width > frame_width)
        scaled_width = frame_width;
    if (scaled_height > frame_height)
        scaled_height = frame_height;
    int offset_x = (frame_width - scaled_width) / 2;
    int offset_y = (frame_height - scaled_height) / 2;
    for (int dy = 0; dy < scaled_height; ++dy)
    {
        double source_y = ((double)dy + 0.5) *
            (double)background->height / (double)scaled_height - 0.5;
        int y0 = (int)floor(source_y);
        double fy = source_y - (double)y0;
        if (y0 < 0)
        {
            y0 = 0;
            fy = 0.0;
        }
        int y1 = y0 + 1;
        if (y1 >= background->height)
            y1 = background->height - 1;
        for (int dx = 0; dx < scaled_width; ++dx)
        {
            double source_x = ((double)dx + 0.5) *
                (double)background->width / (double)scaled_width - 0.5;
            int x0 = (int)floor(source_x);
            double fx = source_x - (double)x0;
            if (x0 < 0)
            {
                x0 = 0;
                fx = 0.0;
            }
            int x1 = x0 + 1;
            if (x1 >= background->width)
                x1 = background->width - 1;
            size_t destination = (size_t)(offset_y + dy) * stride +
                (size_t)(offset_x + dx) * 3U;
            for (size_t channel = 0U; channel < 3U; ++channel)
                frame->pixels[destination + channel] =
                    main_interpolate_channel(background, x0, x1, y0, y1,
                                              fx, fy, channel);
        }
    }
    main_draw_unavailable_text(frame, title, detail_lines, detail_count);
    return true;
}

int main_run_runtime_backend(const MainRuntimeBackend *backend,
                             int argc, char **argv)
{
    char error[MAIN_STRING_CAPACITY];
    bool initialized = false;
    bool should_quit = false;
    if (backend == NULL || backend->load_configuration == NULL ||
        backend->initialize == NULL || backend->step == NULL)
    {
        (void)fprintf(stderr,
            "[ERROR] Native main runtime backend is incomplete.\n");
        return 2;
    }
    (void)printf("[INFO] Main Display runtime\n");
    error[0] = '\0';
    if (!backend->load_configuration(backend->context, error,
                                     sizeof(error)))
    {
        (void)fprintf(stderr, "[ERROR] Configuration failed: %s\n",
            error[0] != '\0' ? error : "unspecified error");
        return 1;
    }
    error[0] = '\0';
    if (!backend->initialize(backend->context, argc, argv,
                             error, sizeof(error)))
    {
        (void)fprintf(stderr, "[ERROR] Initialization failed: %s\n",
            error[0] != '\0' ? error : "unspecified error");
        if (backend->shutdown != NULL)
            backend->shutdown(backend->context);
        return 1;
    }
    initialized = true;
    while (!should_quit)
    {
        error[0] = '\0';
        if (!backend->step(backend->context, &should_quit,
                           error, sizeof(error)))
        {
            (void)fprintf(stderr, "[ERROR] Runtime step failed: %s\n",
                error[0] != '\0' ? error : "unspecified error");
            if (initialized && backend->shutdown != NULL)
                backend->shutdown(backend->context);
            return 1;
        }
    }
    if (initialized && backend->shutdown != NULL)
        backend->shutdown(backend->context);
    return 0;
}

const char *main_format_detection_mode(int detection_mode)
{
    switch (detection_mode)
    {
    case 0x03: return "DRONE";
    case 0x04: return "AIRCRAFT";
    case 0x05: return "NONE";
    case 0x06: return "ALL";
    case 0x07: return "BIRD";
    case 0x08: return "FIGHTER JET";
    default: return "NA";
    }
}

/* ======================================================================
 * Independent diagnostic services (see main.h).
 * ====================================================================== */

#define MAIN_OPENCV_CAP_FFMPEG 1900   /* cv::CAP_FFMPEG */

struct MainServices
{
    AppConfig config;
    Logger log;
    bool log_ok;
    pthread_mutex_t mutex;          /* guards source list + generation */
    bool mutex_ok;

    VmCaptureBackend capture_backend;
    VideoSourcesBackend sources_backend;
    VideoSourcesSettings source_settings;
    VideoSession video;
    bool video_initialized, video_started;
    LocalVideoSourceScanner scanner;
    bool scanner_initialized, scanner_pending;
    bool pending_internal;
    double internal_deadline;       /* CLOCK_MONOTONIC s */
    VideoSource configured[VIDEO_SOURCES_MAX_SOURCES];
    size_t configured_count;
    VideoSource local[VIDEO_SOURCES_MAX_SOURCES];
    VideoSource sources[VIDEO_SOURCES_MAX_SOURCES];
    size_t source_count;
    uint64_t source_generation;

    CameraMulticastTelemetryReceiver camera;
    ImuMulticastReceiver imu;
    CceStatusMulticastReceiver cce;
    WcsStatusMulticastReceiver wcs;
    JoystickDropListener *joystick;
    TrackerPublish *tracker_publish;
    DriveMulticastTelemetryReceiver drive;
    PanelIoController panel;
    RadarTrackerModule radar;
    AdsbTrackerModule adsb;
    bool camera_init, imu_init, drive_init, panel_init, radar_init, adsb_init;
    bool camera_started, imu_started, drive_started, panel_started;
    bool radar_started, adsb_started;
    bool cce_init, cce_started, wcs_init, wcs_started, joystick_started;
    char camera_error[MAIN_DIAG_TEXT], imu_error[MAIN_DIAG_TEXT];
    char drive_error[MAIN_DIAG_TEXT], panel_error[MAIN_DIAG_TEXT];
    char radar_error[MAIN_DIAG_TEXT], adsb_error[MAIN_DIAG_TEXT];
    char cce_error[MAIN_DIAG_TEXT], wcs_error[MAIN_DIAG_TEXT];
    char joystick_error[MAIN_DIAG_TEXT], tracker_publish_error[MAIN_DIAG_TEXT];
    bool started;
};

const char *main_link_state_name(MainLinkState state)
{
    switch (state)
    {
    case MAIN_LINK_DISABLED: return "OFF";
    case MAIN_LINK_ERROR: return "ERROR";
    case MAIN_LINK_NO_DATA: return "NO DATA";
    case MAIN_LINK_STALE: return "STALE";
    case MAIN_LINK_OK: return "OK";
    }
    return "?";
}

static double main_monotonic_sec(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0.0;
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

static double main_wall_sec(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_REALTIME, &now) != 0)
        return 0.0;
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

static void main_services_lifecycle(MainServices *services,
    const char *component, const char *event, const char *detail)
{
    if (services->log_ok)
        logger_lifecycle(&services->log, component, event,
                         detail != NULL ? detail : "");
}

/* Case-insensitive dotted path with numeric list indexes, as
 * main.py _resolve_mapping_path(). */
static const MtJson *main_json_path(const MtJson *root, const char *path)
{
    const MtJson *current = root;
    const char *cursor = path;
    while (current != NULL && *cursor != '\0')
    {
        char token[64];
        size_t length = strcspn(cursor, ".");
        if (length == 0U || length >= sizeof(token))
            return NULL;
        memcpy(token, cursor, length);
        token[length] = '\0';
        cursor += length;
        if (*cursor == '.')
            ++cursor;
        if (current->type == MT_JSON_OBJECT)
        {
            const MtJson *match = NULL;
            for (size_t i = 0U; i < current->as.object.count; ++i)
            {
                const MtJsonMember *member = &current->as.object.items[i];
                if (strcmp(member->key, token) == 0)
                {
                    match = member->value;
                    break;
                }
                if (match == NULL && main_equal_ci(member->key, token))
                    match = member->value;
            }
            current = match;
        }
        else if (current->type == MT_JSON_ARRAY)
        {
            char *end;
            long index = strtol(token, &end, 10);
            if (*end != '\0' || index < 0 ||
                (size_t)index >= current->as.array.count)
                return NULL;
            current = current->as.array.items[index];
        }
        else
            return NULL;
    }
    return current;
}

static bool main_json_first_number(const MtJson *root,
    const char *const *paths, size_t count, double *value)
{
    for (size_t i = 0U; i < count; ++i)
        if (mt_json_as_double(main_json_path(root, paths[i]), value) &&
            isfinite(*value))
            return true;
    return false;
}

/* Age and freshness of a receiver from its CLOCK_MONOTONIC accept stamp,
 * so wall-clock steps (NTP, GPS time set, VM resync) cannot make stale data
 * look fresh or fresh data look stale. */
static double main_monotonic_age_sec(double last_monotonic_ms, double now_ms)
{
    return last_monotonic_ms > 0.0 ? (now_ms - last_monotonic_ms) / 1000.0 : -1.0;
}

static bool main_age_fresh(double age_sec, double staleness_ms)
{
    return age_sec >= 0.0 && age_sec * 1000.0 <= staleness_ms;
}

static void main_link_fill(MainLinkHealth *health, bool enabled,
    bool running, double age_sec, bool fresh, uint64_t rx_count,
    uint64_t error_count, const char *detail)
{
    memset(health, 0, sizeof(*health));
    health->age_sec = age_sec;
    health->rx_count = rx_count;
    health->error_count = error_count;
    if (!enabled)
        health->state = MAIN_LINK_DISABLED;
    else if (!running)
        health->state = MAIN_LINK_ERROR;
    else if (age_sec < 0.0)
        health->state = MAIN_LINK_NO_DATA;
    else
        health->state = fresh ? MAIN_LINK_OK : MAIN_LINK_STALE;
    if (detail != NULL && detail[0] != '\0')
        (void)snprintf(health->detail, sizeof(health->detail), "%s", detail);
    else if (!enabled)
        (void)snprintf(health->detail, sizeof(health->detail),
                       "disabled in configuration");
    else if (!running)
        (void)snprintf(health->detail, sizeof(health->detail), "not running");
}

static void main_session_source_from(const VideoSource *source,
                                     VmSessionSource *output)
{
    VideoSourceMetadata metadata;
    memset(output, 0, sizeof(*output));
    (void)snprintf(output->label, sizeof(output->label), "%s", source->label);
    if (source->target.kind == VIDEO_SOURCE_TARGET_PATH)
    {
        output->kind = VM_SOURCE_PATH;
        (void)snprintf(output->path, sizeof(output->path), "%s",
                       source->target.path);
    }
    else
    {
        output->kind = VM_SOURCE_INDEX;
        output->index = source->target.index;
    }
    output->has_backend =
        source->target.backend != VIDEO_SOURCES_BACKEND_DEFAULT;
    output->backend = output->has_backend ? source->target.backend : 0;
    output->is_sdi = video_sources_describe(source, &metadata) &&
                     metadata.is_sdi;
    /* Network streams (rtsp/http/tcp/udp...) go straight to FFmpeg, which
     * honours the open timeout.  "Any backend" would also try OpenCV's
     * image-sequence reader on the URL and log a misleading error. */
    if (!output->has_backend && (metadata.kind == VIDEO_SOURCE_KIND_RTSP ||
                                 metadata.kind == VIDEO_SOURCE_KIND_NETWORK))
    {
        output->has_backend = true;
        output->backend = MAIN_OPENCV_CAP_FFMPEG;
    }
}

/* Copies s->sources into the session; caller holds s->mutex. */
static void main_services_push_sources_locked(MainServices *services)
{
    VmSessionSource session_sources[VM_SESSION_MAX_SOURCES];
    size_t count = services->source_count < VM_SESSION_MAX_SOURCES
        ? services->source_count : VM_SESSION_MAX_SOURCES;
    for (size_t i = 0U; i < count; ++i)
        main_session_source_from(&services->sources[i], &session_sources[i]);
    (void)video_session_set_sources(&services->video, session_sources, count);
    ++services->source_generation;
}

static int main_services_fallback_index(const MainServices *services)
{
    int index = services->config.video.default_source_index;
    if (index < 0 || (size_t)index >= services->configured_count)
        index = 0;
    return services->configured_count > 0U ? index : -1;
}

static void main_services_video_options(const AppConfig *config,
                                        VmSessionOptions *options)
{
    video_session_options_init(options);
    options->open_timeout_sec = config->video.open_timeout_sec;
    options->frame_timeout_sec = config->video.frame_timeout_sec;
    options->frozen_frame_timeout_sec = config->video.frozen_frame_timeout_sec;
    options->retry_interval_sec = config->video.retry_interval_sec;
    options->v4l2_width = config->video.v4l2_width;
    options->v4l2_height = config->video.v4l2_height;
    options->sdi_width = config->video.sdi_canvas_width;
    options->sdi_height = config->video.sdi_canvas_height;
    (void)snprintf(options->v4l2_fourcc, sizeof(options->v4l2_fourcc),
                   "%.4s", config->video.v4l2_fourcc);
    options->auto_fallback = config->video.auto_fallback;
    options->output_format = VM_PIXEL_BGRX32;
}

/* CameraMulticastTelemetryReceiver on_tracker_snapshot ->
 * TrackerControlProcessor.process_snapshot (receiver thread). */
static void main_camera_tracker_snapshot(const TrackerTelemetrySnapshot *snapshot,
    int64_t md_rx_wallclock_us, int64_t md_rx_monotonic_us, void *user_data)
{
    tracker_publish_process((TrackerPublish *)user_data, snapshot,
                            md_rx_wallclock_us, md_rx_monotonic_us);
}

MainServices *main_services_create(const AppConfig *config,
                                   char *error, size_t error_capacity)
{
    MainServices *services;
    VmSessionOptions options;
    size_t count;
    char reason[VM_ERROR_CAPACITY] = "";

    if (config == NULL)
    {
        (void)snprintf(error, error_capacity, "No configuration supplied.");
        return NULL;
    }
    services = (MainServices *)calloc(1U, sizeof(*services));
    if (services == NULL)
    {
        (void)snprintf(error, error_capacity, "Out of memory.");
        return NULL;
    }
    services->config = *config;
    /* Logging first: every later step reports through it ([logging]). */
    {
        LogLevel level = LOGGER_INFO;
        (void)logger_set_default_dir(config->logging.directory);
        if (config->logging.fallback_directory[0] != '\0')
            (void)logger_set_fallback_dir(config->logging.fallback_directory);
        /* [app] console_debug stays console-only, as documented. */
        (void)logger_level_from_string(config->logging.level, &level);
        services->log_ok = logger_init(&services->log, "main_display", level);
        if (!services->log_ok)
            (void)fprintf(stderr,
                "[WARN] Logging unavailable; continuing without log files.\n");
    }
    main_services_lifecycle(services, "runtime", "create",
                            config->app.version);
    if (pthread_mutex_init(&services->mutex, NULL) != 0)
    {
        (void)snprintf(error, error_capacity, "Cannot create services mutex.");
        main_services_destroy(services);
        return NULL;
    }
    services->mutex_ok = true;

    /* Video sources: configured list now, local cameras asynchronously. */
    count = config->video.source_count < VIDEO_SOURCES_MAX_SOURCES
        ? config->video.source_count : VIDEO_SOURCES_MAX_SOURCES;
    (void)snprintf(services->source_settings.default_source,
        sizeof(services->source_settings.default_source), "%s",
        config->video.default_source);
    services->source_settings.default_source_index =
        config->video.default_source_index;
    for (size_t i = 0U; i < count; ++i)
    {
        (void)snprintf(services->source_settings.source_labels[i],
            sizeof(services->source_settings.source_labels[i]), "%s",
            config->video.source_labels[i]);
        (void)snprintf(services->source_settings.source_paths[i],
            sizeof(services->source_settings.source_paths[i]), "%s",
            config->video.source_paths[i]);
    }
    services->source_settings.source_label_count = count;
    services->source_settings.source_path_count = count;
    if (!video_sources_load_configured(&services->source_settings,
            services->configured, VIDEO_SOURCES_MAX_SOURCES,
            &services->configured_count, reason, sizeof(reason)))
    {
        (void)snprintf(error, error_capacity, "Video sources: %s", reason);
        main_services_destroy(services);
        return NULL;
    }
    for (size_t i = 0U; i < services->configured_count; ++i)
        if (!video_sources_validate(&services->configured[i], reason,
                                    sizeof(reason)) && services->log_ok)
            logger_warning(&services->log, "Video source '%s': %s",
                           services->configured[i].label, reason);
    memcpy(services->sources, services->configured,
           services->configured_count * sizeof(services->configured[0]));
    services->source_count = services->configured_count;

    if (!video_manager_opencv_backend(&services->capture_backend) ||
        !video_sources_opencv_backend(&services->sources_backend))
    {
        (void)snprintf(error, error_capacity, "No video capture backend.");
        main_services_destroy(services);
        return NULL;
    }
    main_services_video_options(config, &options);
    if (!video_session_init(&services->video, &services->capture_backend,
                            &options, reason, sizeof(reason)))
    {
        (void)snprintf(error, error_capacity, "Video session: %s", reason);
        main_services_destroy(services);
        return NULL;
    }
    services->video_initialized = true;
    services->pending_internal =
        video_sources_default_prefers_internal(&services->source_settings);
    if (services->pending_internal)
    {
        if (!video_sources_scanner_init(&services->scanner,
                &services->sources_backend, VIDEO_SOURCES_MAX_DEVICES,
                config->video.internal_source_index,
                config->video.internal_source_name, reason, sizeof(reason)))
        {
            (void)snprintf(error, error_capacity, "Camera scanner: %s", reason);
            main_services_destroy(services);
            return NULL;
        }
        services->scanner_initialized = true;
    }

    /* Tracker telemetry publish, fed by the camera receiver's
     * on_tracker_snapshot callback as in main.py. */
    if (!config->tracker_telemetry_publish.enabled)
        (void)snprintf(services->tracker_publish_error, MAIN_DIAG_TEXT, "disabled");
    else if ((services->tracker_publish = tracker_publish_create(config,
                 services->tracker_publish_error, MAIN_DIAG_TEXT)) != NULL)
        main_services_lifecycle(services, "tracker-telemetry-publish", "started", NULL);
    /* Telemetry receivers. */
    if (mt_camera_init(&services->camera, config->camera_telemetry.group_ip,
            config->camera_telemetry.port, config->tracker_output.stale_after_ms,
            config->camera_telemetry.iface, true,
            services->tracker_publish != NULL ? main_camera_tracker_snapshot : NULL,
            services->tracker_publish) == 0)
        services->camera_init = true;
    else
        (void)snprintf(services->camera_error, MAIN_DIAG_TEXT, "init failed");
    if (mt_imu_init(&services->imu, config->imu_telemetry.group_ip,
            config->imu_telemetry.port, config->imu_telemetry.iface) == 0)
        services->imu_init = true;
    else
        (void)snprintf(services->imu_error, MAIN_DIAG_TEXT, "init failed");
    /* CCE status (ULM article / BCU states), started when enabled as in
     * main.py. */
    if (!config->cce_status_receive.enabled)
        (void)snprintf(services->cce_error, MAIN_DIAG_TEXT, "disabled");
    else if (mt_cce_init(&services->cce, config->cce_status_receive.group_ip,
            config->cce_status_receive.port, config->cce_status_receive.iface,
            config->cce_status_receive.staleness_ms) == 0)
        services->cce_init = true;
    else
        (void)snprintf(services->cce_error, MAIN_DIAG_TEXT, "init failed");
    /* WCS status (tracking status / profile, link pills), started when
     * enabled as in main.py. */
    if (!config->wcs_status_receive.enabled)
        (void)snprintf(services->wcs_error, MAIN_DIAG_TEXT, "disabled");
    else if (mt_wcs_init(&services->wcs, config->wcs_status_receive.group_ip,
            config->wcs_status_receive.port, config->wcs_status_receive.iface,
            config->wcs_status_receive.staleness_ms) == 0)
        services->wcs_init = true;
    else
        (void)snprintf(services->wcs_error, MAIN_DIAG_TEXT, "init failed");
    /* Joystick drop buttons ([joystick_drop]). */
    if (!config->joystick_drop.enabled)
        (void)snprintf(services->joystick_error, MAIN_DIAG_TEXT, "disabled");
    else
        services->joystick = joystick_drop_listener_create(true,
            config->joystick_drop.group_ip, config->joystick_drop.port,
            config->joystick_drop.iface, config->joystick_drop.staleness_ms,
            services->joystick_error, MAIN_DIAG_TEXT);
    if (mt_drive_init(&services->drive, config->drive_telemetry.group_ip,
            config->drive_telemetry.port, 1, 2,
            config->drive_telemetry.iface) == 0)
        services->drive_init = true;
    else
        (void)snprintf(services->drive_error, MAIN_DIAG_TEXT, "init failed");
    if (PanelIoController_init(&services->panel, config->panel_io.group_ip,
            config->panel_io.port, config->panel_io.iface,
            config->panel_io.staleness_ms))
        services->panel_init = true;
    else
        (void)snprintf(services->panel_error, MAIN_DIAG_TEXT, "init failed");
    if (config->radar.enabled)
    {
        if (RadarTrackerModule_init(&services->radar, config->radar.host,
                config->radar.port, config->radar.path,
                config->radar.poll_interval_sec,
                config->radar.request_timeout_sec,
                config->radar.max_track_age_sec, config->radar.max_radius_km,
                config->radar.altitude_reference))
        {
            services->radar_init = true;
            RadarTrackerModule_configure_display_smoothing(&services->radar,
                true, config->radar.display_smoothing_sec,
                true, config->radar.display_prediction_hold_sec,
                true, config->radar.display_drop_after_sec);
        }
        else
            (void)snprintf(services->radar_error, MAIN_DIAG_TEXT, "init failed");
    }
    if (config->adsb.enabled)
    {
        if (AdsbTrackerModule_init(&services->adsb, config->adsb.udp_host,
                config->adsb.udp_port, config->adsb.max_track_age_sec,
                config->adsb.max_radius_km))
        {
            services->adsb_init = true;
            AdsbTrackerModule_set_geometry_mode(&services->adsb,
                                                config->adsb.geometry_mode);
            AdsbTrackerModule_configure_display_smoothing(&services->adsb,
                true, config->adsb.display_smoothing_sec,
                true, config->adsb.display_prediction_hold_sec,
                true, config->adsb.display_drop_after_sec);
            AdsbTrackerModule_configure_altitude_shim(&services->adsb,
                true, config->adsb.altitude_shim_enabled,
                true, config->adsb.qnh_hpa, true, config->adsb.baro_bias_ft,
                true, config->adsb.geoid_sep_m, true,
                config->adsb.clamp_ft_min, config->adsb.clamp_ft_max);
            /* main.py ppi_settings: centre only when both coordinates >= 0,
             * pixels_per_km / diameter only when > 0. */
            {
                AdsbPpiConfig ppi = AdsbPpiConfig_default();
                ppi.north_up = config->adsb.ppi_north_up;
                ppi.has_center = config->adsb.ppi_center_x >= 0 &&
                                 config->adsb.ppi_center_y >= 0;
                ppi.center_x = config->adsb.ppi_center_x;
                ppi.center_y = config->adsb.ppi_center_y;
                ppi.has_radius_km = true;
                ppi.radius_km = config->adsb.ppi_radius_km;
                ppi.pixels_per_km = config->adsb.ppi_pixels_per_km;
                ppi.diameter_px = config->adsb.ppi_diameter_px;
                ppi.opacity = config->adsb.ppi_opacity;
                ppi.ring_count = config->adsb.ppi_ring_count;
                ppi.show_labels = config->adsb.ppi_show_labels;
                AdsbTrackerModule_configure_ppi(&services->adsb, &ppi);
            }
        }
        else
            (void)snprintf(services->adsb_error, MAIN_DIAG_TEXT, "init failed");
    }
    /* Range/bearing use only a configured static position; live IMU GPS is
     * intentionally not fed into radar/ADS-B (no cross-sensor coupling). */
    if (config->nav_override.gps_override_enabled)
    {
        const NavOverrideSettings *nav = &config->nav_override;
        if (services->radar_init)
            RadarTrackerModule_set_own_gps(&services->radar, true, nav->lat,
                true, nav->lon, true, nav->alt_m, false, 0.0);
        if (services->adsb_init)
            AdsbTrackerModule_set_own_gps(&services->adsb, true, nav->lat,
                true, nav->lon, true, nav->alt_m, false, 0.0);
    }
    main_services_lifecycle(services, "runtime", "created", NULL);
    return services;
}

static void main_services_start_receiver(MainServices *services,
    const char *name, bool initialized, bool ok, bool *started,
    char *error_text)
{
    if (!initialized)
    {
        main_services_lifecycle(services, name, "start-skipped", error_text);
        return;
    }
    *started = ok;
    if (!ok && error_text[0] == '\0')
        (void)snprintf(error_text, MAIN_DIAG_TEXT, "start failed");
    main_services_lifecycle(services, name, ok ? "started" : "start-failed",
                            ok ? NULL : error_text);
}

bool main_services_start(MainServices *services, char *error,
                         size_t error_capacity)
{
    char reason[VM_ERROR_CAPACITY] = "";
    int initial;
    if (services == NULL)
        return false;
    if (services->started)
        return true;
    main_services_lifecycle(services, "runtime", "start", NULL);

    /* Video is the only fatal dependency; receivers degrade to ERROR. */
    (void)pthread_mutex_lock(&services->mutex);
    main_services_push_sources_locked(services);
    (void)pthread_mutex_unlock(&services->mutex);
    if (services->pending_internal)
    {
        initial = -1;
        services->internal_deadline = main_monotonic_sec() +
            fmax(0.0, services->config.video.internal_enumeration_wait_sec);
        if (video_sources_scanner_start(&services->scanner, reason,
                                        sizeof(reason)))
            services->scanner_pending = true;
        else if (services->log_ok)
            logger_warning(&services->log, "Camera scan not started: %s",
                           reason);
    }
    else
        initial = video_sources_resolve_default_index(services->sources,
            services->source_count, services->configured,
            services->configured_count, &services->source_settings,
            NULL, NULL);
    if (!video_session_start(&services->video, initial, reason,
                             sizeof(reason)))
    {
        (void)snprintf(error, error_capacity, "Video session: %s", reason);
        main_services_lifecycle(services, "video", "start-failed", reason);
        main_services_stop(services);
        return false;
    }
    services->video_started = true;
    main_services_lifecycle(services, "video", "started", NULL);

    main_services_start_receiver(services, "camera-telemetry",
        services->camera_init,
        services->camera_init && mt_camera_start(&services->camera) == 0,
        &services->camera_started, services->camera_error);
    main_services_start_receiver(services, "imu-telemetry",
        services->imu_init,
        services->imu_init && mt_imu_start(&services->imu) == 0,
        &services->imu_started, services->imu_error);
    if (services->cce_init)
        main_services_start_receiver(services, "cce-status", true,
            mt_cce_start(&services->cce) == 0, &services->cce_started,
            services->cce_error);
    if (services->wcs_init)
        main_services_start_receiver(services, "wcs-status", true,
            mt_wcs_start(&services->wcs) == 0, &services->wcs_started,
            services->wcs_error);
    if (services->joystick != NULL)
        main_services_start_receiver(services, "joystick-drop", true,
            joystick_drop_listener_start(services->joystick,
                services->joystick_error, MAIN_DIAG_TEXT),
            &services->joystick_started, services->joystick_error);
    main_services_start_receiver(services, "drive-telemetry",
        services->drive_init,
        services->drive_init && mt_drive_start(&services->drive) == 0,
        &services->drive_started, services->drive_error);
    main_services_start_receiver(services, "panel-io",
        services->panel_init,
        services->panel_init && PanelIoController_start(&services->panel),
        &services->panel_started, services->panel_error);
    if (services->config.radar.enabled)
        main_services_start_receiver(services, "radar", services->radar_init,
            services->radar_init && RadarTrackerModule_start(&services->radar),
            &services->radar_started, services->radar_error);
    if (services->config.adsb.enabled)
        main_services_start_receiver(services, "adsb", services->adsb_init,
            services->adsb_init && AdsbTrackerModule_start(&services->adsb),
            &services->adsb_started, services->adsb_error);
    services->started = true;
    main_services_lifecycle(services, "runtime", "started", NULL);
    return true;
}

void main_services_poll(MainServices *services)
{
    char reason[VIDEO_SOURCES_ERROR_CAPACITY] = "";
    size_t local_count = 0U;
    bool ready = false;
    if (services == NULL || !services->scanner_pending)
        return;
    if (!video_sources_scanner_poll(&services->scanner, services->local,
            VIDEO_SOURCES_MAX_SOURCES, &local_count, &ready, reason,
            sizeof(reason)))
    {
        ready = true;
        local_count = 0U;
        if (services->log_ok)
            logger_warning(&services->log, "Camera scan failed: %s", reason);
    }
    if (ready)
    {
        size_t merged = 0U;
        services->scanner_pending = false;
        (void)pthread_mutex_lock(&services->mutex);
        if (video_sources_merge_local(services->configured,
                services->configured_count, services->local, local_count,
                services->sources, VIDEO_SOURCES_MAX_SOURCES, &merged, reason,
                sizeof(reason)))
            services->source_count = merged;
        main_services_push_sources_locked(services);
        (void)pthread_mutex_unlock(&services->mutex);
        if (services->log_ok)
            logger_info(&services->log, "Local camera scan found %zu source(s).",
                        local_count);
        if (services->pending_internal)
        {
            int index = video_sources_resolve_default_index(services->sources,
                services->source_count, services->configured,
                services->configured_count, &services->source_settings,
                NULL, NULL);
            services->pending_internal = false;
            if (index < 0)
                index = main_services_fallback_index(services);
            (void)video_session_select(&services->video, index);
        }
    }
    else if (services->pending_internal &&
             main_monotonic_sec() >= services->internal_deadline)
    {
        services->pending_internal = false;
        if (services->log_ok)
            logger_warning(&services->log,
                "No internal camera within %.1fs; using configured default.",
                services->config.video.internal_enumeration_wait_sec);
        (void)video_session_select(&services->video,
                                   main_services_fallback_index(services));
    }
}

static void main_track_from_radar(const RadarTrack *track, MainDiagTrack *out)
{
    memset(out, 0, sizeof(*out));
    (void)snprintf(out->id, sizeof(out->id), "%s",
                   track->drone_id != NULL ? track->drone_id : "?");
    (void)snprintf(out->label, sizeof(out->label), "%s",
                   track->target_name != NULL ? track->target_name : "");
    out->has_range = track->has_geometry;
    out->range_km = track->range_km;
    out->bearing_deg = track->bearing_deg;
    out->has_altitude = track->alt_m.present;
    out->altitude_m = track->alt_m.value;
    out->age_sec = track->last_update_age_sec;
    out->stale = track->stale;
}

static void main_track_from_adsb(const AdsbAircraft *aircraft,
                                 MainDiagTrack *out)
{
    memset(out, 0, sizeof(*out));
    (void)snprintf(out->id, sizeof(out->id), "%s", aircraft->hex);
    (void)snprintf(out->label, sizeof(out->label), "%s",
        aircraft->callsign != NULL ? aircraft->callsign :
        (aircraft->squawk != NULL ? aircraft->squawk : ""));
    out->has_range = aircraft->range_available;
    out->range_km = aircraft->range_km;
    out->bearing_deg = aircraft->bearing_deg;
    out->has_altitude = aircraft->alt_ft.present;
    out->altitude_m = aircraft->alt_ft.value * 0.3048;
    out->age_sec = aircraft->last_update_age_sec;
    out->stale = aircraft->stale;
}

/* Python str() of a JSON scalar for the WCS link helpers; NULL for null and
 * containers.  falsy_is_null mirrors `link.get("state") or link.get("status")`,
 * where false / 0 / "" fall through to the next key. */
static const char *main_json_scalar_text(const MtJson *value, bool falsy_is_null,
                                         char *buffer, size_t capacity)
{
    double number = 0.0;
    if (value == NULL)
        return NULL;
    switch (value->type)
    {
    case MT_JSON_STRING:
        if (falsy_is_null && value->as.text[0] == '\0')
            return NULL;
        return value->as.text;
    case MT_JSON_BOOL:
        if (falsy_is_null && !value->as.boolean)
            return NULL;
        return value->as.boolean ? "True" : "False";
    case MT_JSON_NUMBER:
        if (falsy_is_null && mt_json_as_double(value, &number) && number == 0.0)
            return NULL;
        (void)snprintf(buffer, capacity, "%s", value->as.text);
        return buffer;
    default:
        return NULL;
    }
}

/* MtJson -> MainValue view for the main.py value helpers.  Keys and strings
 * are borrowed, so `json` must outlive `out` (released with
 * main_value_clear). */
static bool main_value_from_mt_json(const MtJson *json, MainValue *out)
{
    memset(out, 0, sizeof(*out));
    if (json == NULL || json->type == MT_JSON_NULL)
        return true;
    switch (json->type)
    {
    case MT_JSON_BOOL:
        out->type = MAIN_VALUE_BOOL;
        out->as.boolean = json->as.boolean;
        return true;
    case MT_JSON_NUMBER:
        out->type = MAIN_VALUE_NUMBER;
        return mt_json_as_double(json, &out->as.number);
    case MT_JSON_STRING:
        out->type = MAIN_VALUE_STRING;
        out->as.string = json->as.text;
        return true;
    case MT_JSON_ARRAY:
        out->type = MAIN_VALUE_ARRAY;
        if (json->as.array.count == 0U)
            return true;
        out->as.array.items = (MainValue *)calloc(json->as.array.count,
                                                  sizeof(MainValue));
        if (out->as.array.items == NULL)
            return false;
        for (size_t i = 0U; i < json->as.array.count; ++i)
        {
            ++out->as.array.count;
            if (!main_value_from_mt_json(json->as.array.items[i],
                                         &out->as.array.items[i]))
            {
                main_value_clear(out);
                return false;
            }
        }
        return true;
    case MT_JSON_OBJECT:
        out->type = MAIN_VALUE_OBJECT;
        if (json->as.object.count == 0U)
            return true;
        out->as.object.entries = (MainObjectEntry *)calloc(
            json->as.object.count, sizeof(MainObjectEntry));
        if (out->as.object.entries == NULL)
            return false;
        for (size_t i = 0U; i < json->as.object.count; ++i)
        {
            MainObjectEntry *entry = &out->as.object.entries[i];
            entry->key = json->as.object.items[i].key;
            entry->value = (MainValue *)calloc(1U, sizeof(MainValue));
            ++out->as.object.count;
            if (entry->value == NULL ||
                !main_value_from_mt_json(json->as.object.items[i].value,
                                         entry->value))
            {
                main_value_clear(out);
                return false;
            }
        }
        return true;
    default:
        return true;
    }
}

/* main.py: imu_snapshot = _apply_nav_override(imu_telemetry.get_snapshot()),
 * then _build_imu_hud_section() for [imu_hud] primary and secondary. */
static void main_build_diag_imu_hud(const AppConfig *config,
                                    const MtJson *imu_snapshot,
                                    MainDiagnostics *out)
{
    const ImuHudSectionSettings *settings[2] = {&config->imu_hud.primary,
                                                &config->imu_hud.secondary};
    const MainNavigationOverride nav = {
        config->nav_override.heading_override_enabled,
        config->nav_override.gps_override_enabled,
        config->nav_override.heading_deg, config->nav_override.lat,
        config->nav_override.lon, config->nav_override.alt_m};
    MainValue root;
    MainValue *view = NULL;
    bool view_owned = false;
    MainImuHudSection *section =
        (MainImuHudSection *)calloc(1U, sizeof(*section));
    if (section == NULL)
        return;
    /* No datagram yet: the receiver's initial {"topics": {}} payload. */
    if (!main_value_from_mt_json(imu_snapshot, &root))
    {
        free(section);
        return;
    }
    if (imu_snapshot == NULL)
        root.type = MAIN_VALUE_OBJECT;
    if (main_apply_nav_override(&root, &nav, &view, &view_owned))
    {
        for (size_t k = 0U; k < 2U; ++k)
        {
            MainImuHudRow rows[32];
            MainImuHudSectionConfig section_config = {
                settings[k]->title, rows, settings[k]->row_count};
            MainDiagImuHud *hud = &out->imu_hud[k];
            for (size_t i = 0U; i < settings[k]->row_count; ++i)
                rows[i] = (MainImuHudRow){settings[k]->rows[i].label,
                    settings[k]->rows[i].value_path,
                    settings[k]->rows[i].value_format};
            if (!main_build_imu_hud_section(view, &section_config, section))
                continue;
            (void)snprintf(hud->title, sizeof(hud->title), "%.31s",
                           section->title);
            hud->row_count = section->row_count < MAIN_DIAG_IMU_HUD_ROWS
                ? section->row_count : MAIN_DIAG_IMU_HUD_ROWS;
            for (size_t i = 0U; i < hud->row_count; ++i)
            {
                (void)snprintf(hud->labels[i], sizeof(hud->labels[i]), "%.31s",
                               section->rows[i].label);
                (void)snprintf(hud->values[i], sizeof(hud->values[i]), "%.31s",
                               section->rows[i].value);
            }
        }
        if (view_owned)
            main_value_free(view);
    }
    main_value_clear(&root);
    free(section);
}

void main_services_snapshot(MainServices *services, MainDiagnostics *out)
{
    const AppConfig *config;
    double now_ms;
    if (out == NULL)
        return;
    memset(out, 0, sizeof(*out));
    out->wall_time = main_wall_sec();
    if (services == NULL)
    {
        out->video.state = VM_SESSION_STOPPED;
        return;
    }
    config = &services->config;
    now_ms = mt_monotonic_ms();
    video_session_get_status(&services->video, &out->video);
    out->own_position_configured = config->nav_override.gps_override_enabled;

    /* Camera telemetry. */
    {
        MtReceiverStats stats;
        bool fresh = false;
        double age = -1.0;
        mt_camera_get_stats(&services->camera, &stats);
        if (services->camera_started)
        {
            TrackerTelemetrySnapshot snapshot;
            /* get_snapshot initialises the struct itself (no init first:
             * that would leak its default JSON values). */
            mt_camera_get_snapshot(&services->camera, &snapshot);
            age = main_monotonic_age_sec(stats.last_accept_monotonic_ms, now_ms);
            fresh = main_age_fresh(age, config->tracker_output.stale_after_ms);
            if (fresh)
            {
                out->camera_valid = true;
                out->camera_pan_deg = snapshot.pan_deg;
                out->camera_tilt_deg = snapshot.tilt_deg;
                out->camera_lrf_range_m = snapshot.lrf_range_m;
                out->camera_day_fov_deg = snapshot.day_fov_deg;
                out->camera_low_light_fov_deg = snapshot.low_light_fov_deg;
                out->camera_thermal_fov_deg = snapshot.thermal_fov_deg;
            }
            mt_tracker_snapshot_free(&snapshot);
        }
        main_link_fill(&out->camera, true, services->camera_started, age,
            fresh, stats.rx_count, stats.parse_errors,
            services->camera_started ? stats.last_error : services->camera_error);
    }

    /* CCE status -> ULM article and BCU states (main.py
     * _build_cce_article_statuses / _build_cce_bcu_statuses). */
    {
        static const char *const slots[] = {
            "M1.4", "M1.2", "M1.1", "M1.3", "M2.4", "M2.2", "M2.1", "M2.3"};
        CceStatusSnapshot cce;
        MainCceSnapshot view;
        memset(&view, 0, sizeof(view));
        if (services->cce_started)
        {
            mt_cce_get_snapshot(&services->cce, &cce);
            out->cce_fresh = mt_cce_snapshot_is_fresh(&cce, false, 0.0,
                config->cce_status_receive.staleness_ms);
            for (size_t i = 0U; i < sizeof(slots) / sizeof(slots[0]); ++i)
            {
                const MtJson *state =
                    mt_json_object_get(cce.station_states, slots[i]);
                view.articles[view.article_count++] = (MainArticleStatus){
                    slots[i], state != NULL && state->type == MT_JSON_STRING
                        ? state->as.text : "NONE"};
            }
            view.selected_article_location = cce.selected_article_location;
            view.selected_article_status = cce.selected_article_status;
            /* TOP_LFT, TOP_RGHT, BTM_LFT, BTM_RGHT */
            view.bcu_counts[0] = cce.second_tier.left_bcu_count;
            view.bcu_counts[1] = cce.second_tier.right_bcu_count;
            view.bcu_counts[2] = cce.first_tier.left_bcu_count;
            view.bcu_counts[3] = cce.first_tier.right_bcu_count;
            view.has_cce_snapshot = true;
            view.bcu_request = cce.bcu_request;
            view.fcs_requested_mode = cce.fcs_requested_mode;
            view.fcs_confirmed_mode = cce.fcs_confirmed_mode;
            out->cce_bcu_request = out->cce_fresh && cce.bcu_request;
            (void)main_build_cce_statuses(&view, out->cce_fresh,
                                          &out->cce_statuses);
            (void)snprintf(out->engagement_status,
                sizeof(out->engagement_status), "%s",
                main_engagement_status_from_cce(&view, out->cce_fresh,
                                                &out->engagement_blink));
            {
                double age = cce.updated_ms > 0.0
                    ? (main_wall_sec() * 1000.0 - cce.updated_ms) / 1000.0
                    : -1.0;
                main_link_fill(&out->cce, true, true, age, out->cce_fresh, 0U,
                               0U, NULL);
            }
            mt_cce_snapshot_free(&cce);
        }
        else
        {
            (void)main_build_cce_statuses(NULL, false, &out->cce_statuses);
            (void)snprintf(out->engagement_status,
                sizeof(out->engagement_status), "STBY");
            main_link_fill(&out->cce, config->cce_status_receive.enabled,
                           false, -1.0, false, 0U, 0U, services->cce_error);
        }
    }

    /* WCS status (main.py wcs_status_receiver). */
    {
        WcsStatusSnapshot wcs;
        if (services->wcs_started)
        {
            MainWcsLink links[MAIN_MAX_ROWS];
            MainWcsSnapshot view;
            char text[MAIN_MAX_ROWS][2][32];
            memset(&view, 0, sizeof(view));
            mt_wcs_get_snapshot(&services->wcs, &wcs);
            out->wcs_fresh = mt_wcs_snapshot_is_fresh(&wcs, false, 0.0,
                config->wcs_status_receive.staleness_ms);
            /* links: {name: {"state"|"status": ...}} or {name: scalar} */
            if (wcs.links != NULL && wcs.links->type == MT_JSON_OBJECT)
                for (size_t i = 0U; i < wcs.links->as.object.count &&
                     view.link_count < MAIN_MAX_ROWS; ++i)
                {
                    const MtJsonMember *member = &wcs.links->as.object.items[i];
                    size_t k = view.link_count++;
                    links[k] = (MainWcsLink){member->key, NULL, NULL};
                    if (member->value != NULL &&
                        member->value->type == MT_JSON_OBJECT)
                    {
                        links[k].state = main_json_scalar_text(
                            mt_json_object_get(member->value, "state"), true,
                            text[k][0], sizeof(text[k][0]));
                        links[k].status = main_json_scalar_text(
                            mt_json_object_get(member->value, "status"), true,
                            text[k][1], sizeof(text[k][1]));
                    }
                    else
                        links[k].state = main_json_scalar_text(member->value,
                            false, text[k][0], sizeof(text[k][0]));
                }
            view.links = links;
            view.control_tracking_status = wcs.control_tracking_status;
            view.control_tracker_mode = wcs.control_tracker_mode;
            view.control_slew_source = wcs.control_slew_source;
            view.control_motion_permitted = wcs.control_motion_permitted;
            view.control_estop_active = wcs.control_estop_active;
            out->wcs_link_ok = main_wcs_status_link_ok(&view, out->wcs_fresh);
            out->wcs_drive_tracking_active =
                main_wcs_drive_tracking_active(&view, out->wcs_fresh);
            if (out->wcs_fresh)
            {
                out->wcs_drive_link_ok = main_wcs_link_state_ok(&view,
                    "drive_telemetry", &out->wcs_has_drive_link);
                (void)snprintf(out->wcs_tracking_status,
                    sizeof(out->wcs_tracking_status), "%s",
                    main_resolved_tracking_status_from_wcs(&view));
                (void)snprintf(out->wcs_tracking_profile,
                    sizeof(out->wcs_tracking_profile), "%.31s",
                    wcs.control_tracker_profile != NULL &&
                    wcs.control_tracker_profile[0] != 0
                        ? wcs.control_tracker_profile : "--");
                main_ascii_upper(out->wcs_tracking_profile);
            }
            {
                double age = wcs.updated_ms > 0.0
                    ? (main_wall_sec() * 1000.0 - wcs.updated_ms) / 1000.0
                    : -1.0;
                main_link_fill(&out->wcs, true, true, age, out->wcs_fresh, 0U,
                               0U, NULL);
            }
            mt_wcs_snapshot_free(&wcs);
        }
        else
            main_link_fill(&out->wcs, config->wcs_status_receive.enabled,
                           false, -1.0, false, 0U, 0U, services->wcs_error);
        if (!out->wcs_fresh)
        {
            (void)snprintf(out->wcs_tracking_status,
                sizeof(out->wcs_tracking_status), "NA");
            (void)snprintf(out->wcs_tracking_profile,
                sizeof(out->wcs_tracking_profile), "--");
        }
    }

    /* Tracker telemetry publish. */
    {
        TrackerPublishStats stats;
        tracker_publish_get_stats(services->tracker_publish, &stats);
        out->tracker_publish_processed = stats.processed;
        main_link_fill(&out->tracker_publish, config->tracker_telemetry_publish.enabled,
            services->tracker_publish != NULL,
            stats.has_last_send ? (main_wall_sec() * 1000.0 - stats.last_send_wall_ms) / 1000.0
                                : -1.0,
            stats.has_last_send && main_wall_sec() * 1000.0 - stats.last_send_wall_ms <= 1000.0,
            stats.sent, stats.send_errors, services->tracker_publish_error);
    }

    /* Joystick drop buttons ([joystick_drop]). */
    {
        JoystickDropSnapshot joystick;
        char error[128];
        memset(&joystick, 0, sizeof(joystick));
        if (services->joystick_started &&
            joystick_drop_listener_snapshot(services->joystick, &joystick,
                                            error, sizeof(error)))
        {
            size_t used = 0U;
            double age = joystick.has_last_rx_time_ms
                ? (main_wall_sec() * 1000.0 -
                   (double)joystick.last_rx_time_ms) / 1000.0
                : -1.0;
            out->joystick_button_count = joystick.button_count;
            for (size_t i = 0U; i < joystick.button_count; ++i)
                if (joystick.buttons[i].value != 0 && used + 8U <
                    sizeof(out->joystick_pressed))
                    used += (size_t)snprintf(out->joystick_pressed + used,
                        sizeof(out->joystick_pressed) - used, "%s%s",
                        used ? " " : "", joystick.buttons[i].index);
            main_link_fill(&out->joystick, true, true, age, joystick.connected,
                           joystick.rx_count, joystick.parse_errors,
                           joystick.description);
            joystick_drop_listener_snapshot_free(&joystick);
        }
        else
            main_link_fill(&out->joystick, config->joystick_drop.enabled,
                           false, -1.0, false, 0U, 0U, services->joystick_error);
    }

    /* IMU telemetry. */
    {
        static const char *const roll_paths[] = {
            "pure_ins.angles_deg.0", "nav_para1.euler_deg.0", "roll"};
        static const char *const pitch_paths[] = {
            "pure_ins.angles_deg.1", "nav_para1.euler_deg.1", "pitch"};
        static const char *const heading_paths[] = {
            "pure_ins.angles_deg.2", "nav_para1.euler_deg.2", "heading"};
        static const char *const lat_paths[] = {
            "gps_para.wgs84.lat", "nav_para1.wgs84.lat", "lat"};
        static const char *const lon_paths[] = {
            "gps_para.wgs84.lon", "nav_para1.wgs84.lon", "lon"};
        /* main.py paths, plus the "alt" key the IMU simulator/device sends. */
        static const char *const alt_paths[] = {
            "gps_para.wgs84.alt_m", "nav_para1.wgs84.alt_m", "alt_m",
            "gps_para.wgs84.alt", "nav_para1.wgs84.alt"};
        MtReceiverStats stats;
        bool fresh = false;
        double age = -1.0;
        mt_imu_get_stats(&services->imu, &stats);
        if (services->imu_started)
        {
            double updated_ms = 0.0;
            MtJson *snapshot = mt_imu_get_snapshot_ex(&services->imu,
                                                      &updated_ms);
            (void)updated_ms;
            age = main_monotonic_age_sec(stats.last_accept_monotonic_ms, now_ms);
            fresh = main_age_fresh(age, config->diagnostics.imu_staleness_ms);
            if (fresh && snapshot != NULL)
            {
                out->imu_valid = true;
                out->imu_has_attitude =
                    main_json_first_number(snapshot, roll_paths, 3U,
                                           &out->imu_roll_deg) &&
                    main_json_first_number(snapshot, pitch_paths, 3U,
                                           &out->imu_pitch_deg) &&
                    main_json_first_number(snapshot, heading_paths, 3U,
                                           &out->imu_heading_deg);
                if (out->imu_has_attitude)
                {
                    out->imu_heading_deg = fmod(out->imu_heading_deg, 360.0);
                    if (out->imu_heading_deg < 0.0)
                        out->imu_heading_deg += 360.0;
                }
                out->imu_has_position =
                    main_json_first_number(snapshot, lat_paths, 3U,
                                           &out->imu_lat_deg) &&
                    main_json_first_number(snapshot, lon_paths, 3U,
                                           &out->imu_lon_deg) &&
                    (fabs(out->imu_lat_deg) > 1e-9 ||
                     fabs(out->imu_lon_deg) > 1e-9);
                if (out->imu_has_position &&
                    !main_json_first_number(snapshot, alt_paths, 5U,
                                            &out->imu_alt_m))
                    out->imu_alt_m = 0.0;
            }
            main_build_diag_imu_hud(config, snapshot, out);
            mt_json_free(snapshot);
        }
        else
            main_build_diag_imu_hud(config, NULL, out);
        main_link_fill(&out->imu, true, services->imu_started, age, fresh,
            stats.rx_count, stats.parse_errors,
            services->imu_started ? stats.last_error : services->imu_error);
    }

    /* Drive telemetry. */
    {
        MtReceiverStats stats;
        bool fresh = false;
        double age = -1.0;
        mt_drive_get_stats(&services->drive, &stats);
        if (services->drive_started)
        {
            TelemetrySnapshot snapshot;
            mt_telemetry_snapshot_init(&snapshot);
            mt_drive_get_snapshot(&services->drive, &snapshot);
            age = main_monotonic_age_sec(stats.last_accept_monotonic_ms, now_ms);
            fresh = main_age_fresh(age, config->diagnostics.drive_staleness_ms);
            if (fresh)
            {
                out->drive_valid = true;
                out->drive_pan_deg = snapshot.pan_deg;
                out->drive_tilt_deg = snapshot.tilt_deg;
            }
        }
        main_link_fill(&out->drive, true, services->drive_started, age, fresh,
            stats.rx_count, stats.parse_errors,
            services->drive_started ? stats.last_error : services->drive_error);
    }

    /* Panel inputs (GBUTTON LED pulses are sent from the GUI). */
    {
        PanelIoStats stats;
        double age = -1.0;
        MainPanelSnapshot skr_panel = {NULL, 0U};
        MainPanelInput *skr_inputs = NULL;
        memset(&stats, 0, sizeof(stats));
        if (services->panel_started)
        {
            PanelSnapshot snapshot;
            memset(&snapshot, 0, sizeof(snapshot));
            (void)PanelIoController_get_stats(&services->panel,
                PanelIoController_now_ms(), &stats);
            if (stats.age_monotonic_ms >= 0)
                age = (double)stats.age_monotonic_ms / 1000.0;
            stats.connected = main_age_fresh(age, config->panel_io.staleness_ms);
            if (PanelIoController_snapshot(&services->panel, &snapshot))
            {
                out->panel_input_count = snapshot.inputs_by_id_count;
                /* main.py looks inputs up in inputs_by_name, keyed by the
                 * stripped, upper-cased JSON name (last duplicate wins). */
                if (snapshot.inputs_by_name_count > 0U)
                    skr_inputs = (MainPanelInput *)calloc(
                        snapshot.inputs_by_name_count, sizeof(MainPanelInput));
                for (size_t i = 0U; skr_inputs != NULL &&
                     i < snapshot.inputs_by_name_count; ++i)
                {
                    const PanelElementState *input = &snapshot.inputs_by_name[i];
                    skr_inputs[skr_panel.input_count++] = (MainPanelInput){
                        input->id, input->key != NULL ? input->key : input->name,
                        input->value, true};
                }
                for (size_t i = 0U; i < snapshot.inputs_by_id_count; ++i)
                {
                    const PanelElementState *input = &snapshot.inputs_by_id[i];
                    if (input->value != 0)
                        ++out->panel_active_count;
                    if (out->panel_listed < MAIN_DIAG_MAX_PANEL_INPUTS)
                    {
                        MainDiagPanelInput *row =
                            &out->panel_inputs[out->panel_listed++];
                        (void)snprintf(row->name, sizeof(row->name), "%s",
                            input->name != NULL ? input->name :
                            (input->key != NULL ? input->key : ""));
                        row->id = input->id;
                        row->value = input->value;
                    }
                }
                skr_panel.inputs = skr_inputs;
                /* Before destroy: the inputs borrow the snapshot's names. */
                (void)snprintf(out->skr_tgt_spd, sizeof(out->skr_tgt_spd), "%s",
                               main_panel_skr_tgt_spd(&skr_panel));
                (void)snprintf(out->skr_chase, sizeof(out->skr_chase), "%s",
                               main_panel_skr_chase(&skr_panel));
                (void)snprintf(out->skr_heat_fil, sizeof(out->skr_heat_fil), "%s",
                               main_panel_skr_heat_fil(&skr_panel));
                (void)snprintf(out->launch_status, sizeof(out->launch_status),
                               "%s", main_panel_launch_status(&skr_panel));
                free(skr_inputs);
                PanelSnapshot_destroy(&snapshot);
            }
        }
        /* No panel snapshot: main.py's helpers read every input as inactive. */
        if (out->skr_tgt_spd[0] == '\0')
        {
            (void)snprintf(out->skr_tgt_spd, sizeof(out->skr_tgt_spd), "OFF");
            (void)snprintf(out->skr_chase, sizeof(out->skr_chase), "OFF");
            (void)snprintf(out->skr_heat_fil, sizeof(out->skr_heat_fil), "OFF");
        }
        if (out->launch_status[0] == 0)
            (void)snprintf(out->launch_status, sizeof(out->launch_status), "SAFE");
        main_link_fill(&out->panel, true, services->panel_started, age,
            stats.connected, stats.rx_datagrams, stats.rx_parse_errors,
            services->panel_started ? stats.last_error : services->panel_error);
    }

    /* Radar (independent list). */
    {
        double age = -1.0;
        bool fresh = false;
        uint64_t rx = 0U, errors = 0U;
        char detail[MAIN_DIAG_TEXT] = "";
        if (services->radar_started)
        {
            RadarSnapshot snapshot;
            memset(&snapshot, 0, sizeof(snapshot));
            if (RadarTrackerModule_get_snapshot(&services->radar, &snapshot))
            {
                const RadarRxStats *stats = &snapshot.rx_stats;
                rx = stats->success_count;
                errors = stats->http_error_count + stats->parse_error_count;
                if (stats->has_last_rx)
                    age = stats->last_rx_age_sec;
                fresh = RadarTrackerModule_is_fresh(&services->radar,
                    config->diagnostics.radar_staleness_sec > 0.0
                        ? config->diagnostics.radar_staleness_sec
                        : fmax(2.0, 2.0 * config->radar.request_timeout_sec));
                if (snapshot.last_error != NULL)
                    (void)snprintf(detail, sizeof(detail), "%s",
                                   snapshot.last_error);
                out->radar_total = snapshot.target_count;
                for (size_t i = 0U; i < snapshot.target_count &&
                     out->radar_listed < MAIN_DIAG_MAX_TRACKS; ++i)
                    main_track_from_radar(&snapshot.targets[i],
                        &out->radar_tracks[out->radar_listed++]);
                RadarSnapshot_destroy(&snapshot);
            }
        }
        main_link_fill(&out->radar, config->radar.enabled,
            services->radar_started, age, fresh, rx, errors,
            services->radar_started ? detail : services->radar_error);
    }

    /* ADS-B (independent list). */
    {
        double age = -1.0;
        bool fresh = false;
        uint64_t rx = 0U, errors = 0U;
        char detail[MAIN_DIAG_TEXT] = "";
        if (services->adsb_started)
        {
            AdsbSnapshot snapshot;
            memset(&snapshot, 0, sizeof(snapshot));
            if (AdsbTrackerModule_get_snapshot(&services->adsb, &snapshot))
            {
                const AdsbDiagnostics *diag = &snapshot.diag;
                rx = diag->datagrams_received;
                errors = diag->lines_rejected + diag->socket_errors;
                if (diag->has_last_rx_age_sec)
                    age = diag->last_rx_age_sec;
                fresh = diag->has_last_rx_age_sec &&
                        diag->last_rx_age_sec <=
                            (config->diagnostics.adsb_staleness_sec > 0.0
                                 ? config->diagnostics.adsb_staleness_sec
                                 : snapshot.max_track_age_sec);
                (void)snprintf(detail, sizeof(detail), "%.95s", diag->last_error);
                out->adsb_total = snapshot.aircraft_count;
                for (size_t i = 0U; i < snapshot.aircraft_count &&
                     out->adsb_listed < MAIN_DIAG_MAX_TRACKS; ++i)
                    main_track_from_adsb(&snapshot.aircraft[i],
                        &out->adsb_tracks[out->adsb_listed++]);
                AdsbSnapshot_destroy(&snapshot);
            }
        }
        main_link_fill(&out->adsb, config->adsb.enabled,
            services->adsb_started, age, fresh, rx, errors,
            services->adsb_started ? detail : services->adsb_error);
    }
}

bool main_services_select_video_source(MainServices *services, int index)
{
    if (services == NULL || !services->video_initialized)
        return false;
    services->pending_internal = false;
    if (services->log_ok)
        logger_info(&services->log, "Video source selected: %d", index);
    return video_session_select(&services->video, index);
}

bool main_services_panel_input_pressed(MainServices *services, int id)
{
    int value = 0;
    if (services == NULL || !services->panel_started)
        return false;
    return PanelIoController_input_value(&services->panel, id, &value) &&
           value != 0;
}

bool main_services_pulse_panel_led(MainServices *services, int led_id,
                                   const char *name, int duration_ms)
{
    if (services == NULL || !services->panel_started)
        return false;
    return PanelIoController_pulse_led(&services->panel, led_id, name,
                                       duration_ms);
}

VmSharedFrame *main_services_acquire_frame(MainServices *services)
{
    if (services == NULL || !services->video_initialized)
        return NULL;
    return video_session_acquire_frame(&services->video);
}

size_t main_services_video_sources(MainServices *services,
    char (*labels)[VM_NAME_CAPACITY], size_t capacity, uint64_t *generation)
{
    size_t count;
    if (services == NULL || !services->mutex_ok)
        return 0U;
    (void)pthread_mutex_lock(&services->mutex);
    count = services->source_count < capacity ? services->source_count
                                              : capacity;
    for (size_t i = 0U; labels != NULL && i < count; ++i)
        (void)snprintf(labels[i], VM_NAME_CAPACITY, "%s",
                       services->sources[i].label);
    if (generation != NULL)
        *generation = services->source_generation;
    (void)pthread_mutex_unlock(&services->mutex);
    return count;
}

bool main_services_adsb_ppi_scene(MainServices *services, int width, int height,
                                  AdsbPpiScene *scene)
{
    if (scene != NULL)
        memset(scene, 0, sizeof(*scene));
    if (services == NULL || scene == NULL || !services->adsb_started)
        return false;
    return AdsbTrackerModule_build_ppi_scene(&services->adsb, width, height,
                                             NULL, NULL, scene);
}

bool main_services_video_source_is_local(MainServices *services, size_t index)
{
    bool local;
    if (services == NULL || !services->mutex_ok)
        return false;
    (void)pthread_mutex_lock(&services->mutex);
    local = index < services->source_count &&
            strcmp(services->sources[index].origin, "local") == 0;
    (void)pthread_mutex_unlock(&services->mutex);
    return local;
}

bool main_services_video_source_path(MainServices *services, size_t index,
                                     char *output, size_t capacity)
{
    bool found;
    if (services == NULL || !services->mutex_ok || output == NULL ||
        capacity == 0U)
        return false;
    (void)pthread_mutex_lock(&services->mutex);
    found = index < services->source_count;
    (void)snprintf(output, capacity, "%s",
                   found ? services->sources[index].target.path : "");
    (void)pthread_mutex_unlock(&services->mutex);
    return found;
}

bool main_services_camera_tracker(MainServices *services,
                                  MainCameraTracker *out)
{
    TrackerTelemetrySnapshot snapshot;
    if (out == NULL)
        return false;
    memset(out, 0, sizeof(*out));
    if (services == NULL || !services->camera_started)
        return false;
    /* get_snapshot applies the staleness rule and initialises the struct. */
    mt_camera_get_snapshot(&services->camera, &snapshot);
    out->received = snapshot.updated_ms > 0.0;
    out->updated_ms = snapshot.updated_ms;
    out->active = snapshot.active;
    out->camera_id = snapshot.camera_id;
    out->track_cam_id = snapshot.track_cam_id;
    out->track_mode = snapshot.track_mode;
    out->track_type = snapshot.track_type;
    out->detection_mode = snapshot.detection_mode;
    out->tracker_ret_x = snapshot.tracker_ret_x;
    out->tracker_ret_y = snapshot.tracker_ret_y;
    out->tracker_bb_w = snapshot.tracker_bb_w;
    out->tracker_bb_h = snapshot.tracker_bb_h;
    out->thermal_ret_x = snapshot.thermal_ret_x;
    out->thermal_ret_y = snapshot.thermal_ret_y;
    out->low_light_ret_x = snapshot.low_light_ret_x;
    out->low_light_ret_y = snapshot.low_light_ret_y;
    out->day_ret_x = snapshot.day_ret_x;
    out->day_ret_y = snapshot.day_ret_y;
    out->thermal_fov_deg = snapshot.thermal_fov_deg;
    out->low_light_fov_deg = snapshot.low_light_fov_deg;
    out->day_fov_deg = snapshot.day_fov_deg;
    out->lrf_range_m = snapshot.lrf_range_m;
    mt_tracker_snapshot_free(&snapshot);
    return true;
}

void main_services_stop(MainServices *services)
{
    if (services == NULL)
        return;
    main_services_lifecycle(services, "runtime", "stop", NULL);
    /* Reverse of main_services_start(). */
    if (services->adsb_started)
    {
        AdsbTrackerModule_stop(&services->adsb);
        services->adsb_started = false;
        main_services_lifecycle(services, "adsb", "stopped", NULL);
    }
    if (services->radar_started)
    {
        RadarTrackerModule_stop(&services->radar);
        services->radar_started = false;
        main_services_lifecycle(services, "radar", "stopped", NULL);
    }
    if (services->panel_started)
    {
        PanelIoController_stop(&services->panel);
        services->panel_started = false;
        main_services_lifecycle(services, "panel-io", "stopped", NULL);
    }
    if (services->drive_started)
    {
        mt_drive_stop(&services->drive);
        services->drive_started = false;
        main_services_lifecycle(services, "drive-telemetry", "stopped", NULL);
    }
    if (services->imu_started)
    {
        mt_imu_stop(&services->imu);
        services->imu_started = false;
        main_services_lifecycle(services, "imu-telemetry", "stopped", NULL);
    }
    if (services->cce_started)
    {
        mt_cce_stop(&services->cce);
        services->cce_started = false;
        main_services_lifecycle(services, "cce-status", "stopped", NULL);
    }
    if (services->wcs_started)
    {
        mt_wcs_stop(&services->wcs);
        services->wcs_started = false;
        main_services_lifecycle(services, "wcs-status", "stopped", NULL);
    }
    if (services->joystick_started)
    {
        joystick_drop_listener_stop(services->joystick);
        services->joystick_started = false;
        main_services_lifecycle(services, "joystick-drop", "stopped", NULL);
    }
    if (services->camera_started)
    {
        mt_camera_stop(&services->camera);
        services->camera_started = false;
        main_services_lifecycle(services, "camera-telemetry", "stopped", NULL);
    }
    if (services->tracker_publish != NULL)
    {
        tracker_publish_destroy(services->tracker_publish);
        services->tracker_publish = NULL;
        main_services_lifecycle(services, "tracker-telemetry-publish", "stopped", NULL);
    }
    if (services->video_initialized)
    {
        video_session_stop(&services->video);
        if (services->video_started)
            main_services_lifecycle(services, "video", "stopped", NULL);
        services->video_started = false;
    }
    services->scanner_pending = false;
    services->started = false;
    main_services_lifecycle(services, "runtime", "stopped", NULL);
}

void main_services_destroy(MainServices *services)
{
    if (services == NULL)
        return;
    main_services_stop(services);
    if (services->adsb_init)
        AdsbTrackerModule_destroy(&services->adsb);
    if (services->radar_init)
        RadarTrackerModule_destroy(&services->radar);
    if (services->panel_init)
        PanelIoController_destroy(&services->panel);
    if (services->drive_init)
        mt_drive_dispose(&services->drive);
    if (services->imu_init)
        mt_imu_dispose(&services->imu);
    if (services->cce_init)
        mt_cce_dispose(&services->cce);
    if (services->wcs_init)
        mt_wcs_dispose(&services->wcs);
    joystick_drop_listener_destroy(services->joystick);
    services->joystick = NULL;
    if (services->camera_init)
        mt_camera_dispose(&services->camera);
    if (services->scanner_initialized)
        video_sources_scanner_dispose(&services->scanner);
    if (services->video_initialized)
        video_session_destroy(&services->video);
    if (services->mutex_ok)
        (void)pthread_mutex_destroy(&services->mutex);
    main_services_lifecycle(services, "runtime", "destroyed", NULL);
    if (services->log_ok)
        logger_close(&services->log);
    free(services);
}

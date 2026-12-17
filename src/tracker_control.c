#define _POSIX_C_SOURCE 200809L

#include "tracker_control.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <time.h>
#include <limits.h>

#include <pthread.h>

static bool tracker_mutex_init(TrackerMutex *mutex)
{
    return pthread_mutex_init(mutex, NULL) == 0;
}
static void tracker_mutex_lock(TrackerMutex *mutex)
{
    (void)pthread_mutex_lock(mutex);
}
static void tracker_mutex_unlock(TrackerMutex *mutex)
{
    (void)pthread_mutex_unlock(mutex);
}
static void tracker_mutex_destroy(TrackerMutex *mutex)
{
    (void)pthread_mutex_destroy(mutex);
}

#define TRACKER_REJECTED_REASON_CAPACITY 256U
#define TRACKER_CAMERA_KEY_CAPACITY 32U
#define TRACKER_IDENTIFIER_CAPACITY 256U

static int64_t tracker_wallclock_us(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0)
        return 0;
    return (int64_t)ts.tv_sec * INT64_C(1000000) + ts.tv_nsec / 1000;
}

static int64_t tracker_monotonic_us(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0;
    return (int64_t)ts.tv_sec * INT64_C(1000000) + ts.tv_nsec / 1000;
}

static double tracker_max(double left, double right)
{
    return right > left ? right : left;
}

static double tracker_min(double left, double right)
{
    return right < left ? right : left;
}

static double tracker_nonnegative(double value)
{
    return tracker_max(0.0, value);
}

static const char *tracker_camera_key_for_id(int track_cam_id)
{
    switch (track_cam_id)
    {
    case 1:
        return "thermal";
    case 2:
        return "low_light";
    case 3:
        return "day";
    default:
        return "unknown";
    }
}

static bool tracker_camera_key_equals(const char *input, const char *wanted)
{
    const unsigned char *begin;
    const unsigned char *end;
    size_t wanted_length;

    if (input == NULL)
        return false;
    begin = (const unsigned char *)input;
    while (*begin != '\0' && isspace(*begin))
        ++begin;
    end = begin + strlen((const char *)begin);
    while (end > begin && isspace(end[-1]))
        --end;
    wanted_length = strlen(wanted);
    if ((size_t)(end - begin) != wanted_length)
        return false;

    for (size_t i = 0; i < wanted_length; ++i)
    {
        if (tolower(begin[i]) != (unsigned char)wanted[i])
            return false;
    }
    return true;
}

static void tracker_reticle_for_camera(const TrackerTelemetrySnapshot *snapshot,
                                       const char *camera_key,
                                       int *reticle_x,
                                       int *reticle_y,
                                       double *horizontal_fov_deg)
{
    *reticle_x = 0;
    *reticle_y = 0;
    *horizontal_fov_deg = 0.0;

    if (tracker_camera_key_equals(camera_key, "thermal"))
    {
        *reticle_x = snapshot->thermal_ret_x;
        *reticle_y = snapshot->thermal_ret_y;
        *horizontal_fov_deg = snapshot->thermal_fov_deg;
    }
    else if (tracker_camera_key_equals(camera_key, "low_light"))
    {
        *reticle_x = snapshot->low_light_ret_x;
        *reticle_y = snapshot->low_light_ret_y;
        *horizontal_fov_deg = snapshot->low_light_fov_deg;
    }
    else if (tracker_camera_key_equals(camera_key, "day"))
    {
        *reticle_x = snapshot->day_ret_x;
        *reticle_y = snapshot->day_ret_y;
        *horizontal_fov_deg = snapshot->day_fov_deg;
    }
}

static int tracker_snap_dimension(int value)
{
    static const int standards[] = {640, 720, 1080, 1280, 1920, 2048, 3840};
    int numeric = value < 1 ? 1 : value;
    for (size_t i = 0; i < sizeof(standards) / sizeof(standards[0]); ++i)
    {
        if (abs(numeric - standards[i]) <= 2)
            return standards[i];
    }
    return numeric;
}

static int tracker_twice_dimension(int value)
{
    if (value <= 0)
        return 0;
    if (value > INT_MAX / 2)
        return INT_MAX;
    return tracker_snap_dimension(value * 2);
}

static void tracker_resolution_from_reticle(int reticle_x,
                                            int reticle_y,
                                            int *width,
                                            int *height)
{
    *width = tracker_twice_dimension(reticle_x);
    *height = tracker_twice_dimension(reticle_y);
}

static double tracker_radians(double degrees)
{
    return degrees * (3.14159265358979323846 / 180.0);
}

static double tracker_degrees(double radians)
{
    return radians * (180.0 / 3.14159265358979323846);
}

static void tracker_fov_axes(double horizontal_fov_deg,
                             int source_width,
                             int source_height,
                             double *horizontal,
                             double *vertical)
{
    double half_horizontal_radians;
    int width = source_width < 1 ? 1 : source_width;
    int height = source_height < 1 ? 1 : source_height;

    *horizontal = tracker_max(0.0, horizontal_fov_deg);
    *vertical = 0.0;
    if (*horizontal <= 0.0)
        return;

    half_horizontal_radians = tracker_radians(*horizontal) / 2.0;
    *vertical = tracker_degrees(
        2.0 * atan(tan(half_horizontal_radians) *
                   ((double)height / (double)width)));
}

static double tracker_pixels_to_angle(double pixel_error,
                                      int frame_extent,
                                      double fov_deg)
{
    double half_extent = tracker_max(1.0, (double)frame_extent / 2.0);
    double half_fov = tracker_radians(tracker_max(1e-6, fov_deg)) / 2.0;
    return tracker_degrees(atan((pixel_error / half_extent) * tan(half_fov)));
}

static bool tracker_append_reason(char *buffer,
                                  size_t capacity,
                                  const char *reason)
{
    size_t used = strlen(buffer);
    size_t length = strlen(reason);
    size_t separator = used == 0 ? 0 : 1;
    if (used + separator + length >= capacity)
        return false;
    if (separator != 0)
        buffer[used++] = ',';
    memcpy(buffer + used, reason, length + 1);
    return true;
}

static bool tracker_copy_identifier(TrackerIdentifier *destination,
                                    const TrackerInputIdentifier *source)
{
    size_t length;

    destination->kind = source->kind;
    if (source->kind == TRACKER_ID_INTEGER)
    {
        destination->value.integer = source->value.integer;
        return true;
    }
    if (source->kind == TRACKER_ID_NULL)
        return true;
    if (source->kind != TRACKER_ID_STRING)
        return false;
    if (source->value.string == NULL)
    {
        destination->kind = TRACKER_ID_NULL;
        return true;
    }
    length = strlen(source->value.string);
    if (length >= sizeof(destination->value.string))
        return false;
    memcpy(destination->value.string, source->value.string, length + 1);
    return true;
}

static void tracker_get_rejection_reason(const TrackerTelemetrySnapshot *snapshot,
                                         int frame_width,
                                         int frame_height,
                                         int reticle_x,
                                         int reticle_y,
                                         double horizontal_fov_deg,
                                         double vertical_fov_deg,
                                         int center_x,
                                         int center_y,
                                         int box_width,
                                         int box_height,
                                         bool tracker_source_valid,
                                         char *reason,
                                         size_t reason_capacity)
{
    reason[0] = '\0';
    if (!tracker_source_valid &&
        !tracker_append_reason(reason, reason_capacity,
                               "invalid_tracker_status"))
        return;
    if (frame_width <= 0 || frame_height <= 0 ||
        reticle_x <= 0 || reticle_y <= 0 ||
        horizontal_fov_deg <= 0.0 || vertical_fov_deg <= 0.0)
        (void)tracker_append_reason(reason, reason_capacity,
                                    "missing_sensor_metadata");
    if (box_width <= 0 || box_height <= 0 ||
        center_x <= 0 || center_y <= 0 ||
        center_x > frame_width || center_y > frame_height)
        (void)tracker_append_reason(reason, reason_capacity, "invalid_bbox");
    (void)snapshot;
}

static double tracker_clamp_angle(double value, double limit)
{
    if (limit <= 0.0)
        return value;
    return tracker_max(-limit, tracker_min(limit, value));
}

void tracker_control_output_settings_init(TrackerOutputSettings *settings)
{
    if (settings == NULL)
        return;
    settings->pixel_deadband_px = 4.0;
    settings->pixel_hold_band_px = 8.0;
    settings->angular_deadband_deg = 0.03;
    settings->max_pan_error_deg = 5.0;
    settings->max_tilt_error_deg = 5.0;
    settings->max_measurement_jump_deg = 1.0;
    settings->reject_impossible_angular_jump = true;
    settings->tracker_pan_invert = false;
    settings->tracker_tilt_invert = false;
}

bool tracker_measurement_mailbox_init(TrackerMeasurementMailbox *mailbox)
{
    if (mailbox == NULL)
        return false;
    memset(mailbox, 0, sizeof(*mailbox));
    if (!tracker_mutex_init(&mailbox->lock))
        return false;
    mailbox->initialized = true;
    return true;
}

void tracker_measurement_mailbox_destroy(TrackerMeasurementMailbox *mailbox)
{
    if (mailbox == NULL || !mailbox->initialized)
        return;
    tracker_mutex_destroy(&mailbox->lock);
    mailbox->initialized = false;
}

bool tracker_measurement_mailbox_submit(
    TrackerMeasurementMailbox *mailbox,
    const RelativeAngleMeasurement *measurement,
    uint64_t *version)
{
    if (mailbox == NULL || measurement == NULL || !mailbox->initialized)
        return false;
    tracker_mutex_lock(&mailbox->lock);
    if (mailbox->measurement_version == UINT64_MAX)
    {
        tracker_mutex_unlock(&mailbox->lock);
        return false;
    }
    mailbox->latest_physical_measurement = *measurement;
    mailbox->has_measurement = true;
    ++mailbox->measurement_version;
    if (version != NULL)
        *version = mailbox->measurement_version;
    tracker_mutex_unlock(&mailbox->lock);
    return true;
}

bool tracker_measurement_mailbox_take_pending(
    TrackerMeasurementMailbox *mailbox,
    RelativeAngleMeasurement *measurement,
    bool *has_measurement,
    uint64_t *version)
{
    if (mailbox == NULL || measurement == NULL ||
        has_measurement == NULL || version == NULL ||
        !mailbox->initialized)
        return false;
    tracker_mutex_lock(&mailbox->lock);
    if (mailbox->measurement_version <= mailbox->published_version)
    {
        *has_measurement = false;
        *version = mailbox->published_version;
    }
    else
    {
        *has_measurement = mailbox->has_measurement;
        *measurement = mailbox->latest_physical_measurement;
        *version = mailbox->measurement_version;
    }
    tracker_mutex_unlock(&mailbox->lock);
    return true;
}

bool tracker_measurement_mailbox_mark_published(
    TrackerMeasurementMailbox *mailbox,
    uint64_t version)
{
    if (mailbox == NULL || !mailbox->initialized)
        return false;
    tracker_mutex_lock(&mailbox->lock);
    if (version > mailbox->published_version)
        mailbox->published_version = version;
    tracker_mutex_unlock(&mailbox->lock);
    return true;
}

bool tracker_control_processor_init(
    TrackerControlProcessor *processor,
    TrackerMeasurementSubmit submit,
    void *publisher_context,
    const TrackerOutputSettings *settings)
{
    if (processor == NULL || submit == NULL)
        return false;
    memset(processor, 0, sizeof(*processor));
    if (!tracker_mutex_init(&processor->lock))
        return false;
    processor->settings = settings != NULL ? *settings :
        (TrackerOutputSettings){4.0, 8.0, 0.03, 5.0, 5.0, 1.0,
                                true, false, false};
    processor->submit = submit;
    processor->publisher_context = publisher_context;
    processor->next_md_measurement_id = 1;
    processor->initialized = true;
    return true;
}

void tracker_control_processor_destroy(TrackerControlProcessor *processor)
{
    if (processor == NULL || !processor->initialized)
        return;
    tracker_mutex_destroy(&processor->lock);
    processor->initialized = false;
}

static bool tracker_build_measurement(
    TrackerControlProcessor *processor,
    const TrackerTelemetrySnapshot *snapshot,
    int64_t md_measurement_id,
    int64_t source_sequence_gap,
    int64_t md_rx_wallclock_us,
    int64_t md_rx_monotonic_us,
    RelativeAngleMeasurement *measurement)
{
    const char *camera_key = snapshot->tracker_camera_key;
    int reticle_x, reticle_y, frame_width, frame_height;
    int tracker_center_x = snapshot->tracker_ret_x;
    int tracker_center_y = snapshot->tracker_ret_y;
    int tracker_box_width = snapshot->tracker_bb_w;
    int tracker_box_height = snapshot->tracker_bb_h;
    double horizontal_fov_deg, vertical_fov_deg;
    double raw_pan_error_deg = 0.0, raw_tilt_error_deg = 0.0;
    double pan_error_deg = 0.0, tilt_error_deg = 0.0;
    bool tracker_source_valid =
        !snapshot->has_tracker_valid || snapshot->tracker_valid;
    char rejected_reason[TRACKER_REJECTED_REASON_CAPACITY] = "";

    if (camera_key == NULL || tracker_camera_key_equals(camera_key, ""))
        camera_key = tracker_camera_key_for_id(snapshot->track_cam_id);
    tracker_reticle_for_camera(snapshot, camera_key,
                               &reticle_x, &reticle_y,
                               &horizontal_fov_deg);
    tracker_resolution_from_reticle(reticle_x, reticle_y,
                                    &frame_width, &frame_height);
    tracker_fov_axes(horizontal_fov_deg, frame_width, frame_height,
                     &horizontal_fov_deg, &vertical_fov_deg);
    tracker_get_rejection_reason(snapshot, frame_width, frame_height,
        reticle_x, reticle_y, horizontal_fov_deg, vertical_fov_deg,
        tracker_center_x, tracker_center_y, tracker_box_width,
        tracker_box_height, tracker_source_valid, rejected_reason,
        sizeof(rejected_reason));

    if (rejected_reason[0] == '\0')
    {
        raw_pan_error_deg = tracker_pixels_to_angle(
            (double)(tracker_center_x - reticle_x), frame_width,
            horizontal_fov_deg);
        raw_tilt_error_deg = -tracker_pixels_to_angle(
            (double)(tracker_center_y - reticle_y), frame_height,
            vertical_fov_deg);
        if (processor->settings.tracker_pan_invert)
            raw_pan_error_deg *= -1.0;
        if (processor->settings.tracker_tilt_invert)
            raw_tilt_error_deg *= -1.0;

        if (processor->settings.reject_impossible_angular_jump &&
            processor->has_last_pan_error &&
            processor->has_last_tilt_error &&
            tracker_nonnegative(
                processor->settings.max_measurement_jump_deg) > 0.0 &&
            (fabs(raw_pan_error_deg - processor->last_pan_error_deg) >
                 tracker_nonnegative(
                     processor->settings.max_measurement_jump_deg) ||
             fabs(raw_tilt_error_deg - processor->last_tilt_error_deg) >
                 tracker_nonnegative(
                     processor->settings.max_measurement_jump_deg)))
            (void)tracker_append_reason(rejected_reason,
                sizeof(rejected_reason), "impossible_angular_jump");

        pan_error_deg = tracker_clamp_angle(raw_pan_error_deg,
            tracker_nonnegative(processor->settings.max_pan_error_deg));
        tilt_error_deg = tracker_clamp_angle(raw_tilt_error_deg,
            tracker_nonnegative(processor->settings.max_tilt_error_deg));
    }

    memset(measurement, 0, sizeof(*measurement));
    measurement->schema_version = 2;
    measurement->md_measurement_id = md_measurement_id;
    measurement->camera_source_sequence =
        snapshot->camera_source_sequence != 0
            ? snapshot->camera_source_sequence : snapshot->tracker_frame_id;
    measurement->camera_source_sequence_synthetic =
        snapshot->camera_source_sequence_synthetic;
    measurement->owl_packet_sequence = snapshot->owl_packet_sequence;
    if (!tracker_copy_identifier(&measurement->owl_boot_id,
                                 &snapshot->owl_boot_id) ||
        !tracker_copy_identifier(&measurement->source_event_id,
                                 &snapshot->source_event_id))
        return false;
    measurement->camera_timestamp_us = snapshot->camera_timestamp_us;
    measurement->camera_to_owl_raw_offset_us =
        snapshot->camera_to_owl_raw_offset_us;
    measurement->camera_to_owl_min_offset_us =
        snapshot->camera_to_owl_min_offset_us;
    measurement->camera_to_owl_excess_delay_us =
        snapshot->camera_to_owl_excess_delay_us;
    measurement->camera_clock_drift_ppm = snapshot->camera_clock_drift_ppm;
    measurement->owl_rx_wallclock_us = snapshot->owl_rx_wallclock_us;
    measurement->owl_tx_wallclock_us = snapshot->owl_tx_wallclock_us != 0
        ? snapshot->owl_tx_wallclock_us : snapshot->owl_timestamp_us;
    measurement->md_rx_wallclock_us = md_rx_wallclock_us;
    measurement->md_rx_monotonic_us = md_rx_monotonic_us;
    measurement->md_angle_compute_complete_wallclock_us =
        tracker_wallclock_us();
    measurement->md_angle_compute_complete_monotonic_us =
        tracker_monotonic_us();
    measurement->raw_pan_error_deg = raw_pan_error_deg;
    measurement->raw_tilt_error_deg = raw_tilt_error_deg;
    measurement->pan_error_deg = pan_error_deg;
    measurement->tilt_error_deg = tilt_error_deg;
    measurement->tracker_confidence = snapshot->tracker_confidence;
    measurement->tracker_locked = snapshot->active;
    measurement->tracker_source_valid = tracker_source_valid;
    measurement->measurement_is_physical = true;
    measurement->measurement_is_synthetic = false;
    measurement->control_eligible = rejected_reason[0] == '\0';
    measurement->camera_timestamp_valid = snapshot->camera_timestamp_us > 0;
    measurement->camera_timestamp_parse_valid =
        snapshot->camera_timestamp_parse_valid;
    measurement->camera_timestamp_range_valid =
        snapshot->camera_timestamp_range_valid;
    measurement->camera_timestamp_clock_valid =
        snapshot->camera_timestamp_clock_valid;
    measurement->timestamp_sequence_valid =
        snapshot->timestamp_sequence_valid;
    measurement->owl_timestamp_valid =
        measurement->owl_tx_wallclock_us > 0;
    measurement->source_sequence_gap = source_sequence_gap;
    memcpy(measurement->measurement_rejected_reason, rejected_reason,
           strlen(rejected_reason) + 1);
    return true;
}

bool tracker_control_processor_process_snapshot(
    TrackerControlProcessor *processor,
    const TrackerTelemetrySnapshot *snapshot,
    int64_t md_rx_wallclock_us,
    int64_t md_rx_monotonic_us)
{
    RelativeAngleMeasurement measurement;
    int64_t camera_source_sequence, owl_packet_sequence;
    int64_t source_sequence_gap = 0, md_measurement_id;

    if (processor == NULL || snapshot == NULL ||
        !processor->initialized)
        return false;

    camera_source_sequence = snapshot->camera_source_sequence != 0
        ? snapshot->camera_source_sequence : snapshot->tracker_frame_id;
    owl_packet_sequence = snapshot->owl_packet_sequence;

    tracker_mutex_lock(&processor->lock);
    if (processor->has_last_source_key &&
        processor->last_source_camera_sequence == camera_source_sequence &&
        processor->last_source_owl_sequence == owl_packet_sequence &&
        processor->last_source_track_cam_id == snapshot->track_cam_id)
    {
        tracker_mutex_unlock(&processor->lock);
        return false;
    }
    processor->has_last_source_key = true;
    processor->last_source_camera_sequence = camera_source_sequence;
    processor->last_source_owl_sequence = owl_packet_sequence;
    processor->last_source_track_cam_id = snapshot->track_cam_id;
    if (processor->next_md_measurement_id == INT64_MAX)
    {
        tracker_mutex_unlock(&processor->lock);
        return false;
    }
    md_measurement_id = processor->next_md_measurement_id++;

    if (processor->has_last_camera_source_sequence &&
        camera_source_sequence > processor->last_camera_source_sequence)
    {
        int64_t gap = camera_source_sequence -
                      processor->last_camera_source_sequence - 1;
        source_sequence_gap = gap > 0 ? gap : 0;
    }
    processor->has_last_camera_source_sequence = true;
    processor->last_camera_source_sequence = camera_source_sequence;

    if (!tracker_build_measurement(processor, snapshot, md_measurement_id,
                                   source_sequence_gap,
                                   md_rx_wallclock_us,
                                   md_rx_monotonic_us, &measurement))
    {
        tracker_mutex_unlock(&processor->lock);
        return false;
    }
    if (measurement.control_eligible)
    {
        processor->last_pan_error_deg = measurement.pan_error_deg;
        processor->last_tilt_error_deg = measurement.tilt_error_deg;
        processor->has_last_pan_error = true;
        processor->has_last_tilt_error = true;
    }
    processor->last_measurement_monotonic_us = md_rx_monotonic_us;
    tracker_mutex_unlock(&processor->lock);

    return processor->submit(processor->publisher_context, &measurement);
}

static bool tracker_json_string(FILE *output, const char *value)
{
    static const char hex[] = "0123456789abcdef";
    const unsigned char *cursor = (const unsigned char *)(value != NULL ? value : "");
    if (fputc('"', output) == EOF)
        return false;
    /* json.dumps(ensure_ascii=True): short escapes for \b \f \n \r \t,
     * \u00XX for other controls, \uXXXX (surrogate pairs above U+FFFF) for
     * every non-ASCII code point of the UTF-8 input. */
    while (*cursor != '\0')
    {
        unsigned char c = *cursor++;
        const char *short_escape = c == '\b' ? "\\b" : c == '\f' ? "\\f" : c == '\n' ? "\\n"
            : c == '\r' ? "\\r" : c == '\t' ? "\\t" : NULL;
        if (c == '"' || c == '\\')
        {
            if (fputc('\\', output) == EOF || fputc(c, output) == EOF)
                return false;
        }
        else if (short_escape != NULL)
        {
            if (fputs(short_escape, output) < 0)
                return false;
        }
        else if (c < 0x20)
        {
            if (fputs("\\u00", output) < 0 ||
                fputc(hex[c >> 4], output) == EOF ||
                fputc(hex[c & 15], output) == EOF)
                return false;
        }
        else if (c < 0x80)
        {
            if (fputc(c, output) == EOF)
                return false;
        }
        else
        {
            unsigned long code = 0xFFFDUL;      /* invalid UTF-8 -> U+FFFD */
            int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
            if (extra > 0)
            {
                unsigned long value = c & (0x3FU >> extra);
                int i;
                for (i = 0; i < extra && (cursor[i] & 0xC0U) == 0x80U; ++i)
                    value = (value << 6) | (cursor[i] & 0x3FU);
                if (i == extra)
                {
                    code = value;
                    cursor += extra;
                }
            }
            if (code > 0xFFFFUL)
            {
                code -= 0x10000UL;
                if (fprintf(output, "\\u%04lx\\u%04lx", 0xD800UL + (code >> 10),
                            0xDC00UL + (code & 0x3FFUL)) < 0)
                    return false;
            }
            else if (fprintf(output, "\\u%04lx", code) < 0)
                return false;
        }
    }
    return fputc('"', output) != EOF;
}

static bool tracker_json_identifier(FILE *output,
                                    const TrackerIdentifier *identifier)
{
    if (identifier->kind == TRACKER_ID_NULL)
        return fputs("null", output) >= 0;
    if (identifier->kind == TRACKER_ID_STRING)
        return tracker_json_string(output, identifier->value.string);
    return fprintf(output, "%lld",
                   (long long)identifier->value.integer) >= 0;
}

static bool tracker_json_field_separator(FILE *output, const char *name,
                                         bool *first)
{
    if (!*first && fputc(',', output) == EOF)
        return false;
    *first = false;
    return tracker_json_string(output, name) && fputc(':', output) != EOF;
}

static bool tracker_payload_int(FILE *out, const char *name, int64_t value,
                                bool *first)
{
    return tracker_json_field_separator(out, name, first) &&
           fprintf(out, "%lld", (long long)value) >= 0;
}

/* Python float repr() as json.dumps writes it: the shortest digits that
 * round-trip, fixed notation for exponents -4..15, otherwise d.ddde+XX, and
 * always a fractional part or exponent ("2.0", "0.1", "1e-05", "1e+16"). */
static void tracker_python_float(double value, char *out, size_t capacity)
{
    char sci[40], digits[24];
    int precision, exponent, count = 0;
    size_t used = 0U;
    for (precision = 0; precision < 17; ++precision)
    {
        (void)snprintf(sci, sizeof(sci), "%.*e", precision, value);
        if (strtod(sci, NULL) == value)
            break;
    }
    (void)snprintf(sci, sizeof(sci), "%.*e", precision, value);
    /* sci = [-]d[.ddd]e[+-]XX */
    for (const char *p = sci; *p != '\0' && *p != 'e'; ++p)
        if (isdigit((unsigned char)*p))
            digits[count++] = *p;
    digits[count] = '\0';
    exponent = atoi(strchr(sci, 'e') + 1);
    while (count > 1 && digits[count - 1] == '0')
        digits[--count] = '\0';
    if (value < 0 || (value == 0.0 && signbit(value)))
        out[used++] = '-';
    if (exponent >= -4 && exponent < 16)
    {
        if (exponent < 0)
        {
            used += (size_t)snprintf(out + used, capacity - used, "0.");
            for (int i = -1; i > exponent; --i)
                out[used++] = '0';
            used += (size_t)snprintf(out + used, capacity - used, "%s", digits);
        }
        else
        {
            for (int i = 0; i <= exponent; ++i)
                out[used++] = i < count ? digits[i] : '0';
            out[used++] = '.';
            if (count > exponent + 1)
                used += (size_t)snprintf(out + used, capacity - used, "%s",
                                         digits + exponent + 1);
            else
                out[used++] = '0';
        }
        out[used] = '\0';
    }
    else
        (void)snprintf(out + used, capacity - used, "%c%s%s%se%c%02d", digits[0],
                       count > 1 ? "." : "", count > 1 ? digits + 1 : "", "",
                       exponent < 0 ? '-' : '+', abs(exponent));
}

static bool tracker_payload_double(FILE *out, const char *name, double value,
                                   bool *first)
{
    char text[48];
    if (!isfinite(value))
        value = 0.0;
    tracker_python_float(value, text, sizeof(text));
    return tracker_json_field_separator(out, name, first) &&
           fputs(text, out) >= 0;
}

static bool tracker_payload_bool(FILE *out, const char *name, bool value,
                                 bool *first)
{
    return tracker_json_field_separator(out, name, first) &&
           fputs(value ? "true" : "false", out) >= 0;
}

static bool tracker_payload_string(FILE *out, const char *name,
                                   const char *value, bool *first)
{
    return tracker_json_field_separator(out, name, first) &&
           tracker_json_string(out, value);
}

static bool tracker_reason_has_token(const char *reason,
                                     const char *wanted_token)
{
    const char *cursor = reason;
    while (cursor != NULL && *cursor != '\0')
    {
        char token[128];
        size_t length = 0;
        while (*cursor == ',' || isspace((unsigned char)*cursor))
            ++cursor;
        while (*cursor != '\0' && *cursor != ',')
        {
            unsigned char character = (unsigned char)*cursor++;
            if (isspace(character) || character == '-')
                character = '_';
            if (length + 1 < sizeof(token))
                token[length++] = (char)tolower(character);
        }
        while (length > 0 && token[length - 1] == '_')
            --length;
        token[length] = '\0';
        if (strcmp(token, wanted_token) == 0)
            return true;
    }
    return false;
}

bool tracker_measurement_to_payload_json(
    const RelativeAngleMeasurement *measurement,
    FILE *output)
{
    int64_t tx_wallclock_us, tx_monotonic_us, age_origin_us, age_us;
    bool first = true, tracker_valid, timestamp_valid;
    const char *tracker_status;
    const char *reason;

    if (measurement == NULL || output == NULL)
        return false;
    tx_wallclock_us = tracker_wallclock_us();
    tx_monotonic_us = tracker_monotonic_us();
    timestamp_valid = measurement->camera_timestamp_valid &&
        measurement->camera_timestamp_parse_valid &&
        measurement->camera_timestamp_range_valid &&
        measurement->camera_timestamp_clock_valid;
    tracker_valid = measurement->control_eligible;
    reason = measurement->measurement_rejected_reason;
    if (tracker_valid)
        tracker_status = measurement->tracker_locked ? "TRACKING" : "OK";
    else if (tracker_reason_has_token(reason, "invalid_tracker_status"))
        tracker_status = "INVALID";
    else if (tracker_reason_has_token(reason, "missing_sensor_metadata"))
        tracker_status = "STALE";
    else if (tracker_reason_has_token(reason, "invalid_bbox"))
        tracker_status = "LOST";
    else if (tracker_reason_has_token(reason, "impossible_angular_jump"))
        tracker_status = "INVALID";
    else
        tracker_status = "INVALID";

    if (measurement->camera_timestamp_us > 0)
    {
        int64_t offset = measurement->camera_to_owl_min_offset_us;
        if ((offset > 0 &&
             measurement->camera_timestamp_us > INT64_MAX - offset) ||
            (offset < 0 &&
             measurement->camera_timestamp_us < INT64_MIN - offset))
            age_origin_us = INT64_MAX;
        else
            age_origin_us = measurement->camera_timestamp_us + offset;
    }
    else
    {
        age_origin_us = measurement->owl_tx_wallclock_us != 0
            ? measurement->owl_tx_wallclock_us
            : measurement->md_rx_wallclock_us;
    }
    age_us = tx_wallclock_us > age_origin_us
        ? tx_wallclock_us - age_origin_us : 0;

    if (fputc('{', output) == EOF)
        return false;
#define PINT(n, v) do { if (!tracker_payload_int(output, n, v, &first)) return false; } while (0)
#define PDOUBLE(n, v) do { if (!tracker_payload_double(output, n, v, &first)) return false; } while (0)
#define PBOOL(n, v) do { if (!tracker_payload_bool(output, n, v, &first)) return false; } while (0)
#define PSTRING(n, v) do { if (!tracker_payload_string(output, n, v, &first)) return false; } while (0)

    PINT("schema_version", measurement->schema_version);
    PINT("md_measurement_id", measurement->md_measurement_id);
    PINT("camera_source_sequence", measurement->camera_source_sequence);
    PBOOL("camera_source_sequence_synthetic",
          measurement->camera_source_sequence_synthetic);
    PINT("owl_packet_sequence", measurement->owl_packet_sequence);
    if (!tracker_json_field_separator(output, "owl_boot_id", &first) ||
        !tracker_json_identifier(output, &measurement->owl_boot_id))
        return false;
    if (!tracker_json_field_separator(output, "source_event_id", &first) ||
        !tracker_json_identifier(output, &measurement->source_event_id))
        return false;
    PINT("camera_timestamp_us", measurement->camera_timestamp_us);
    PINT("camera_to_owl_raw_offset_us",
         measurement->camera_to_owl_raw_offset_us);
    PINT("camera_to_owl_min_offset_us",
         measurement->camera_to_owl_min_offset_us);
    PINT("camera_to_owl_excess_delay_us",
         measurement->camera_to_owl_excess_delay_us);
    PDOUBLE("camera_clock_drift_ppm", measurement->camera_clock_drift_ppm);
    PINT("owl_rx_wallclock_us", measurement->owl_rx_wallclock_us);
    PINT("owl_tx_wallclock_us", measurement->owl_tx_wallclock_us);
    PINT("md_rx_wallclock_us", measurement->md_rx_wallclock_us);
    PINT("md_rx_monotonic_us", measurement->md_rx_monotonic_us);
    PINT("md_angle_compute_complete_wallclock_us",
         measurement->md_angle_compute_complete_wallclock_us);
    PINT("md_angle_compute_complete_monotonic_us",
         measurement->md_angle_compute_complete_monotonic_us);
    PDOUBLE("raw_pan_error_deg", measurement->raw_pan_error_deg);
    PDOUBLE("raw_tilt_error_deg", measurement->raw_tilt_error_deg);
    PDOUBLE("pan_error_deg", measurement->pan_error_deg);
    PDOUBLE("tilt_error_deg", measurement->tilt_error_deg);
    PDOUBLE("tracker_confidence", measurement->tracker_confidence);
    PBOOL("tracker_locked", measurement->tracker_locked);
    PBOOL("tracker_source_valid", measurement->tracker_source_valid);
    PBOOL("measurement_is_physical", measurement->measurement_is_physical);
    PBOOL("measurement_is_synthetic", measurement->measurement_is_synthetic);
    PBOOL("control_eligible", measurement->control_eligible);
    PBOOL("camera_timestamp_valid", measurement->camera_timestamp_valid);
    PBOOL("camera_timestamp_parse_valid",
          measurement->camera_timestamp_parse_valid);
    PBOOL("camera_timestamp_range_valid",
          measurement->camera_timestamp_range_valid);
    PBOOL("camera_timestamp_clock_valid",
          measurement->camera_timestamp_clock_valid);
    PBOOL("timestamp_sequence_valid",
          measurement->timestamp_sequence_valid);
    PBOOL("owl_timestamp_valid", measurement->owl_timestamp_valid);
    PINT("source_sequence_gap", measurement->source_sequence_gap);
    PSTRING("measurement_rejected_reason", reason);
    PINT("measurement_id", measurement->md_measurement_id);
    PBOOL("timestamp_valid", timestamp_valid);
    PBOOL("sequence_valid", measurement->timestamp_sequence_valid);
    PDOUBLE("tracker_pan_offset_deg", measurement->pan_error_deg);
    PDOUBLE("tracker_tilt_offset_deg", measurement->tilt_error_deg);
    PINT("md_tx_wallclock_us", tx_wallclock_us);
    PINT("md_tx_monotonic_us", tx_monotonic_us);
    PINT("measurement_age_at_md_tx_us", age_us);
    PBOOL("tracker_valid", tracker_valid);
    PSTRING("tracker_status", tracker_status);
    PSTRING("tracker_state", tracker_status);
    PSTRING("type", "tracker_telemetry");
    PSTRING("source", "main_display_tracker_tx");

#undef PSTRING
#undef PBOOL
#undef PDOUBLE
#undef PINT
    return fputc('}', output) != EOF && !ferror(output);
}
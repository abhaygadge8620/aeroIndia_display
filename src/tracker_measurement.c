
#include "tracker_measurement.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>

#define TRACKER_MEASUREMENT_REASON_CAPACITY 256U
#define TRACKER_MEASUREMENT_MODE_CAPACITY 64U
#define TRACKER_MEASUREMENT_CAMERA_KEY_CAPACITY 128U
#define TRACKER_MEASUREMENT_DECISION_CAPACITY 256U

static double py_max(double first, double second)
{
    return second > first ? second : first;
}

static double py_min(double first, double second)
{
    return second < first ? second : first;
}

static double tracker_clamp(double value, double lower, double upper)
{
    return py_max(lower, py_min(upper, value));
}

static bool tracker_copy_string(char *destination, size_t capacity,
                                const char *source)
{
    size_t length;
    if (destination == NULL || capacity == 0 || source == NULL)
        return false;
    length = strlen(source);
    if (length >= capacity)
        return false;
    memcpy(destination, source, length + 1);
    return true;
}

void tracker_measurement_output_settings_init(TrackerOutputSettings *settings)
{
    if (settings == NULL)
        return;
    memset(settings, 0, sizeof(*settings));
    (void)tracker_copy_string(settings->jitter_reduction_mode,
                              sizeof(settings->jitter_reduction_mode),
                              "none");
    settings->publish_period_ms = 50;
    settings->pixel_deadband_px = 4.0;
    settings->pixel_hold_band_px = 8.0;
    settings->angular_deadband_deg = 0.03;
    settings->max_pan_error_deg = 5.0;
    settings->max_tilt_error_deg = 5.0;
    settings->measurement_lowpass_alpha = 0.35;
    settings->max_measurement_jump_deg = 1.0;
    settings->reject_impossible_angular_jump = true;
    settings->publish_when_lost = true;
    settings->lost_publish_period_ms = 250;
    settings->stale_after_ms = 300;
    settings->include_tracker_metadata = true;
    settings->one_euro_min_cutoff_hz = 1.0;
    settings->one_euro_derivative_cutoff_hz = 1.0;
}

bool tracker_measurement_state_init(TrackerMeasurementState *state)
{
    if (state == NULL)
        return false;
    memset(state, 0, sizeof(*state));
    return tracker_copy_string(state->last_reason,
                               sizeof(state->last_reason), "reset");
}

void tracker_measurement_state_clear_metadata(TrackerMeasurementState *state)
{
    if (state == NULL)
        return;
    for (size_t i = 0; i < state->metadata_count; ++i)
    {
        free(state->metadata[i].key);
        free(state->metadata[i].json_value);
    }
    free(state->metadata);
    state->metadata = NULL;
    state->metadata_count = 0;
    state->metadata_capacity = 0;
}

void tracker_measurement_state_destroy(TrackerMeasurementState *state)
{
    tracker_measurement_state_clear_metadata(state);
}

static bool tracker_metadata_reserve(TrackerMeasurementState *state,
                                     size_t required)
{
    size_t capacity;
    TrackerMetadataEntry *entries;

    if (required <= state->metadata_capacity)
        return true;
    capacity = state->metadata_capacity == 0 ? 4 : state->metadata_capacity;
    while (capacity < required)
    {
        if (capacity > (size_t)-1 / 2)
        {
            capacity = required;
            break;
        }
        capacity *= 2;
    }
    if (capacity > (size_t)-1 / sizeof(*state->metadata))
        return false;
    entries = (TrackerMetadataEntry *)realloc(
        state->metadata, capacity * sizeof(*state->metadata));
    if (entries == NULL)
        return false;
    state->metadata = entries;
    state->metadata_capacity = capacity;
    return true;
}

bool tracker_measurement_state_set_metadata(TrackerMeasurementState *state,
                                            const char *key,
                                            const char *json_value)
{
    char *key_copy;
    char *value_copy;
    size_t key_length, value_length;

    if (state == NULL || key == NULL || json_value == NULL)
        return false;
    key_length = strlen(key);
    value_length = strlen(json_value);
    key_copy = (char *)malloc(key_length + 1);
    value_copy = (char *)malloc(value_length + 1);
    if (key_copy == NULL || value_copy == NULL)
    {
        free(key_copy);
        free(value_copy);
        return false;
    }
    memcpy(key_copy, key, key_length + 1);
    memcpy(value_copy, json_value, value_length + 1);

    for (size_t i = 0; i < state->metadata_count; ++i)
    {
        if (strcmp(state->metadata[i].key, key) == 0)
        {
            free(state->metadata[i].key);
            free(state->metadata[i].json_value);
            state->metadata[i].key = key_copy;
            state->metadata[i].json_value = value_copy;
            return true;
        }
    }

    if (state->metadata_count == (size_t)-1 ||
        !tracker_metadata_reserve(state, state->metadata_count + 1))
    {
        free(key_copy);
        free(value_copy);
        return false;
    }
    state->metadata[state->metadata_count++] =
        (TrackerMetadataEntry){key_copy, value_copy};
    return true;
}

const char *tracker_measurement_state_get_metadata(
    const TrackerMeasurementState *state,
    const char *key)
{
    if (state == NULL || key == NULL)
        return NULL;
    for (size_t i = 0; i < state->metadata_count; ++i)
    {
        if (strcmp(state->metadata[i].key, key) == 0)
            return state->metadata[i].json_value;
    }
    return NULL;
}

static void tracker_normalize_mode(const char *mode,
                                   char *normalized,
                                   size_t capacity)
{
    const unsigned char *begin;
    const unsigned char *end;
    size_t length;

    if (capacity == 0)
        return;
    if (mode == NULL)
        mode = "";
    begin = (const unsigned char *)mode;
    while (*begin != '\0' && isspace(*begin))
        ++begin;
    end = begin + strlen((const char *)begin);
    while (end > begin && isspace(end[-1]))
        --end;
    length = (size_t)(end - begin);
    if (length >= capacity)
        length = capacity - 1;
    for (size_t i = 0; i < length; ++i)
    {
        unsigned char character = begin[i];
        normalized[i] = (char)(character == '-' ? '_' : tolower(character));
    }
    normalized[length] = '\0';
}

static const char *tracker_normalized_mode(const char *mode,
                                          char *buffer,
                                          size_t capacity)
{
    tracker_normalize_mode(mode, buffer, capacity);
    if (strcmp(buffer, "none") == 0 || strcmp(buffer, "off") == 0 ||
        strcmp(buffer, "raw") == 0 || strcmp(buffer, "bypass") == 0)
        return "none";
    if (strcmp(buffer, "one_euro") == 0 ||
        strcmp(buffer, "oneeuro") == 0 || strcmp(buffer, "euro") == 0)
        return "one_euro";
    if (strcmp(buffer, "clamp_lpf") == 0 ||
        strcmp(buffer, "clamp") == 0 || strcmp(buffer, "legacy") == 0)
        return "clamp_lpf";
    return "clamp_lpf";
}

static TrackerPixelShape tracker_shape_axis_pixels(
    double raw_pixel_error,
    bool has_previous_error,
    double previous_error_deg,
    const TrackerOutputSettings *config)
{
    TrackerPixelShape result;
    double deadband_px = py_max(0.0, config->pixel_deadband_px);
    double hold_band_px = py_max(deadband_px, config->pixel_hold_band_px);
    double abs_px = fabs(raw_pixel_error);
    bool was_active = has_previous_error &&
                      fabs(previous_error_deg) > 1e-9;

    result.value = raw_pixel_error;
    result.has_reason = false;
    result.reason = NULL;
    if (abs_px <= deadband_px)
    {
        result.value = 0.0;
        result.has_reason = true;
        result.reason = "pixel_deadband";
    }
    else if (!was_active && abs_px <= hold_band_px)
    {
        result.value = 0.0;
        result.has_reason = true;
        result.reason = "pixel_hold_band";
    }
    return result;
}

static double tracker_pixels_to_angle(double pixel_error,
                                      int frame_extent,
                                      double fov_deg)
{
    double half_extent = py_max(1.0, (double)frame_extent / 2.0);
    double half_fov_rad = (py_max(1e-6, fov_deg) *
                           3.14159265358979323846 / 180.0) / 2.0;
    double normalized = pixel_error / half_extent;
    return atan(normalized * tan(half_fov_rad)) *
           (180.0 / 3.14159265358979323846);
}

static double tracker_alpha_for_cutoff(double cutoff_hz, double dt_sec)
{
    double safe_cutoff_hz = py_max(1e-6, cutoff_hz);
    double safe_dt_sec = py_max(1e-6, dt_sec);
    double tau = 1.0 /
        (2.0 * 3.14159265358979323846 * safe_cutoff_hz);
    return 1.0 / (1.0 + tau / safe_dt_sec);
}

static void tracker_apply_one_euro(
    double raw_value,
    bool has_previous_filtered_value,
    double previous_filtered_value,
    double previous_filtered_derivative,
    double dt_sec,
    double min_cutoff_hz,
    double beta,
    double derivative_cutoff_hz,
    double *filtered_value,
    double *filtered_derivative)
{
    double safe_dt_sec;
    double raw_derivative;
    double derivative_alpha;
    double cutoff_hz;
    double signal_alpha;

    if (!has_previous_filtered_value)
    {
        *filtered_value = raw_value;
        *filtered_derivative = 0.0;
        return;
    }
    safe_dt_sec = py_max(1e-6, dt_sec);
    raw_derivative = (raw_value - previous_filtered_value) / safe_dt_sec;
    derivative_alpha = tracker_alpha_for_cutoff(
        derivative_cutoff_hz, safe_dt_sec);
    *filtered_derivative = previous_filtered_derivative +
        derivative_alpha * (raw_derivative - previous_filtered_derivative);
    cutoff_hz = py_max(1e-6, min_cutoff_hz) +
                py_max(0.0, beta) * fabs(*filtered_derivative);
    signal_alpha = tracker_alpha_for_cutoff(cutoff_hz, safe_dt_sec);
    *filtered_value = previous_filtered_value +
        signal_alpha * (raw_value - previous_filtered_value);
}

static TrackerAngleShape tracker_shape_axis_angle(
    double raw_angle_deg,
    bool has_previous_error,
    double previous_error_deg,
    double angular_limit_deg,
    const TrackerOutputSettings *config)
{
    TrackerAngleShape result = {0};
    double shaped = raw_angle_deg;
    double limit;
    double jump_limit;
    double alpha;

    if (fabs(shaped) <= py_max(0.0, config->angular_deadband_deg))
    {
        result.value = 0.0;
        result.items[result.count++] = "angular_deadband";
        return result;
    }

    limit = py_max(0.0, angular_limit_deg);
    if (limit > 0.0 && fabs(shaped) > limit)
    {
        shaped = copysign(limit, shaped);
        result.items[result.count++] = "angular_clamp";
    }

    jump_limit = py_max(0.0, config->max_measurement_jump_deg);
    if (has_previous_error && jump_limit > 0.0)
    {
        double delta = shaped - previous_error_deg;
        if (fabs(delta) > jump_limit)
        {
            shaped = previous_error_deg + copysign(jump_limit, delta);
            result.items[result.count++] = "jump_clamp";
        }
    }

    alpha = tracker_clamp(config->measurement_lowpass_alpha, 0.0, 1.0);
    if (has_previous_error && fabs(previous_error_deg) > 1e-9 &&
        alpha > 0.0 && alpha < 1.0)
    {
        shaped = previous_error_deg + alpha * (shaped - previous_error_deg);
        result.items[result.count++] = "lowpass";
    }

    if (fabs(shaped) <= py_max(0.0, config->angular_deadband_deg))
    {
        shaped = 0.0;
        if (result.count < 4)
            result.items[result.count++] = "angular_deadband";
    }
    result.value = shaped;
    return result;
}

static bool tracker_reason_append(char *reason, size_t capacity,
                                  const char *label,
                                  const char *const *items,
                                  size_t count)
{
    size_t used = strlen(reason);
    size_t needed = strlen(label) + 1;
    if (count == 0)
        return true;
    for (size_t i = 0; i < count; ++i)
        needed += strlen(items[i]) + (i != 0 ? 1 : 0);
    if (used + (used != 0 ? 1 : 0) + needed >= capacity)
        return false;
    if (used != 0)
        reason[used++] = ',';
    memcpy(reason + used, label, strlen(label));
    used += strlen(label);
    reason[used++] = ':';
    for (size_t i = 0; i < count; ++i)
    {
        if (i != 0)
            reason[used++] = '+';
        memcpy(reason + used, items[i], strlen(items[i]));
        used += strlen(items[i]);
    }
    reason[used] = '\0';
    return true;
}

static void tracker_invalid_result(TrackerMeasurementResult *result,
                                  double pixel_dx,
                                  double pixel_dy,
                                  const char *reason)
{
    memset(result, 0, sizeof(*result));
    result->pixel_dx = pixel_dx;
    result->pixel_dy = pixel_dy;
    result->valid = false;
    (void)tracker_copy_string(result->reason, sizeof(result->reason), reason);
}

bool shape_tracker_measurement(
    double raw_pixel_dx,
    double raw_pixel_dy,
    int frame_width,
    int frame_height,
    double hfov_deg,
    double vfov_deg,
    bool has_previous_pan_error_deg,
    double previous_pan_error_deg,
    bool has_previous_tilt_error_deg,
    double previous_tilt_error_deg,
    const TrackerOutputSettings *config,
    bool has_dt_sec,
    double dt_sec,
    bool has_previous_pan_filtered_deg,
    double previous_pan_filtered_deg,
    bool has_previous_tilt_filtered_deg,
    double previous_tilt_filtered_deg,
    double previous_pan_derivative_deg_per_sec,
    double previous_tilt_derivative_deg_per_sec,
    TrackerMeasurementResult *result)
{
    TrackerPixelShape pixel_pan, pixel_tilt;
    TrackerAngleShape pan_angle = {0};
    TrackerAngleShape tilt_angle = {0};
    char normalized_mode[TRACKER_MEASUREMENT_MODE_CAPACITY];
    const char *mode;
    double raw_pan_error_deg, raw_tilt_error_deg;
    double shaped_pan_error_deg, shaped_tilt_error_deg;
    double pan_derivative = 0.0, tilt_derivative = 0.0;
    const char *pan_reasons[3];
    const char *tilt_reasons[3];
    size_t pan_reason_count = 0, tilt_reason_count = 0;
    char reason[TRACKER_MEASUREMENT_REASON_CAPACITY] = "";
    double effective_dt_sec;

    if (result == NULL || config == NULL)
        return false;
    if (frame_width <= 0 || frame_height <= 0)
    {
        tracker_invalid_result(result, raw_pixel_dx, raw_pixel_dy,
                               "invalid_frame_size");
        return true;
    }
    if (hfov_deg <= 0.0 || vfov_deg <= 0.0)
    {
        tracker_invalid_result(result, raw_pixel_dx, raw_pixel_dy,
                               "invalid_fov");
        return true;
    }

    pixel_pan = tracker_shape_axis_pixels(raw_pixel_dx,
        has_previous_pan_error_deg, previous_pan_error_deg, config);
    pixel_tilt = tracker_shape_axis_pixels(raw_pixel_dy,
        has_previous_tilt_error_deg, previous_tilt_error_deg, config);
    raw_pan_error_deg = tracker_pixels_to_angle(raw_pixel_dx,
                                                frame_width, hfov_deg);
    raw_tilt_error_deg = -tracker_pixels_to_angle(raw_pixel_dy,
                                                  frame_height, vfov_deg);
    if (config->tracker_pan_invert)
        raw_pan_error_deg *= -1.0;
    if (config->tracker_tilt_invert)
        raw_tilt_error_deg *= -1.0;

    mode = tracker_normalized_mode(config->jitter_reduction_mode,
                                   normalized_mode,
                                   sizeof(normalized_mode));
    if (strcmp(mode, "none") == 0)
    {
        shaped_pan_error_deg = raw_pan_error_deg;
        shaped_tilt_error_deg = raw_tilt_error_deg;
        pan_reasons[pan_reason_count++] = "none";
        tilt_reasons[tilt_reason_count++] = "none";
    }
    else if (strcmp(mode, "one_euro") == 0)
    {
        effective_dt_sec = py_max(1e-6, has_dt_sec ? dt_sec :
            (double)config->publish_period_ms / 1000.0);
        {
            double filtered_input_pan = pixel_pan.value == 0.0 ? 0.0 :
                tracker_pixels_to_angle(pixel_pan.value, frame_width,
                                        hfov_deg);
            double filtered_input_tilt = pixel_tilt.value == 0.0 ? 0.0 :
                -tracker_pixels_to_angle(pixel_tilt.value, frame_height,
                                         vfov_deg);
            if (config->tracker_pan_invert)
                filtered_input_pan *= -1.0;
            if (config->tracker_tilt_invert)
                filtered_input_tilt *= -1.0;
            tracker_apply_one_euro(filtered_input_pan,
                has_previous_pan_filtered_deg, previous_pan_filtered_deg,
                previous_pan_derivative_deg_per_sec, effective_dt_sec,
                config->one_euro_min_cutoff_hz, config->one_euro_beta,
                config->one_euro_derivative_cutoff_hz,
                &shaped_pan_error_deg, &pan_derivative);
            tracker_apply_one_euro(filtered_input_tilt,
                has_previous_tilt_filtered_deg, previous_tilt_filtered_deg,
                previous_tilt_derivative_deg_per_sec, effective_dt_sec,
                config->one_euro_min_cutoff_hz, config->one_euro_beta,
                config->one_euro_derivative_cutoff_hz,
                &shaped_tilt_error_deg, &tilt_derivative);
        }
        if (pixel_pan.has_reason)
            pan_reasons[pan_reason_count++] = pixel_pan.reason;
        pan_reasons[pan_reason_count++] = "one_euro";
        if (pixel_tilt.has_reason)
            tilt_reasons[tilt_reason_count++] = pixel_tilt.reason;
        tilt_reasons[tilt_reason_count++] = "one_euro";
        {
            double pan_limit = py_max(0.0, config->max_pan_error_deg);
            double tilt_limit = py_max(0.0, config->max_tilt_error_deg);
            if (pan_limit > 0.0 && fabs(shaped_pan_error_deg) > pan_limit)
            {
                shaped_pan_error_deg = copysign(pan_limit,
                                                shaped_pan_error_deg);
                pan_reasons[pan_reason_count++] = "safety_clamp";
            }
            if (tilt_limit > 0.0 && fabs(shaped_tilt_error_deg) > tilt_limit)
            {
                shaped_tilt_error_deg = copysign(tilt_limit,
                                                 shaped_tilt_error_deg);
                tilt_reasons[tilt_reason_count++] = "safety_clamp";
            }
        }
    }
    else
    {
        if (pixel_pan.value == 0.0)
        {
            shaped_pan_error_deg = 0.0;
            pan_reasons[pan_reason_count++] = pixel_pan.has_reason
                ? pixel_pan.reason : "pixel_deadband";
        }
        else
        {
            pan_angle = tracker_shape_axis_angle(raw_pan_error_deg,
                has_previous_pan_error_deg, previous_pan_error_deg,
                config->max_pan_error_deg, config);
            shaped_pan_error_deg = pan_angle.value;
            for (size_t i = 0; i < pan_angle.count; ++i)
                pan_reasons[pan_reason_count++] = pan_angle.items[i];
        }
        if (pixel_tilt.value == 0.0)
        {
            shaped_tilt_error_deg = 0.0;
            tilt_reasons[tilt_reason_count++] = pixel_tilt.has_reason
                ? pixel_tilt.reason : "pixel_deadband";
        }
        else
        {
            tilt_angle = tracker_shape_axis_angle(raw_tilt_error_deg,
                has_previous_tilt_error_deg, previous_tilt_error_deg,
                config->max_tilt_error_deg, config);
            shaped_tilt_error_deg = tilt_angle.value;
            for (size_t i = 0; i < tilt_angle.count; ++i)
                tilt_reasons[tilt_reason_count++] = tilt_angle.items[i];
        }
    }

    (void)tracker_reason_append(reason, sizeof(reason), "pan",
                                pan_reasons, pan_reason_count);
    (void)tracker_reason_append(reason, sizeof(reason), "tilt",
                                tilt_reasons, tilt_reason_count);
    if (reason[0] == '\0')
        (void)tracker_copy_string(reason, sizeof(reason), "ok");

    memset(result, 0, sizeof(*result));
    result->pan_error_deg = shaped_pan_error_deg;
    result->tilt_error_deg = shaped_tilt_error_deg;
    result->raw_pan_error_deg = raw_pan_error_deg;
    result->raw_tilt_error_deg = raw_tilt_error_deg;
    result->pan_filter_derivative_deg_per_sec = pan_derivative;
    result->tilt_filter_derivative_deg_per_sec = tilt_derivative;
    result->pixel_dx = raw_pixel_dx;
    result->pixel_dy = raw_pixel_dy;
    result->valid = true;
    if (!tracker_copy_string(result->reason, sizeof(result->reason), reason))
        return false;
    return true;
}

bool tracker_demo_sequence(const double *sequence_px,
                           size_t sequence_count,
                           int frame_width,
                           int frame_height,
                           double hfov_deg,
                           double vfov_deg,
                           const TrackerOutputSettings *config,
                           TrackerMeasurementResultList *results)
{
    TrackerOutputSettings default_config;
    bool has_previous_pan = false;
    double previous_pan = 0.0;

    if (results == NULL || (sequence_count != 0 && sequence_px == NULL))
        return false;
    results->items = NULL;
    results->count = 0;
    if (config == NULL)
    {
        tracker_measurement_output_settings_init(&default_config);
        config = &default_config;
    }
    if (sequence_count > (size_t)-1 / sizeof(*results->items))
        return false;
    if (sequence_count != 0)
    {
        results->items = (TrackerMeasurementResult *)calloc(
            sequence_count, sizeof(*results->items));
        if (results->items == NULL)
            return false;
    }
    for (size_t i = 0; i < sequence_count; ++i)
    {
        if (!shape_tracker_measurement(sequence_px[i], 0.0,
                frame_width, frame_height, hfov_deg, vfov_deg,
                has_previous_pan, previous_pan, true, 0.0,
                config, false, 0.0, false, 0.0, false, 0.0,
                0.0, 0.0, &results->items[i]))
        {
            free(results->items);
            results->items = NULL;
            return false;
        }
        previous_pan = results->items[i].pan_error_deg;
        has_previous_pan = true;
        ++results->count;
    }
    return true;
}

void tracker_measurement_result_list_destroy(
    TrackerMeasurementResultList *results)
{
    if (results == NULL)
        return;
    free(results->items);
    results->items = NULL;
    results->count = 0;
}

void tracker_measurement_print_demo(void)
{
    static const double sequence[] = {
        0, 1, 2, 3, 5, 8, 12, 8, 4, 2, -2, -5, -10, 0
    };
    TrackerOutputSettings settings;
    TrackerMeasurementResultList results;
    tracker_measurement_output_settings_init(&settings);
    if (!tracker_demo_sequence(sequence,
            sizeof(sequence) / sizeof(sequence[0]),
            1920, 1080, 10.0, 5.625, &settings, &results))
        return;
    for (size_t i = 0; i < results.count; ++i)
    {
        const TrackerMeasurementResult *result = &results.items[i];
        (void)printf("%02zu px=%+5.1f raw=%+0.4f out=%+0.4f valid=%d reason=%s\n",
                     i + 1, result->pixel_dx, result->raw_pan_error_deg,
                     result->pan_error_deg, result->valid ? 1 : 0,
                     result->reason);
    }
    tracker_measurement_result_list_destroy(&results);
}

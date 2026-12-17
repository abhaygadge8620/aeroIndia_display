
#include "target_speed_estimator.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include <limits.h>

#define TARGET_SPEED_DEG_TO_RAD 0.017453292519943295769236907684886

LrfSampleTimestamp select_lrf_sample_timestamp_us(
    const TargetSpeedTrackerSnapshot *tracker_snapshot)
{
    LrfSampleTimestamp result = {0, false};

    if (tracker_snapshot == NULL ||
        tracker_snapshot->camera_timestamp_us <= 0 ||
        !tracker_snapshot->camera_timestamp_parse_valid ||
        !tracker_snapshot->camera_timestamp_range_valid ||
        !tracker_snapshot->camera_timestamp_clock_valid ||
        !tracker_snapshot->timestamp_sequence_valid)
    {
        return result;
    }

    if ((tracker_snapshot->camera_to_owl_min_offset_us > 0 &&
         tracker_snapshot->camera_timestamp_us >
             INT64_MAX - tracker_snapshot->camera_to_owl_min_offset_us) ||
        (tracker_snapshot->camera_to_owl_min_offset_us < 0 &&
         tracker_snapshot->camera_timestamp_us <
             INT64_MIN - tracker_snapshot->camera_to_owl_min_offset_us))
    {
        return result;
    }

    result.timestamp_us = tracker_snapshot->camera_timestamp_us +
                          tracker_snapshot->camera_to_owl_min_offset_us;
    result.trusted = true;
    return result;
}

double select_target_elevation_deg(double gimbal_tilt_deg,
                                   bool has_tracker_tilt_offset_deg,
                                   double tracker_tilt_offset_deg,
                                   bool tracker_offset_valid)
{
    if (tracker_offset_valid && has_tracker_tilt_offset_deg)
        return gimbal_tilt_deg + tracker_tilt_offset_deg;
    return gimbal_tilt_deg;
}

static TargetSpeedOptionalDouble optional_none(void)
{
    TargetSpeedOptionalDouble result = {false, 0.0};
    return result;
}

static TargetSpeedOptionalDouble optional_some(double value)
{
    TargetSpeedOptionalDouble result = {true, value};
    return result;
}

bool RangeRateEstimator_init(RangeRateEstimator *estimator,
                             double window_ms,
                             int min_samples)
{
    if (estimator == NULL)
        return false;

    estimator->window_ms = fmax(200.0, window_ms);
    estimator->min_samples = (size_t)(min_samples < 2 ? 2 : min_samples);
    estimator->samples = NULL;
    estimator->count = 0;
    estimator->capacity = 0;
    return true;
}

bool RangeRateEstimator_init_default(RangeRateEstimator *estimator)
{
    return RangeRateEstimator_init(estimator, 1500.0, 3);
}

void RangeRateEstimator_reset(RangeRateEstimator *estimator)
{
    if (estimator == NULL)
        return;
    estimator->count = 0;
}

void RangeRateEstimator_destroy(RangeRateEstimator *estimator)
{
    if (estimator == NULL)
        return;
    free(estimator->samples);
    estimator->samples = NULL;
    estimator->count = 0;
    estimator->capacity = 0;
}

static void range_rate_trim(RangeRateEstimator *estimator, double now_ms)
{
    double min_time_ms = now_ms - estimator->window_ms;
    size_t removed = 0;

    while (removed < estimator->count &&
           estimator->samples[removed].timestamp_ms < min_time_ms)
        ++removed;

    if (removed > 0)
    {
        size_t remaining = estimator->count - removed;
        for (size_t i = 0; i < remaining; ++i)
            estimator->samples[i] = estimator->samples[i + removed];
        estimator->count = remaining;
    }
}

static TargetSpeedOptionalDouble range_rate_slope(
    const RangeRateEstimator *estimator)
{
    size_t count = estimator->count;
    double t0, mean_x = 0.0, mean_y = 0.0;
    double variance_x = 0.0, covariance = 0.0;

    if (count < estimator->min_samples)
        return optional_none();

    t0 = estimator->samples[0].timestamp_ms;
    for (size_t i = 0; i < count; ++i)
    {
        double x = (estimator->samples[i].timestamp_ms - t0) / 1000.0;
        mean_x += x;
        mean_y += estimator->samples[i].range_m;
    }
    mean_x /= (double)count;
    mean_y /= (double)count;

    for (size_t i = 0; i < count; ++i)
    {
        double x = (estimator->samples[i].timestamp_ms - t0) / 1000.0;
        double centered_x = x - mean_x;
        variance_x += centered_x * centered_x;
        covariance += centered_x *
                      (estimator->samples[i].range_m - mean_y);
    }

    if (variance_x <= 1e-9)
        return optional_none();
    return optional_some(covariance / variance_x);
}

bool RangeRateEstimator_update(RangeRateEstimator *estimator,
                               double owl_timestamp_ms,
                               double range_m,
                               bool valid,
                               TargetSpeedOptionalDouble *range_rate_mps)
{
    if (estimator == NULL || range_rate_mps == NULL)
        return false;

    *range_rate_mps = optional_none();
    if (!valid)
    {
        RangeRateEstimator_reset(estimator);
        return true;
    }

    if (estimator->count > 0 &&
        owl_timestamp_ms <=
            estimator->samples[estimator->count - 1].timestamp_ms)
    {
        *range_rate_mps = range_rate_slope(estimator);
        return true;
    }

    if (estimator->count == estimator->capacity)
    {
        size_t new_capacity = estimator->capacity == 0
                                  ? 8
                                  : estimator->capacity * 2;
        RangeRateSample *new_samples;

        if (new_capacity < estimator->capacity ||
            new_capacity > SIZE_MAX / sizeof(*estimator->samples))
            return false;
        new_samples = (RangeRateSample *)realloc(
            estimator->samples, new_capacity * sizeof(*estimator->samples));
        if (new_samples == NULL)
            return false;
        estimator->samples = new_samples;
        estimator->capacity = new_capacity;
    }

    estimator->samples[estimator->count++] =
        (RangeRateSample){owl_timestamp_ms, range_m};
    range_rate_trim(estimator, owl_timestamp_ms);
    *range_rate_mps = range_rate_slope(estimator);
    return true;
}

bool TargetSpeedEstimator_init(TargetSpeedEstimator *estimator,
                               double range_window_ms,
                               int range_min_samples)
{
    if (estimator == NULL)
        return false;
    return RangeRateEstimator_init(&estimator->range_rate_estimator,
                                   range_window_ms,
                                   range_min_samples);
}

bool TargetSpeedEstimator_init_default(TargetSpeedEstimator *estimator)
{
    return TargetSpeedEstimator_init(estimator, 1500.0, 3);
}

void TargetSpeedEstimator_reset(TargetSpeedEstimator *estimator)
{
    if (estimator != NULL)
        RangeRateEstimator_reset(&estimator->range_rate_estimator);
}

void TargetSpeedEstimator_destroy(TargetSpeedEstimator *estimator)
{
    if (estimator != NULL)
        RangeRateEstimator_destroy(&estimator->range_rate_estimator);
}

bool TargetSpeedEstimator_update(
    TargetSpeedEstimator *estimator,
    double owl_timestamp_ms,
    double range_m,
    bool range_valid,
    double elevation_deg,
    bool has_pan_rate_deg_per_sec,
    double pan_rate_deg_per_sec,
    bool has_tilt_rate_deg_per_sec,
    double tilt_rate_deg_per_sec,
    bool angular_valid,
    TargetSpeedEstimate *result)
{
    double elevation_rad, pan_rate_rad_per_sec, tilt_rate_rad_per_sec;
    double v_az, v_el, tangential_mps, range_rate;

    if (estimator == NULL || result == NULL)
        return false;

    result->range_rate_mps = optional_none();
    result->tangential_mps = optional_none();
    result->speed_mps = optional_none();
    result->valid = false;

    if (!RangeRateEstimator_update(&estimator->range_rate_estimator,
                                   owl_timestamp_ms, range_m, range_valid,
                                   &result->range_rate_mps))
        return false;

    if (!result->range_rate_mps.has_value || !range_valid ||
        !angular_valid || !has_pan_rate_deg_per_sec ||
        !has_tilt_rate_deg_per_sec || range_m <= 0.0)
        return true;

    elevation_rad = elevation_deg * TARGET_SPEED_DEG_TO_RAD;
    pan_rate_rad_per_sec =
        pan_rate_deg_per_sec * TARGET_SPEED_DEG_TO_RAD;
    tilt_rate_rad_per_sec =
        tilt_rate_deg_per_sec * TARGET_SPEED_DEG_TO_RAD;
    v_az = range_m * cos(elevation_rad) * pan_rate_rad_per_sec;
    v_el = range_m * tilt_rate_rad_per_sec;
    tangential_mps = hypot(v_az, v_el);
    range_rate = result->range_rate_mps.value;

    result->tangential_mps = optional_some(tangential_mps);
    result->speed_mps =
        optional_some(sqrt(range_rate * range_rate +
                           tangential_mps * tangential_mps));
    result->valid = true;
    return true;
}

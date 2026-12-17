
#include "target_velocity_estimator.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* Allocate or expand sample buffer */
static bool reserve_samples(
    VelocitySample **samples,
    size_t *capacity,
    size_t required)
{
    if (*capacity >= required)
        return true;

    size_t new_capacity = (*capacity == 0) ? 8 : *capacity;

    while (new_capacity < required)
    {
        if (new_capacity > ((size_t)-1) / 2)
        {
            new_capacity = required;
            break;
        }

        new_capacity *= 2;
    }

    if (new_capacity > ((size_t)-1) / sizeof(VelocitySample))
        return false;

    VelocitySample *new_samples = realloc(
        *samples,
        new_capacity * sizeof(VelocitySample));

    if (new_samples == NULL)
        return false;

    *samples = new_samples;
    *capacity = new_capacity;

    return true;
}

/* Append a sample */
static bool append_sample(
    VelocitySample **samples,
    size_t *count,
    size_t *capacity,
    double time_ms,
    double value)
{
    if (!reserve_samples(samples, capacity, *count + 1))
        return false;

    (*samples)[*count].time_ms = time_ms;
    (*samples)[*count].value = value;
    (*count)++;

    return true;
}

/* Remove samples outside the time window */
static void trim_samples(
    VelocitySample *samples,
    size_t *count,
    double min_time_ms)
{
    size_t removed = 0;

    while (removed < *count &&
           samples[removed].time_ms < min_time_ms)
    {
        removed++;
    }

    if (removed > 0)
    {
        memmove(
            samples,
            samples + removed,
            (*count - removed) * sizeof(VelocitySample));

        *count -= removed;
    }
}

/* Unwrap pan angle */
static double unwrap_pan_deg(
    TargetVelocityEstimator *estimator,
    double pan_deg)
{
    double value = pan_deg;

    if (!estimator->has_last_pan)
    {
        estimator->last_pan_unwrapped_deg = value;
        estimator->has_last_pan = true;
        return value;
    }

    double previous = estimator->last_pan_unwrapped_deg;

    while ((value - previous) >= 180.0)
        value -= 360.0;

    while ((value - previous) < -180.0)
        value += 360.0;

    estimator->last_pan_unwrapped_deg = value;

    return value;
}

/* Calculate least-squares slope in degrees per second */
static bool slope_deg_per_sec(
    const VelocitySample *samples,
    size_t count,
    double *result)
{
    if (count < 2 || result == NULL)
        return false;

    double t0 = samples[0].time_ms;
    double sum_x = 0.0;
    double sum_y = 0.0;

    for (size_t i = 0; i < count; i++)
    {
        double x = (samples[i].time_ms - t0) / 1000.0;

        sum_x += x;
        sum_y += samples[i].value;
    }

    double mean_x = sum_x / (double)count;
    double mean_y = sum_y / (double)count;
    double variance_x = 0.0;
    double covariance = 0.0;

    for (size_t i = 0; i < count; i++)
    {
        double x = (samples[i].time_ms - t0) / 1000.0;
        double y = samples[i].value;
        double dx = x - mean_x;
        double dy = y - mean_y;

        variance_x += dx * dx;
        covariance += dx * dy;
    }

    if (variance_x <= 1e-9)
        return false;

    *result = covariance / variance_x;

    return true;
}

/* Initialize estimator */
bool target_velocity_estimator_init(
    TargetVelocityEstimator *estimator,
    double window_ms,
    size_t min_samples)
{
    if (estimator == NULL)
        return false;

    memset(estimator, 0, sizeof(*estimator));

    estimator->window_ms =
        (isnan(window_ms) || window_ms < 120.0) ? 120.0 : window_ms;

    estimator->min_samples =
        (min_samples < 2) ? 2 : min_samples;

    return true;
}

bool target_velocity_estimator_init_default(
    TargetVelocityEstimator *estimator)
{
    return target_velocity_estimator_init(estimator, 600.0, 3);
}

/* Reset estimator */
void target_velocity_estimator_reset(
    TargetVelocityEstimator *estimator)
{
    if (estimator == NULL)
        return;

    estimator->pan_count = 0;
    estimator->tilt_count = 0;
    estimator->last_pan_unwrapped_deg = 0.0;
    estimator->has_last_pan = false;
}

/* Free estimator resources */
void target_velocity_estimator_destroy(
    TargetVelocityEstimator *estimator)
{
    if (estimator == NULL)
        return;

    free(estimator->pan_samples);
    free(estimator->tilt_samples);

    memset(estimator, 0, sizeof(*estimator));
}

/* Update target velocity estimate */
TargetVelocityEstimate target_velocity_estimator_update(
    TargetVelocityEstimator *estimator,
    double now_ms,
    double absolute_pan_deg,
    double absolute_tilt_deg,
    bool input_valid)
{
    TargetVelocityEstimate output = {0};

    if (estimator == NULL)
    {
        output.error = true;
        return output;
    }

    if (!input_valid)
    {
        target_velocity_estimator_reset(estimator);
        return output;
    }

    double pan_unwrapped_deg =
        unwrap_pan_deg(estimator, absolute_pan_deg);

    if (!append_sample(
            &estimator->pan_samples,
            &estimator->pan_count,
            &estimator->pan_capacity,
            now_ms,
            pan_unwrapped_deg))
    {
        output.error = true;
        return output;
    }

    if (!append_sample(
            &estimator->tilt_samples,
            &estimator->tilt_count,
            &estimator->tilt_capacity,
            now_ms,
            absolute_tilt_deg))
    {
        output.error = true;
        return output;
    }

    double min_time_ms = now_ms - estimator->window_ms;

    trim_samples(
        estimator->pan_samples,
        &estimator->pan_count,
        min_time_ms);

    trim_samples(
        estimator->tilt_samples,
        &estimator->tilt_count,
        min_time_ms);

    if (estimator->pan_count < estimator->min_samples ||
        estimator->tilt_count < estimator->min_samples)
    {
        return output;
    }

    double pan_velocity;
    double tilt_velocity;

    if (!slope_deg_per_sec(
            estimator->pan_samples,
            estimator->pan_count,
            &pan_velocity))
    {
        return output;
    }

    if (!slope_deg_per_sec(
            estimator->tilt_samples,
            estimator->tilt_count,
            &tilt_velocity))
    {
        return output;
    }

    output.pan_deg_per_sec = pan_velocity;
    output.tilt_deg_per_sec = tilt_velocity;
    output.pan_available = true;
    output.tilt_available = true;
    output.valid = true;

    return output;
}


/*
 * File: drive_motion_estimator.c
 *
 * Purpose:
 *     Estimate drive pan and tilt positions using an alpha-beta filter.
 *     Predict motion between telemetry updates and reduce stale velocity.
 *
 * Language:
 *     C (not C++)
 *
 * Dependencies:
 *     Standard C library only.
 *
 * Integration note:
 *     TelemetrySnapshot is defined locally because this implementation
 *     must be contained in one .c file.
 */

#include "drive_motion_estimator.h"

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

/* -------------------------------------------------------------------------
 * Obtain the current time in milliseconds.
 * ------------------------------------------------------------------------- */

static double get_time_ms(void)
{
    struct timespec ts;

    if (timespec_get(&ts, TIME_UTC) != TIME_UTC)
    {
        return 0.0;
    }

    return ((double)ts.tv_sec * 1000.0)
         + ((double)ts.tv_nsec / 1000000.0);
}

/* -------------------------------------------------------------------------
 * Normalize an angle to the range [-180, 180).
 *
 * This matches the Python source's [-180, 180) normalization range.
 * ------------------------------------------------------------------------- */

static double normalize_signed_angle_deg(double angle_deg)
{
    while (angle_deg >= 180.0)
    {
        angle_deg -= 360.0;
    }

    while (angle_deg < -180.0)
    {
        angle_deg += 360.0;
    }

    return angle_deg;
}

/* -------------------------------------------------------------------------
 * Initialize an axis filter.
 * ------------------------------------------------------------------------- */

static void axis_filter_init(AxisFilter *filter, bool wrap)
{
    if (filter == NULL)
    {
        return;
    }

    filter->wrap = wrap;
    filter->initialized = false;

    filter->position = 0.0;
    filter->velocity = 0.0;

    filter->last_filter_ms = 0.0;
    filter->last_measurement_ms = 0.0;
    filter->last_input_updated_ms = 0.0;

    filter->has_last_filter_ms = false;
    filter->has_last_measurement_ms = false;
    filter->has_last_input_updated_ms = false;
}

/* -------------------------------------------------------------------------
 * Reset an axis filter using a new measurement.
 * ------------------------------------------------------------------------- */

static void axis_filter_reset(
    AxisFilter *filter,
    double measurement,
    double now_ms,
    double updated_ms)
{
    if (filter == NULL)
    {
        return;
    }

    filter->initialized = true;
    filter->position = measurement;
    filter->velocity = 0.0;

    filter->last_filter_ms = now_ms;
    filter->last_measurement_ms = now_ms;
    filter->last_input_updated_ms = updated_ms;

    filter->has_last_filter_ms = true;
    filter->has_last_measurement_ms = true;
    filter->has_last_input_updated_ms = true;
}

/* -------------------------------------------------------------------------
 * Clamp a time interval in seconds to the range [0.005, 0.15].
 * ------------------------------------------------------------------------- */

static double clamp_dt(double dt_s)
{
    if (dt_s < 0.005)
    {
        return 0.005;
    }

    if (dt_s > 0.15)
    {
        return 0.15;
    }

    return dt_s;
}

/* -------------------------------------------------------------------------
 * Unwrap an angular measurement to avoid a large jump at the angle boundary.
 * ------------------------------------------------------------------------- */

static double unwrap_measurement(
    const AxisFilter *filter,
    double measurement)
{
    double value = measurement;

    if ((filter == NULL) || !filter->wrap || !filter->initialized)
    {
        return value;
    }

    while ((value - filter->position) >= 180.0)
    {
        value -= 360.0;
    }

    while ((value - filter->position) < -180.0)
    {
        value += 360.0;
    }

    return value;
}

/* -------------------------------------------------------------------------
 * Predict position using the current velocity.
 *
 * velocity_damping reduces the velocity before predicting the next position.
 * ------------------------------------------------------------------------- */

static void axis_filter_predict(
    AxisFilter *filter,
    double now_ms,
    double velocity_damping)
{
    double dt_s;

    if ((filter == NULL) ||
        !filter->initialized ||
        !filter->has_last_filter_ms)
    {
        return;
    }

    dt_s = clamp_dt(
        (now_ms - filter->last_filter_ms) / 1000.0
    );

    if (velocity_damping < 0.0)
    {
        velocity_damping = 0.0;
    }
    else if (velocity_damping > 1.0)
    {
        velocity_damping = 1.0;
    }

    filter->velocity *= velocity_damping;
    filter->position += filter->velocity * dt_s;
    filter->last_filter_ms = now_ms;
}

/* -------------------------------------------------------------------------
 * Return the current estimated position.
 * ------------------------------------------------------------------------- */

static double axis_filter_output(const AxisFilter *filter)
{
    if (filter == NULL)
    {
        return 0.0;
    }

    if (filter->wrap)
    {
        return normalize_signed_angle_deg(filter->position);
    }

    return filter->position;
}

/* -------------------------------------------------------------------------
 * Update an axis filter with a new telemetry measurement.
 * ------------------------------------------------------------------------- */

static double axis_filter_update(
    AxisFilter *filter,
    double measurement,
    double updated_ms,
    double now_ms,
    double hold_prediction_ms,
    double alpha,
    double beta)
{
    double measurement_value;
    double dt_s;
    double innovation;

    if (filter == NULL)
    {
        return 0.0;
    }

    measurement_value = unwrap_measurement(filter, measurement);

    /* Initialize the filter if needed or if the timestamp is invalid. */
    if (!filter->initialized || updated_ms <= 0.0)
    {
        axis_filter_reset(
            filter,
            measurement_value,
            now_ms,
            updated_ms
        );

        return axis_filter_output(filter);
    }

    /* No new telemetry: continue prediction or hold the current position. */
    if (filter->has_last_input_updated_ms &&
        updated_ms == filter->last_input_updated_ms)
    {
        if (filter->has_last_measurement_ms &&
            (now_ms - filter->last_measurement_ms) >
                hold_prediction_ms)
        {
            filter->velocity = 0.0;
            filter->last_filter_ms = now_ms;
            filter->has_last_filter_ms = true;

            return axis_filter_output(filter);
        }

        axis_filter_predict(filter, now_ms, 0.92);

        return axis_filter_output(filter);
    }

    /* Calculate elapsed time before updating the prediction. */
    if (filter->has_last_filter_ms)
    {
        double previous_filter_ms =
            filter->last_filter_ms == 0.0 ? now_ms : filter->last_filter_ms;
        dt_s = clamp_dt(
            (now_ms - previous_filter_ms) / 1000.0
        );
    }
    else
    {
        dt_s = 0.005;
    }

    /* Predict position and damp the existing velocity. */
    axis_filter_predict(filter, now_ms, 0.96);

    /* Difference between the measurement and predicted position. */
    innovation = measurement_value - filter->position;

    /* Alpha corrects the estimated position. */
    filter->position += alpha * innovation;

    /* Beta corrects the estimated velocity. */
    if (dt_s > 0.000001)
    {
        filter->velocity += (beta * innovation) / dt_s;
    }

    filter->last_filter_ms = now_ms;
    filter->last_measurement_ms = now_ms;
    filter->last_input_updated_ms = updated_ms;

    filter->has_last_filter_ms = true;
    filter->has_last_measurement_ms = true;
    filter->has_last_input_updated_ms = true;

    return axis_filter_output(filter);
}

/* -------------------------------------------------------------------------
 * Initialize the drive motion estimator.
 *
 * Default values match the Python constructor:
 *     hold_prediction_ms = 180.0
 *     alpha = 0.60
 *     beta = 0.12
 * ------------------------------------------------------------------------- */

void drive_motion_estimator_init(DriveMotionEstimator *estimator)
{
    if (estimator == NULL)
    {
        return;
    }

    axis_filter_init(&estimator->pan, true);
    axis_filter_init(&estimator->tilt, false);

    estimator->hold_prediction_ms = 180.0;
    estimator->alpha = 0.60;
    estimator->beta = 0.12;
}

/* -------------------------------------------------------------------------
 * Reset both pan and tilt filters.
 * ------------------------------------------------------------------------- */

void drive_motion_estimator_reset(DriveMotionEstimator *estimator)
{
    if (estimator == NULL)
    {
        return;
    }

    axis_filter_init(&estimator->pan, true);
    axis_filter_init(&estimator->tilt, false);
}

/* -------------------------------------------------------------------------
 * Update the estimator from a telemetry snapshot.
 *
 * Parameters:
 *     estimator  - Initialized estimator state.
 *     snapshot   - Input pan, tilt and telemetry update timestamp.
 *     now_ms     - Current time in milliseconds. Pass a negative value
 *                  to obtain the current system time automatically.
 *     pan_out    - Receives the estimated pan angle.
 *     tilt_out   - Receives the estimated tilt angle.
 *
 * Returns:
 *     true on success; false for invalid pointers.
 * ------------------------------------------------------------------------- */

bool drive_motion_estimator_update(
    DriveMotionEstimator *estimator,
    const TelemetrySnapshot *snapshot,
    double now_ms,
    double *pan_out,
    double *tilt_out)
{
    double updated_ms;

    if ((estimator == NULL) ||
        (snapshot == NULL) ||
        (pan_out == NULL) ||
        (tilt_out == NULL))
    {
        return false;
    }

    /* Use the system clock when the caller does not supply a timestamp. */
    if (now_ms < 0.0)
    {
        now_ms = get_time_ms();
    }

    updated_ms = snapshot->updated_ms;

    *pan_out = axis_filter_update(
        &estimator->pan,
        snapshot->pan_deg,
        updated_ms,
        now_ms,
        estimator->hold_prediction_ms,
        estimator->alpha,
        estimator->beta
    );

    *tilt_out = axis_filter_update(
        &estimator->tilt,
        snapshot->tilt_deg,
        updated_ms,
        now_ms,
        estimator->hold_prediction_ms,
        estimator->alpha,
        estimator->beta
    );

    return true;
}

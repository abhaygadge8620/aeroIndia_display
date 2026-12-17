
#include "tracker_motion_estimator.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>

#define TRACKER_MOTION_TEXT_CAPACITY 256U

static double tracker_motion_max(double left, double right)
{
    return right > left ? right : left;
}

static double tracker_motion_min(double left, double right)
{
    return right < left ? right : left;
}

static double tracker_motion_clamp(double value, double lower, double upper)
{
    return tracker_motion_max(lower, tracker_motion_min(upper, value));
}

static double tracker_motion_now_ms(void)
{
    struct timespec now;
    if (timespec_get(&now, TIME_UTC) != TIME_UTC)
        return 0.0;
    return (double)now.tv_sec * 1000.0 +
           (double)now.tv_nsec / 1000000.0;
}

static double tracker_motion_clamp_dt(double dt_s)
{
    return tracker_motion_min(0.15, tracker_motion_max(0.01, dt_s));
}

static bool tracker_motion_valid_measurement(
    const TrackerTelemetrySnapshot *snapshot)
{
    return snapshot->tracker_ret_x > 0 && snapshot->tracker_ret_y > 0;
}

static bool tracker_motion_valid_box(const TrackerTelemetrySnapshot *snapshot)
{
    return snapshot->tracker_bb_w > 0 && snapshot->tracker_bb_h > 0;
}

static void tracker_motion_filter_reset(TrackerMotionAxisFilter *filter,
                                        double position)
{
    filter->initialized = true;
    filter->position = position;
    filter->velocity = 0.0;
}

static void tracker_motion_filter_predict(TrackerMotionAxisFilter *filter,
                                          double dt_s,
                                          double velocity_damping)
{
    if (!filter->initialized)
        return;
    filter->velocity *= tracker_motion_clamp(velocity_damping, 0.0, 1.0);
    filter->position += filter->velocity * dt_s;
}

static void tracker_motion_filter_correct(TrackerMotionAxisFilter *filter,
                                          double measurement,
                                          double dt_s,
                                          double alpha,
                                          double beta)
{
    double innovation;
    if (!filter->initialized)
    {
        tracker_motion_filter_reset(filter, measurement);
        return;
    }
    innovation = measurement - filter->position;
    filter->position += alpha * innovation;
    if (dt_s > 1e-6)
        filter->velocity += (beta * innovation) / dt_s;
}

bool tracker_motion_estimator_init(TrackerMotionEstimator *estimator,
                                   int history_size,
                                   double hold_prediction_ms,
                                   double jump_reinit_factor,
                                   double steady_gate_px,
                                   double move_gate_px,
                                   double size_alpha)
{
    size_t capacity;

    if (estimator == NULL)
        return false;
    memset(estimator, 0, sizeof(*estimator));
    capacity = (size_t)(history_size < 3 ? 3 : history_size);
    if (capacity > (size_t)-1 / sizeof(double))
        return false;
    estimator->history_x = (double *)malloc(capacity * sizeof(double));
    estimator->history_y = (double *)malloc(capacity * sizeof(double));
    if (estimator->history_x == NULL || estimator->history_y == NULL)
    {
        free(estimator->history_x);
        free(estimator->history_y);
        memset(estimator, 0, sizeof(*estimator));
        return false;
    }
    estimator->history_capacity = capacity;
    estimator->hold_prediction_ms = hold_prediction_ms;
    estimator->jump_reinit_factor = jump_reinit_factor;
    estimator->steady_gate_px = steady_gate_px;
    estimator->move_gate_px = move_gate_px;
    estimator->size_alpha = tracker_motion_clamp(size_alpha, 0.0, 1.0);
    return true;
}

bool tracker_motion_estimator_init_default(TrackerMotionEstimator *estimator)
{
    return tracker_motion_estimator_init(estimator, 5, 200.0, 2.5,
                                         18.0, 36.0, 0.22);
}

void tracker_motion_estimator_reset(TrackerMotionEstimator *estimator)
{
    if (estimator == NULL)
        return;
    estimator->x_filter = (TrackerMotionAxisFilter){0};
    estimator->y_filter = (TrackerMotionAxisFilter){0};
    estimator->history_count = 0;
    estimator->has_current_cam_id = false;
    estimator->has_last_filter_ms = false;
    estimator->has_last_measurement_ms = false;
    estimator->has_last_input_updated_ms = false;
    estimator->has_box_w = false;
    estimator->has_box_h = false;
    estimator->box_w = 0.0;
    estimator->box_h = 0.0;
}

void tracker_motion_estimator_destroy(TrackerMotionEstimator *estimator)
{
    if (estimator == NULL)
        return;
    free(estimator->history_x);
    free(estimator->history_y);
    memset(estimator, 0, sizeof(*estimator));
}

static double tracker_motion_jump_limit(
    const TrackerMotionEstimator *estimator,
    const TrackerTelemetrySnapshot *snapshot)
{
    if (tracker_motion_valid_box(snapshot))
    {
        double diagonal = hypot((double)snapshot->tracker_bb_w,
                                (double)snapshot->tracker_bb_h);
        return tracker_motion_max(60.0,
                                  diagonal * estimator->jump_reinit_factor);
    }
    return 100.0;
}

static void tracker_motion_smooth_box(TrackerMotionEstimator *estimator,
                                      const TrackerTelemetrySnapshot *snapshot,
                                      TrackerTelemetrySnapshot *output)
{
    if (!tracker_motion_valid_box(snapshot))
    {
        output->tracker_bb_w = snapshot->tracker_bb_w;
        output->tracker_bb_h = snapshot->tracker_bb_h;
        return;
    }
    if (!estimator->has_box_w || !estimator->has_box_h)
    {
        estimator->box_w = (double)snapshot->tracker_bb_w;
        estimator->box_h = (double)snapshot->tracker_bb_h;
        estimator->has_box_w = true;
        estimator->has_box_h = true;
    }
    else
    {
        double alpha = estimator->size_alpha;
        estimator->box_w = alpha * (double)snapshot->tracker_bb_w +
                           (1.0 - alpha) * estimator->box_w;
        estimator->box_h = alpha * (double)snapshot->tracker_bb_h +
                           (1.0 - alpha) * estimator->box_h;
    }
    output->tracker_bb_w = (int)nearbyint(estimator->box_w);
    output->tracker_bb_h = (int)nearbyint(estimator->box_h);
}

static bool tracker_motion_history_append(TrackerMotionEstimator *estimator,
                                          double x,
                                          double y)
{
    if (estimator->history_count == estimator->history_capacity)
    {
        memmove(estimator->history_x, estimator->history_x + 1,
                (estimator->history_count - 1) * sizeof(double));
        memmove(estimator->history_y, estimator->history_y + 1,
                (estimator->history_count - 1) * sizeof(double));
        --estimator->history_count;
    }
    estimator->history_x[estimator->history_count] = x;
    estimator->history_y[estimator->history_count] = y;
    ++estimator->history_count;
    return true;
}

static double tracker_motion_median(const double *values, size_t count)
{
    double *sorted;
    double result;

    if (count == 0 || count > (size_t)-1 / sizeof(double))
        return 0.0;
    sorted = (double *)malloc(count * sizeof(double));
    if (sorted == NULL)
        return NAN;
    memcpy(sorted, values, count * sizeof(double));
    for (size_t i = 1; i < count; ++i)
    {
        double value = sorted[i];
        size_t j = i;
        while (j > 0 && sorted[j - 1] > value)
        {
            sorted[j] = sorted[j - 1];
            --j;
        }
        sorted[j] = value;
    }
    if ((count & 1U) != 0)
        result = sorted[count / 2];
    else
        result = sorted[count / 2 - 1] / 2.0 + sorted[count / 2] / 2.0;
    free(sorted);
    return result;
}

static double tracker_motion_spread(const TrackerMotionEstimator *estimator)
{
    double min_x, max_x, min_y, max_y;
    if (estimator->history_count < 3)
        return 0.0;
    min_x = max_x = estimator->history_x[0];
    min_y = max_y = estimator->history_y[0];
    for (size_t i = 1; i < estimator->history_count; ++i)
    {
        min_x = tracker_motion_min(min_x, estimator->history_x[i]);
        max_x = tracker_motion_max(max_x, estimator->history_x[i]);
        min_y = tracker_motion_min(min_y, estimator->history_y[i]);
        max_y = tracker_motion_max(max_y, estimator->history_y[i]);
    }
    return hypot(max_x - min_x, max_y - min_y);
}

static bool tracker_motion_reset_from_measurement(
    TrackerMotionEstimator *estimator,
    const TrackerTelemetrySnapshot *snapshot,
    double now_ms,
    TrackerTelemetrySnapshot *output)
{
    estimator->history_count = 0;
    (void)tracker_motion_history_append(estimator,
                                        (double)snapshot->tracker_ret_x,
                                        (double)snapshot->tracker_ret_y);
    tracker_motion_filter_reset(&estimator->x_filter,
                                (double)snapshot->tracker_ret_x);
    tracker_motion_filter_reset(&estimator->y_filter,
                                (double)snapshot->tracker_ret_y);
    estimator->has_last_filter_ms = true;
    estimator->last_filter_ms = now_ms;
    estimator->has_last_measurement_ms = true;
    estimator->last_measurement_ms = now_ms;
    estimator->has_last_input_updated_ms = true;
    estimator->last_input_updated_ms = snapshot->updated_ms;
    *output = *snapshot;
    tracker_motion_smooth_box(estimator, snapshot, output);
    output->updated_ms = now_ms;
    return true;
}

static bool tracker_motion_predict_only(
    TrackerMotionEstimator *estimator,
    const TrackerTelemetrySnapshot *snapshot,
    double now_ms,
    TrackerTelemetrySnapshot *output)
{
    double dt_s;
    if (!estimator->x_filter.initialized ||
        !estimator->y_filter.initialized ||
        !estimator->has_last_filter_ms)
    {
        *output = *snapshot;
        return true;
    }
    if (!estimator->has_last_measurement_ms ||
        (now_ms - estimator->last_measurement_ms) >
            estimator->hold_prediction_ms)
    {
        tracker_motion_estimator_reset(estimator);
        *output = *snapshot;
        return true;
    }

    dt_s = tracker_motion_clamp_dt(
        (now_ms - estimator->last_filter_ms) / 1000.0);
    tracker_motion_filter_predict(&estimator->x_filter, dt_s, 0.80);
    tracker_motion_filter_predict(&estimator->y_filter, dt_s, 0.80);
    estimator->last_filter_ms = now_ms;

    *output = *snapshot;
    output->tracker_ret_x = (int)nearbyint(estimator->x_filter.position);
    output->tracker_ret_y = (int)nearbyint(estimator->y_filter.position);
    if (output->tracker_ret_x < 0)
        output->tracker_ret_x = 0;
    if (output->tracker_ret_y < 0)
        output->tracker_ret_y = 0;
    tracker_motion_smooth_box(estimator, snapshot, output);
    output->updated_ms = now_ms;
    return true;
}

bool tracker_motion_estimator_update(
    TrackerMotionEstimator *estimator,
    const TrackerTelemetrySnapshot *snapshot,
    bool has_now_ms,
    double now_ms,
    TrackerTelemetrySnapshot *output)
{
    double dt_s, innovation_mag, measurement_x, measurement_y;
    double spread, filtered_speed, alpha, beta;

    if (estimator == NULL || snapshot == NULL || output == NULL ||
        estimator->history_x == NULL || estimator->history_y == NULL)
        return false;
    if (!has_now_ms)
        now_ms = tracker_motion_now_ms();

    if (!snapshot->active)
    {
        tracker_motion_estimator_reset(estimator);
        *output = *snapshot;
        return true;
    }

    if (!estimator->has_current_cam_id)
    {
        estimator->current_cam_id = snapshot->track_cam_id;
        estimator->has_current_cam_id = true;
    }
    else if (snapshot->track_cam_id != estimator->current_cam_id)
    {
        tracker_motion_estimator_reset(estimator);
        estimator->current_cam_id = snapshot->track_cam_id;
        estimator->has_current_cam_id = true;
    }

    if (!tracker_motion_valid_measurement(snapshot))
        return tracker_motion_predict_only(estimator, snapshot, now_ms, output);

    if (!estimator->x_filter.initialized || !estimator->y_filter.initialized)
        return tracker_motion_reset_from_measurement(estimator, snapshot,
                                                     now_ms, output);

    if (estimator->has_last_input_updated_ms &&
        snapshot->updated_ms == estimator->last_input_updated_ms)
        return tracker_motion_predict_only(estimator, snapshot, now_ms, output);

    dt_s = estimator->has_last_filter_ms
        ? tracker_motion_clamp_dt((now_ms - estimator->last_filter_ms) / 1000.0)
        : (1.0 / 30.0);
    tracker_motion_filter_predict(&estimator->x_filter, dt_s, 0.86);
    tracker_motion_filter_predict(&estimator->y_filter, dt_s, 0.86);

    innovation_mag = hypot((double)snapshot->tracker_ret_x -
                               estimator->x_filter.position,
                           (double)snapshot->tracker_ret_y -
                               estimator->y_filter.position);
    if (innovation_mag > tracker_motion_jump_limit(estimator, snapshot))
        return tracker_motion_reset_from_measurement(estimator, snapshot,
                                                     now_ms, output);

    if (!tracker_motion_history_append(estimator,
                                       (double)snapshot->tracker_ret_x,
                                       (double)snapshot->tracker_ret_y))
        return false;
    measurement_x = tracker_motion_median(estimator->history_x,
                                          estimator->history_count);
    measurement_y = tracker_motion_median(estimator->history_y,
                                          estimator->history_count);
    if (!isfinite(measurement_x) || !isfinite(measurement_y))
        return false;
    spread = tracker_motion_spread(estimator);
    filtered_speed = hypot(estimator->x_filter.velocity,
                           estimator->y_filter.velocity);

    if (spread >= estimator->move_gate_px ||
        innovation_mag >= estimator->move_gate_px)
    {
        alpha = 0.34;
        beta = 0.055;
    }
    else if (spread >= estimator->steady_gate_px ||
             innovation_mag >= estimator->steady_gate_px ||
             filtered_speed >= 18.0)
    {
        alpha = 0.18;
        beta = 0.02;
    }
    else
    {
        alpha = 0.07;
        beta = 0.004;
    }

    tracker_motion_filter_correct(&estimator->x_filter, measurement_x,
                                  dt_s, alpha, beta);
    tracker_motion_filter_correct(&estimator->y_filter, measurement_y,
                                  dt_s, alpha, beta);
    estimator->has_last_filter_ms = true;
    estimator->last_filter_ms = now_ms;
    estimator->has_last_measurement_ms = true;
    estimator->last_measurement_ms = now_ms;
    estimator->has_last_input_updated_ms = true;
    estimator->last_input_updated_ms = snapshot->updated_ms;

    *output = *snapshot;
    output->tracker_ret_x = (int)nearbyint(estimator->x_filter.position);
    output->tracker_ret_y = (int)nearbyint(estimator->y_filter.position);
    if (output->tracker_ret_x < 0)
        output->tracker_ret_x = 0;
    if (output->tracker_ret_y < 0)
        output->tracker_ret_y = 0;
    tracker_motion_smooth_box(estimator, snapshot, output);
    output->updated_ms = now_ms;
    return true;
}

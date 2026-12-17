#ifndef MAIN_DISPLAY_DRIVE_MOTION_ESTIMATOR_H
#define MAIN_DISPLAY_DRIVE_MOTION_ESTIMATOR_H

#include <stdbool.h>

#include <stddef.h>

#include <time.h>

typedef struct
{
    double pan_deg;
    double tilt_deg;
    double updated_ms;
} TelemetrySnapshot;

typedef struct
{
    bool wrap;
    bool initialized;

    double position;
    double velocity;

    double last_filter_ms;
    double last_measurement_ms;
    double last_input_updated_ms;

    bool has_last_filter_ms;
    bool has_last_measurement_ms;
    bool has_last_input_updated_ms;
} AxisFilter;

typedef struct
{
    AxisFilter pan;
    AxisFilter tilt;

    double hold_prediction_ms;
    double alpha;
    double beta;
} DriveMotionEstimator;

#ifdef __cplusplus
extern "C"
#endif
void drive_motion_estimator_init(DriveMotionEstimator *estimator);

#ifdef __cplusplus
extern "C"
#endif
void drive_motion_estimator_reset(DriveMotionEstimator *estimator);

#ifdef __cplusplus
extern "C"
#endif
bool drive_motion_estimator_update(
    DriveMotionEstimator *estimator,
    const TelemetrySnapshot *snapshot,
    double now_ms,
    double *pan_out,
    double *tilt_out);

#endif

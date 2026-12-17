#ifndef MAIN_DISPLAY_TARGET_VELOCITY_ESTIMATOR_H
#define MAIN_DISPLAY_TARGET_VELOCITY_ESTIMATOR_H

#include <stdbool.h>

#include <stddef.h>

#include <stdlib.h>

#include <string.h>

#include <math.h>

typedef struct
{
    double time_ms;
    double value;
} VelocitySample;

typedef struct
{
    double pan_deg_per_sec;
    double tilt_deg_per_sec;
    bool pan_available;
    bool tilt_available;
    bool valid;
    bool error;
} TargetVelocityEstimate;

typedef struct
{
    double window_ms;
    size_t min_samples;

    VelocitySample *pan_samples;
    size_t pan_count;
    size_t pan_capacity;

    VelocitySample *tilt_samples;
    size_t tilt_count;
    size_t tilt_capacity;

    double last_pan_unwrapped_deg;
    bool has_last_pan;
} TargetVelocityEstimator;

#ifdef __cplusplus
extern "C"
#endif
bool target_velocity_estimator_init(
    TargetVelocityEstimator *estimator,
    double window_ms,
    size_t min_samples);

#ifdef __cplusplus
extern "C"
#endif
bool target_velocity_estimator_init_default(
    TargetVelocityEstimator *estimator);

#ifdef __cplusplus
extern "C"
#endif
void target_velocity_estimator_reset(
    TargetVelocityEstimator *estimator);

#ifdef __cplusplus
extern "C"
#endif
void target_velocity_estimator_destroy(
    TargetVelocityEstimator *estimator);

#ifdef __cplusplus
extern "C"
#endif
TargetVelocityEstimate target_velocity_estimator_update(
    TargetVelocityEstimator *estimator,
    double now_ms,
    double absolute_pan_deg,
    double absolute_tilt_deg,
    bool input_valid);

#endif

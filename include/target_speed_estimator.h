#ifndef MAIN_DISPLAY_TARGET_SPEED_ESTIMATOR_H
#define MAIN_DISPLAY_TARGET_SPEED_ESTIMATOR_H

#include <stdbool.h>

#include <stddef.h>

#include <stdint.h>

#include <stdlib.h>

#include <math.h>

#include <limits.h>

#define TARGET_SPEED_DEG_TO_RAD 0.017453292519943295769236907684886

typedef struct
{
    int64_t camera_timestamp_us;
    int64_t camera_to_owl_min_offset_us;
    bool camera_timestamp_parse_valid;
    bool camera_timestamp_range_valid;
    bool camera_timestamp_clock_valid;
    bool timestamp_sequence_valid;
} TargetSpeedTrackerSnapshot;

typedef struct
{
    int64_t timestamp_us;
    bool trusted;
} LrfSampleTimestamp;

typedef struct
{
    bool has_value;
    double value;
} TargetSpeedOptionalDouble;

typedef struct
{
    double timestamp_ms;
    double range_m;
} RangeRateSample;

typedef struct
{
    double window_ms;
    size_t min_samples;
    RangeRateSample *samples;
    size_t count;
    size_t capacity;
} RangeRateEstimator;

typedef struct
{
    TargetSpeedOptionalDouble range_rate_mps;
    TargetSpeedOptionalDouble tangential_mps;
    TargetSpeedOptionalDouble speed_mps;
    bool valid;
} TargetSpeedEstimate;

typedef struct
{
    RangeRateEstimator range_rate_estimator;
} TargetSpeedEstimator;

#ifdef __cplusplus
extern "C"
#endif
LrfSampleTimestamp select_lrf_sample_timestamp_us(
    const TargetSpeedTrackerSnapshot *tracker_snapshot);

#ifdef __cplusplus
extern "C"
#endif
double select_target_elevation_deg(double gimbal_tilt_deg,
                                   bool has_tracker_tilt_offset_deg,
                                   double tracker_tilt_offset_deg,
                                   bool tracker_offset_valid);

#ifdef __cplusplus
extern "C"
#endif
bool RangeRateEstimator_init(RangeRateEstimator *estimator,
                             double window_ms,
                             int min_samples);

#ifdef __cplusplus
extern "C"
#endif
bool RangeRateEstimator_init_default(RangeRateEstimator *estimator);

#ifdef __cplusplus
extern "C"
#endif
void RangeRateEstimator_reset(RangeRateEstimator *estimator);

#ifdef __cplusplus
extern "C"
#endif
void RangeRateEstimator_destroy(RangeRateEstimator *estimator);

#ifdef __cplusplus
extern "C"
#endif
bool RangeRateEstimator_update(RangeRateEstimator *estimator,
                               double owl_timestamp_ms,
                               double range_m,
                               bool valid,
                               TargetSpeedOptionalDouble *range_rate_mps);

#ifdef __cplusplus
extern "C"
#endif
bool TargetSpeedEstimator_init(TargetSpeedEstimator *estimator,
                               double range_window_ms,
                               int range_min_samples);

#ifdef __cplusplus
extern "C"
#endif
bool TargetSpeedEstimator_init_default(TargetSpeedEstimator *estimator);

#ifdef __cplusplus
extern "C"
#endif
void TargetSpeedEstimator_reset(TargetSpeedEstimator *estimator);

#ifdef __cplusplus
extern "C"
#endif
void TargetSpeedEstimator_destroy(TargetSpeedEstimator *estimator);

#ifdef __cplusplus
extern "C"
#endif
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
    TargetSpeedEstimate *result);

#endif

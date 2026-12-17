#ifndef MAIN_DISPLAY_FENCE_MONITOR_H
#define MAIN_DISPLAY_FENCE_MONITOR_H

#include <stdbool.h>

#include <math.h>

#include <stddef.h>

#include <string.h>

#define FENCE_RADIAL_SPEED_DEADBAND_MPS 0.5

typedef enum
{
    FENCE_OUTSIDE = 0,
    FENCE_APPROACH_MONITOR,
    FENCE_PROJECTED_INCURSION,
    FENCE_INSIDE_WARNING_VOLUME,
    FENCE_INNER_EXCLUSION,
    FENCE_EXITING,
    FENCE_PASSED_CPA,
    FENCE_INVALID_SPEED,
    FENCE_OUTSIDE_VERTICAL_ENVELOPE
} FenceState;

typedef enum
{
    FENCE_APPROACHING = 0,
    FENCE_RECEDING,
    FENCE_STABLE
} ClosingState;

typedef struct
{
    double min_slant_range_m;
    double max_slant_range_m;
    double max_cpa_distance_m;
    double max_approach_speed_mps;
    double max_recede_speed_mps;
    double min_altitude_m;
    double max_altitude_m;
    double min_elevation_deg;
    double max_elevation_deg;
} FenceLimits;

typedef struct
{
    double outer_entry_m;
    double outer_exit_m;
    double cpa_entry_m;
    double cpa_exit_m;
    double inner_entry_m;
    double inner_exit_m;
    double altitude_max_entry_m;
    double altitude_max_exit_m;
} FenceThresholds;

typedef struct
{
    double speed_mps;
    double battery_s;
    double launch_delay_s;
} InterceptorParams;

typedef struct
{
    bool present;
    double value;
} FenceOptionalDouble;

typedef struct
{
    bool feasible;
    FenceOptionalDouble time_to_intercept_s;
    FenceOptionalDouble intercept_range_m;
} InterceptionSolution;

typedef struct
{
    double horizontal_range_m;
    double slant_range_m;
    double altitude_above_sensor_m;
    double elevation_deg;
    double radial_speed_mps;
    double cpa_distance_m;
    double time_to_cpa_s;
    ClosingState closing_state;
    InterceptionSolution interception;
} FenceMetrics;

typedef struct
{
    FenceMetrics metrics;
    FenceState raw_state;
    FenceState state;
    int priority;
    const char *indication;
    bool is_confirmed;
    bool in_interception_zone;
} FenceResult;

typedef struct
{
    FenceLimits limits;
    FenceThresholds thresholds;
    InterceptorParams interceptor;
    double persist_ms;
    bool was_inside;
    FenceState confirmed_state;
    bool pending_state_present;
    FenceState pending_state;
    double pending_since_ms;
    bool confirmed_interception;
    bool pending_interception_present;
    bool pending_interception;
    double pending_interception_since_ms;
} FenceMonitor;

typedef struct
{
    double x;
    double y;
    double z;
} FenceVector3;

#ifdef __cplusplus
extern "C"
#endif
FenceLimits fence_limits_default(void);

#ifdef __cplusplus
extern "C"
#endif
FenceThresholds fence_thresholds_default(void);

#ifdef __cplusplus
extern "C"
#endif
InterceptorParams interceptor_params_default(void);

#ifdef __cplusplus
extern "C"
#endif
const char *fence_state_name(FenceState state);

#ifdef __cplusplus
extern "C"
#endif
const char *fence_closing_state_name(ClosingState state);

#ifdef __cplusplus
extern "C"
#endif
int fence_state_priority(FenceState state);

#ifdef __cplusplus
extern "C"
#endif
const char *fence_state_indication(FenceState state);

#ifdef __cplusplus
extern "C"
#endif
FenceVector3 fence_spherical_to_cartesian(
    double range_m,
    double azimuth_deg,
    double elevation_deg);

#ifdef __cplusplus
extern "C"
#endif
FenceVector3 fence_velocity_to_cartesian(
    double range_m,
    double azimuth_deg,
    double elevation_deg,
    double range_rate_mps,
    double azimuth_rate_deg_s,
    double elevation_rate_deg_s);

#ifdef __cplusplus
extern "C"
#endif
FenceOptionalDouble fence_solve_intercept_time_s(
    double x,
    double y,
    double z,
    double vx,
    double vy,
    double vz,
    double interceptor_speed_mps);

#ifdef __cplusplus
extern "C"
#endif
InterceptionSolution fence_assess_interception(
    double x,
    double y,
    double z,
    double vx,
    double vy,
    double vz,
    InterceptorParams interceptor);

#ifdef __cplusplus
extern "C"
#endif
FenceMetrics fence_compute_metrics(
    double range_m,
    double azimuth_deg,
    double elevation_deg,
    double range_rate_mps,
    double azimuth_rate_deg_s,
    double elevation_rate_deg_s,
    FenceVector3 ownship_velocity_mps,
    InterceptorParams interceptor);

#ifdef __cplusplus
extern "C"
#endif
void fence_monitor_reset(FenceMonitor *monitor);

#ifdef __cplusplus
extern "C"
#endif
FenceMonitor fence_monitor_init(
    const FenceLimits *limits,
    const FenceThresholds *thresholds,
    const InterceptorParams *interceptor,
    double persist_ms);

#ifdef __cplusplus
extern "C"
#endif
FenceMonitor fence_monitor_init_default(void);

#ifdef __cplusplus
extern "C"
#endif
FenceResult fence_monitor_update(
    FenceMonitor *monitor,
    double range_m,
    double azimuth_deg,
    double elevation_deg,
    double range_rate_mps,
    double azimuth_rate_deg_s,
    double elevation_rate_deg_s,
    FenceVector3 ownship_velocity_mps,
    double now_ms,
    bool valid);

#endif

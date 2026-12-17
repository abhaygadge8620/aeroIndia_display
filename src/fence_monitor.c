
#include "fence_monitor.h"
#include <stdbool.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

#define FENCE_RADIAL_SPEED_DEADBAND_MPS 0.5

FenceLimits fence_limits_default(void)
{
    FenceLimits limits = {
        500.0, 6000.0, 3500.0, 400.0, 320.0,
        10.0, 3500.0, 0.0, 70.0
    };
    return limits;
}

FenceThresholds fence_thresholds_default(void)
{
    FenceThresholds thresholds = {
        6000.0, 6200.0, 3500.0, 3700.0,
        500.0, 600.0, 3500.0, 3600.0
    };
    return thresholds;
}

InterceptorParams interceptor_params_default(void)
{
    InterceptorParams interceptor = {600.0, 15.0, 0.0};
    return interceptor;
}

const char *fence_state_name(FenceState state)
{
    switch (state)
    {
    case FENCE_OUTSIDE:
        return "OUTSIDE";
    case FENCE_APPROACH_MONITOR:
        return "APPROACH_MONITOR";
    case FENCE_PROJECTED_INCURSION:
        return "PROJECTED_INCURSION";
    case FENCE_INSIDE_WARNING_VOLUME:
        return "INSIDE_WARNING_VOLUME";
    case FENCE_INNER_EXCLUSION:
        return "INNER_EXCLUSION";
    case FENCE_EXITING:
        return "EXITING";
    case FENCE_PASSED_CPA:
        return "PASSED_CPA";
    case FENCE_INVALID_SPEED:
        return "INVALID_SPEED";
    case FENCE_OUTSIDE_VERTICAL_ENVELOPE:
        return "OUTSIDE_VERTICAL_ENVELOPE";
    }
    return "OUTSIDE";
}

const char *fence_closing_state_name(ClosingState state)
{
    switch (state)
    {
    case FENCE_APPROACHING:
        return "APPROACHING";
    case FENCE_RECEDING:
        return "RECEDING";
    case FENCE_STABLE:
        return "STABLE";
    }
    return "STABLE";
}

int fence_state_priority(FenceState state)
{
    switch (state)
    {
    case FENCE_APPROACH_MONITOR:
    case FENCE_PASSED_CPA:
    case FENCE_EXITING:
        return state == FENCE_EXITING ? 2 : 1;
    case FENCE_PROJECTED_INCURSION:
        return 2;
    case FENCE_INSIDE_WARNING_VOLUME:
    case FENCE_INVALID_SPEED:
        return 3;
    case FENCE_INNER_EXCLUSION:
        return 4;
    case FENCE_OUTSIDE:
    case FENCE_OUTSIDE_VERTICAL_ENVELOPE:
    default:
        return 0;
    }
}

const char *fence_state_indication(FenceState state)
{
    switch (state)
    {
    case FENCE_APPROACH_MONITOR:
    case FENCE_EXITING:
        return "Advisory";
    case FENCE_PROJECTED_INCURSION:
        return "Caution";
    case FENCE_INSIDE_WARNING_VOLUME:
    case FENCE_INVALID_SPEED:
        return "Warning";
    case FENCE_INNER_EXCLUSION:
        return "Critical proximity";
    case FENCE_PASSED_CPA:
        return "Clear after persistence period";
    case FENCE_OUTSIDE:
    case FENCE_OUTSIDE_VERTICAL_ENVELOPE:
    default:
        return "No alert";
    }
}

FenceVector3 fence_spherical_to_cartesian(
    double range_m,
    double azimuth_deg,
    double elevation_deg)
{
    const double radians_per_degree = acos(-1.0) / 180.0;
    const double azimuth = azimuth_deg * radians_per_degree;
    const double elevation = elevation_deg * radians_per_degree;
    const double horizontal = range_m * cos(elevation);
    FenceVector3 result = {
        horizontal * sin(azimuth),
        horizontal * cos(azimuth),
        range_m * sin(elevation)
    };
    return result;
}

FenceVector3 fence_velocity_to_cartesian(
    double range_m,
    double azimuth_deg,
    double elevation_deg,
    double range_rate_mps,
    double azimuth_rate_deg_s,
    double elevation_rate_deg_s)
{
    const double radians_per_degree = acos(-1.0) / 180.0;
    const double azimuth = azimuth_deg * radians_per_degree;
    const double elevation = elevation_deg * radians_per_degree;
    const double azimuth_rate = azimuth_rate_deg_s * radians_per_degree;
    const double elevation_rate = elevation_rate_deg_s * radians_per_degree;
    const double sin_azimuth = sin(azimuth);
    const double cos_azimuth = cos(azimuth);
    const double sin_elevation = sin(elevation);
    const double cos_elevation = cos(elevation);
    const double horizontal_rate =
        range_rate_mps * cos_elevation -
        range_m * sin_elevation * elevation_rate;
    FenceVector3 result = {
        horizontal_rate * sin_azimuth +
            range_m * cos_elevation * cos_azimuth * azimuth_rate,
        horizontal_rate * cos_azimuth -
            range_m * cos_elevation * sin_azimuth * azimuth_rate,
        range_rate_mps * sin_elevation +
            range_m * cos_elevation * elevation_rate
    };
    return result;
}

FenceOptionalDouble fence_solve_intercept_time_s(
    double x,
    double y,
    double z,
    double vx,
    double vy,
    double vz,
    double interceptor_speed_mps)
{
    const double a = (vx * vx + vy * vy + vz * vz) -
                     interceptor_speed_mps * interceptor_speed_mps;
    const double b = 2.0 * (x * vx + y * vy + z * vz);
    const double c = x * x + y * y + z * z;
    FenceOptionalDouble result = {false, 0.0};

    if (fabs(a) < 1e-9)
    {
        double time_s;
        if (fabs(b) < 1e-9)
            return result;
        time_s = -c / b;
        if (time_s > 0.0)
        {
            result.present = true;
            result.value = time_s;
        }
        return result;
    }

    {
        const double discriminant = b * b - 4.0 * a * c;
        double time_1;
        double time_2;
        bool valid_1;
        bool valid_2;
        if (discriminant < 0.0)
            return result;
        time_1 = (-b - sqrt(discriminant)) / (2.0 * a);
        time_2 = (-b + sqrt(discriminant)) / (2.0 * a);
        valid_1 = time_1 > 1e-6;
        valid_2 = time_2 > 1e-6;
        if (!valid_1 && !valid_2)
            return result;
        result.present = true;
        if (valid_1 && valid_2)
            result.value = fmin(time_1, time_2);
        else
            result.value = valid_1 ? time_1 : time_2;
    }
    return result;
}

InterceptionSolution fence_assess_interception(
    double x,
    double y,
    double z,
    double vx,
    double vy,
    double vz,
    InterceptorParams interceptor)
{
    const double usable_battery_s =
        fmax(0.0, interceptor.battery_s - interceptor.launch_delay_s);
    FenceOptionalDouble time = fence_solve_intercept_time_s(
        x, y, z, vx, vy, vz, interceptor.speed_mps);
    InterceptionSolution solution = {false, time, {false, 0.0}};

    if (!time.present || time.value <= 0.0 ||
        time.value > usable_battery_s)
        return solution;
    solution.feasible = true;
    solution.intercept_range_m.present = true;
    solution.intercept_range_m.value = interceptor.speed_mps * time.value;
    return solution;
}

FenceMetrics fence_compute_metrics(
    double range_m,
    double azimuth_deg,
    double elevation_deg,
    double range_rate_mps,
    double azimuth_rate_deg_s,
    double elevation_rate_deg_s,
    FenceVector3 ownship_velocity_mps,
    InterceptorParams interceptor)
{
    const double radians_per_degree = acos(-1.0) / 180.0;
    const double elevation_rad = elevation_deg * radians_per_degree;
    const double horizontal_range_m = range_m * cos(elevation_rad);
    const double altitude_m = range_m * sin(elevation_rad);
    FenceVector3 position = fence_spherical_to_cartesian(
        range_m, azimuth_deg, elevation_deg);
    FenceVector3 velocity = fence_velocity_to_cartesian(
        range_m, azimuth_deg, elevation_deg, range_rate_mps,
        azimuth_rate_deg_s, elevation_rate_deg_s);
    double speed_sq;
    double time_to_cpa_s;
    double cpa_distance_m;
    double radial_speed_mps = range_rate_mps;
    ClosingState closing_state;
    FenceMetrics metrics;

    velocity.x -= ownship_velocity_mps.x;
    velocity.y -= ownship_velocity_mps.y;
    velocity.z -= ownship_velocity_mps.z;
    speed_sq = velocity.x * velocity.x +
               velocity.y * velocity.y +
               velocity.z * velocity.z;

    if (range_m <= 0.0 || speed_sq <= 0.0)
    {
        time_to_cpa_s = 0.0;
        cpa_distance_m = range_m;
    }
    else
    {
        const double dot_rv = position.x * velocity.x +
                              position.y * velocity.y +
                              position.z * velocity.z;
        const double t_forward = fmax(-dot_rv / speed_sq, 0.0);
        const double cpa_x = position.x + velocity.x * t_forward;
        const double cpa_y = position.y + velocity.y * t_forward;
        const double cpa_z = position.z + velocity.z * t_forward;
        time_to_cpa_s = -dot_rv / speed_sq;
        cpa_distance_m = sqrt(cpa_x * cpa_x +
                              cpa_y * cpa_y +
                              cpa_z * cpa_z);
    }

    if (radial_speed_mps < -FENCE_RADIAL_SPEED_DEADBAND_MPS)
        closing_state = FENCE_APPROACHING;
    else if (radial_speed_mps > FENCE_RADIAL_SPEED_DEADBAND_MPS)
        closing_state = FENCE_RECEDING;
    else
        closing_state = FENCE_STABLE;

    metrics.horizontal_range_m = horizontal_range_m;
    metrics.slant_range_m = range_m;
    metrics.altitude_above_sensor_m = altitude_m;
    metrics.elevation_deg = elevation_deg;
    metrics.radial_speed_mps = radial_speed_mps;
    metrics.cpa_distance_m = cpa_distance_m;
    metrics.time_to_cpa_s = time_to_cpa_s;
    metrics.closing_state = closing_state;
    metrics.interception = fence_assess_interception(
        position.x, position.y, position.z,
        velocity.x, velocity.y, velocity.z, interceptor);
    return metrics;
}

static FenceState classify_raw(const FenceMonitor *monitor,
                               const FenceMetrics *metrics)
{
    const FenceLimits *limits = &monitor->limits;
    const FenceThresholds *thresholds = &monitor->thresholds;
    const bool approaching = metrics->closing_state == FENCE_APPROACHING;
    const bool receding = metrics->closing_state == FENCE_RECEDING;
    const double closing_speed = -metrics->radial_speed_mps;
    const double receding_speed = metrics->radial_speed_mps;
    const bool currently_inner =
        monitor->was_inside &&
        monitor->confirmed_state == FENCE_INNER_EXCLUSION;
    const double inner_bound =
        currently_inner ? thresholds->inner_exit_m : thresholds->inner_entry_m;
    const bool currently_outer_ok =
        monitor->confirmed_state != FENCE_OUTSIDE &&
        monitor->confirmed_state != FENCE_APPROACH_MONITOR;
    const double outer_bound =
        currently_outer_ok ? thresholds->outer_exit_m : thresholds->outer_entry_m;
    const bool currently_cpa_ok =
        monitor->confirmed_state != FENCE_OUTSIDE &&
        monitor->confirmed_state != FENCE_APPROACH_MONITOR;
    const double cpa_bound =
        currently_cpa_ok ? thresholds->cpa_exit_m : thresholds->cpa_entry_m;
    const bool currently_alt_ok =
        monitor->confirmed_state != FENCE_OUTSIDE_VERTICAL_ENVELOPE;
    const double altitude_bound =
        currently_alt_ok ? thresholds->altitude_max_exit_m
                         : thresholds->altitude_max_entry_m;
    bool vertical_valid =
        limits->min_altitude_m <= metrics->altitude_above_sensor_m &&
        metrics->altitude_above_sensor_m <= limits->max_altitude_m &&
        limits->min_elevation_deg <= metrics->elevation_deg &&
        metrics->elevation_deg <= limits->max_elevation_deg;
    bool in_outer;
    bool cpa_valid;

    vertical_valid = vertical_valid &&
                     metrics->altitude_above_sensor_m <= altitude_bound;
    if (approaching && closing_speed > limits->max_approach_speed_mps)
        return FENCE_INVALID_SPEED;
    if (receding && receding_speed > limits->max_recede_speed_mps)
        return FENCE_INVALID_SPEED;
    if (!vertical_valid)
        return FENCE_OUTSIDE_VERTICAL_ENVELOPE;
    if (metrics->slant_range_m < inner_bound)
        return FENCE_INNER_EXCLUSION;
    if (metrics->time_to_cpa_s < 0.0 && receding)
        return FENCE_PASSED_CPA;

    in_outer = metrics->slant_range_m <= outer_bound;
    cpa_valid = metrics->cpa_distance_m <= cpa_bound &&
                metrics->time_to_cpa_s >= 0.0;
    if (in_outer && cpa_valid)
        return FENCE_INSIDE_WARNING_VOLUME;
    if (monitor->was_inside && receding)
        return FENCE_EXITING;
    if (!in_outer && approaching && cpa_valid)
        return FENCE_APPROACH_MONITOR;
    if (in_outer && approaching && !cpa_valid)
        return FENCE_PROJECTED_INCURSION;
    return FENCE_OUTSIDE;
}

void fence_monitor_reset(FenceMonitor *monitor)
{
    if (monitor == NULL)
        return;
    monitor->was_inside = false;
    monitor->confirmed_state = FENCE_OUTSIDE;
    monitor->pending_state_present = false;
    monitor->pending_since_ms = 0.0;
    monitor->confirmed_interception = false;
    monitor->pending_interception_present = false;
    monitor->pending_interception = false;
    monitor->pending_interception_since_ms = 0.0;
}

FenceMonitor fence_monitor_init(
    const FenceLimits *limits,
    const FenceThresholds *thresholds,
    const InterceptorParams *interceptor,
    double persist_ms)
{
    FenceMonitor monitor;
    memset(&monitor, 0, sizeof(monitor));
    monitor.limits = limits == NULL ? fence_limits_default() : *limits;
    monitor.thresholds =
        thresholds == NULL ? fence_thresholds_default() : *thresholds;
    monitor.interceptor =
        interceptor == NULL ? interceptor_params_default() : *interceptor;
    monitor.persist_ms = fmax(0.0, persist_ms);
    fence_monitor_reset(&monitor);
    return monitor;
}

FenceMonitor fence_monitor_init_default(void)
{
    return fence_monitor_init(NULL, NULL, NULL, 1500.0);
}

static FenceMetrics empty_metrics(void)
{
    FenceMetrics metrics;
    metrics.horizontal_range_m = 0.0;
    metrics.slant_range_m = 0.0;
    metrics.altitude_above_sensor_m = 0.0;
    metrics.elevation_deg = 0.0;
    metrics.radial_speed_mps = 0.0;
    metrics.cpa_distance_m = 0.0;
    metrics.time_to_cpa_s = 0.0;
    metrics.closing_state = FENCE_STABLE;
    metrics.interception.feasible = false;
    metrics.interception.time_to_intercept_s.present = false;
    metrics.interception.time_to_intercept_s.value = 0.0;
    metrics.interception.intercept_range_m.present = false;
    metrics.interception.intercept_range_m.value = 0.0;
    return metrics;
}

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
    bool valid)
{
    FenceResult result;
    FenceState raw_state;
    bool raw_interception;
    if (monitor == NULL)
    {
        memset(&result, 0, sizeof(result));
        result.raw_state = FENCE_OUTSIDE;
        result.state = FENCE_OUTSIDE;
        result.indication = fence_state_indication(FENCE_OUTSIDE);
        result.is_confirmed = true;
        return result;
    }

    if (!valid || range_m <= 0.0)
    {
        fence_monitor_reset(monitor);
        result.metrics = empty_metrics();
        result.raw_state = FENCE_OUTSIDE;
        result.state = FENCE_OUTSIDE;
        result.priority = fence_state_priority(FENCE_OUTSIDE);
        result.indication = fence_state_indication(FENCE_OUTSIDE);
        result.is_confirmed = true;
        result.in_interception_zone = false;
        return result;
    }

    result.metrics = fence_compute_metrics(
        range_m, azimuth_deg, elevation_deg, range_rate_mps,
        azimuth_rate_deg_s, elevation_rate_deg_s,
        ownship_velocity_mps, monitor->interceptor);
    raw_state = classify_raw(monitor, &result.metrics);
    result.raw_state = raw_state;

    if (raw_state == monitor->confirmed_state)
    {
        monitor->pending_state_present = false;
        monitor->pending_since_ms = 0.0;
    }
    else
    {
        if (!monitor->pending_state_present ||
            raw_state != monitor->pending_state)
        {
            monitor->pending_state_present = true;
            monitor->pending_state = raw_state;
            monitor->pending_since_ms = now_ms;
        }
        if (now_ms - monitor->pending_since_ms >= monitor->persist_ms)
        {
            monitor->confirmed_state = raw_state;
            monitor->pending_state_present = false;
            monitor->pending_since_ms = 0.0;
        }
    }

    if (monitor->confirmed_state == FENCE_INSIDE_WARNING_VOLUME ||
        monitor->confirmed_state == FENCE_INNER_EXCLUSION)
        monitor->was_inside = true;
    else if (monitor->confirmed_state == FENCE_OUTSIDE ||
             monitor->confirmed_state == FENCE_PASSED_CPA)
        monitor->was_inside = false;

    raw_interception = result.metrics.interception.feasible;
    if (raw_interception == monitor->confirmed_interception)
    {
        monitor->pending_interception_present = false;
        monitor->pending_interception_since_ms = 0.0;
    }
    else
    {
        if (!monitor->pending_interception_present ||
            raw_interception != monitor->pending_interception)
        {
            monitor->pending_interception_present = true;
            monitor->pending_interception = raw_interception;
            monitor->pending_interception_since_ms = now_ms;
        }
        if (now_ms - monitor->pending_interception_since_ms >= monitor->persist_ms)
        {
            monitor->confirmed_interception = raw_interception;
            monitor->pending_interception_present = false;
            monitor->pending_interception_since_ms = 0.0;
        }
    }

    result.state = monitor->confirmed_state;
    result.priority = fence_state_priority(monitor->confirmed_state);
    result.indication = fence_state_indication(monitor->confirmed_state);
    result.is_confirmed = !monitor->pending_state_present;
    result.in_interception_zone = monitor->confirmed_interception;
    return result;
}

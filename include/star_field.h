#ifndef MAIN_DISPLAY_STAR_FIELD_H
#define MAIN_DISPLAY_STAR_FIELD_H

#if !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#if !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <math.h>

#include <stdbool.h>

#include <stddef.h>

#include <stdint.h>

#include <stdio.h>

#include <stdlib.h>

#include <string.h>

#include <time.h>

#define SF_PI 3.14159265358979323846264338327950288

#define SF_DEG (SF_PI / 180.0)

#define SF_RAD (180.0 / SF_PI)

#define SF_STAR_COUNT 38U

#define SF_PLANET_COUNT 8U

#define SF_LINE_COUNT 32U

typedef struct
{
    double update_period_s;
    double pan_zero_deg;
    double tilt_zero_deg;
    double yaw_bias_deg;
    double pitch_bias_deg;
    double default_alt_m;
    bool use_refraction;
    double pressure_hpa;
    double temperature_c;
    double font_scale;
    int font_thickness;
    int pan_dir;
    int tilt_dir;
    double camera_roll_deg;
    bool image_flip_x;
    bool image_flip_y;
    double star_max_mag;
    double line_max_mag;
    bool draw_labels;
} StarFieldConfig;

typedef struct
{
    bool has_lat;
    double lat;
    bool has_lon;
    double lon;
    bool has_alt_m;
    double alt_m;
    bool has_course_deg;
    double course_deg;
} StarFieldGps;

typedef struct
{
    double fx;
    double fy;
    double cx;
    double cy;
} StarFieldIntrinsics;

typedef struct
{
    double k1;
    double k2;
    double p1;
    double p2;
    double k3;
} StarFieldDistortion;

typedef struct
{
    unsigned char *data;
    int width;
    int height;
    size_t stride;
    int channels;
} StarFieldFrame;

typedef struct
{
    int visible_planets;
    int visible_stars;
    int visible_lines;
    char status[24];
} StarFieldOverlayResult;

typedef struct
{
    bool available;
    double pan_target_deg;
    double tilt_target_deg;
    double az_deg;
    double alt_deg;
} StarFieldMoonTargets;

typedef struct
{
    bool available;
    double err_pan_deg;
    double err_tilt_deg;
    double az_deg;
    double alt_deg;
} StarFieldMoonError;

typedef struct
{
    const char *name;
    double ra_deg;
    double dec_deg;
    double magnitude;
} StarFieldStar;

typedef struct
{
    const char *id;
    const char *name;
    int bgr[3];
    int radius_px;
} StarFieldPlanetSpec;

typedef struct
{
    double x;
    double y;
    double z;
} StarFieldVector;

typedef struct
{
    const char *a;
    const char *b;
} StarFieldLine;

typedef struct
{
    const char *name;
    StarFieldVector vector;
    double az_deg;
    double alt_deg;
    double magnitude;
    int radius_px;
    int bgr[3];
    bool planet;
} StarFieldBody;

typedef struct
{
    int x;
    int y;
    bool inside;
    double theta_x_deg;
    double theta_y_deg;
    const char *reason;
} StarFieldProjection;

#ifdef __cplusplus
extern "C"
#endif
void StarField_set_config(const StarFieldConfig *config);

#ifdef __cplusplus
extern "C"
#endif
bool StarField_set_config_value(const char *name, double value);

#ifdef __cplusplus
extern "C"
#endif
void StarField_set_astropy_config(bool has_iers_auto_max_age_days,
                                  double iers_auto_max_age_days);

#ifdef __cplusplus
extern "C"
#endif
StarFieldOverlayResult StarField_overlay_sky(
    StarFieldFrame *frame, const StarFieldGps *gps,
    double pan_deg, double tilt_deg, double fov_h_deg, double fov_v_deg,
    const double *heading_true_deg, const double *pitch_true_deg,
    const double *roll_deg, const StarFieldIntrinsics *intrinsics,
    const StarFieldDistortion *distortion, bool debug,
    double mount_yaw_deg, double mount_pitch_deg);

#ifdef __cplusplus
extern "C"
#endif
StarFieldFrame *StarField_overlay_moon(
    StarFieldFrame *frame, const StarFieldGps *gps,
    double pan_deg, double tilt_deg, double fov_h_deg, double fov_v_deg,
    const double *heading_true_deg, const double *pitch_true_deg,
    const double *roll_deg, const StarFieldIntrinsics *intrinsics,
    const StarFieldDistortion *distortion, bool debug,
    double mount_yaw_deg, double mount_pitch_deg);

#ifdef __cplusplus
extern "C"
#endif
StarFieldMoonTargets StarField_get_moon_targets(const StarFieldGps *gps);

#ifdef __cplusplus
extern "C"
#endif
StarFieldMoonError StarField_get_moon_error(
    const StarFieldGps *gps, double pan_deg, double tilt_deg,
    const double *heading_true_deg, const double *roll_deg,
    const StarFieldIntrinsics *intrinsics,
    const StarFieldDistortion *distortion, double fov_h_deg,
    double fov_v_deg, double mount_yaw_deg, double mount_pitch_deg);

#endif

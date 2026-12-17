/*
 * Native C11 conversion of modules/star_field.py.
 *
 * This single-file API uses an interleaved 8-bit BGR frame and does not
 * require project headers, OpenCV, NumPy, or Astropy. Solar-system ephemerides
 * and antialiased rasterization are implemented directly in C.
 */

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "star_field.h"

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

static StarFieldConfig sf_config = {
    1.0, 0.0, 0.0, 0.0, 0.0, 0.0, false, 1013.0, 15.0,
    0.45, 1, 1, 1, 0.0, false, false, 3.2, 3.2, true
};

static const StarFieldPlanetSpec sf_planets[SF_PLANET_COUNT] = {
    {"moon", "Moon", {255, 255, 255}, 5},
    {"mercury", "Mercury", {155, 185, 255}, 3},
    {"venus", "Venus", {140, 220, 255}, 4},
    {"mars", "Mars", {90, 120, 255}, 4},
    {"jupiter", "Jupiter", {175, 210, 255}, 4},
    {"saturn", "Saturn", {120, 210, 240}, 4},
    {"uranus", "Uranus", {220, 255, 180}, 3},
    {"neptune", "Neptune", {255, 180, 120}, 3}
};

static const StarFieldStar sf_stars[SF_STAR_COUNT] = {
    {"Betelgeuse", 88.79293875, 7.40705556, 0.42},
    {"Rigel", 78.63446708, -8.20163889, 0.13},
    {"Bellatrix", 81.28276375, 6.34972222, 1.64},
    {"Saiph", 86.93912042, -9.66961111, 2.07},
    {"Alnitak", 85.18969792, -1.94258333, 1.74},
    {"Alnilam", 84.05338750, -1.20191667, 1.69},
    {"Mintaka", 83.00166667, -0.29908333, 2.25},
    {"Sirius", 101.28715417, -16.71611111, -1.46},
    {"Procyon", 114.82549792, 5.22497222, 0.38},
    {"Aldebaran", 68.98016250, 16.50833333, 0.85},
    {"Elnath", 81.57297083, 28.60758333, 1.65},
    {"Capella", 79.172328, 45.997999, 0.08},
    {"Pollux", 116.32874958, 28.02619444, 1.14},
    {"Castor", 113.65000000, 31.88833333, 1.58},
    {"Regulus", 152.09304583, 11.96719444, 1.35},
    {"Spica", 201.29824583, -11.16133333, 0.98},
    {"Gienah", 183.95179583, -17.54191667, 2.59},
    {"Kraz", 188.59680000, -23.39730556, 2.65},
    {"Algorab", 187.46606250, -16.51533333, 2.94},
    {"Minkar", 182.53137500, -22.61972222, 3.02},
    {"Arcturus", 213.91530000, 19.18241667, -0.05},
    {"Antares", 247.35191250, -26.43200000, 1.06},
    {"Shaula", 263.40216667, -37.10383333, 1.62},
    {"Sargas", 264.32970833, -42.99777778, 1.86},
    {"Vega", 279.23473333, 38.78369444, 0.03},
    {"Altair", 297.69585417, 8.88108333, 0.77},
    {"Deneb", 310.35797917, 45.28033333, 1.25},
    {"Schedar", 10.12683333, 56.53733333, 2.24},
    {"Caph", 2.29452500, 59.14977778, 2.28},
    {"Gamma Cas", 14.17720000, 60.71675000, 2.15},
    {"Ruchbah", 21.45395000, 60.23527778, 2.68},
    {"Dubhe", 165.93196250, 61.75102778, 1.79},
    {"Merak", 165.46040833, 56.38241667, 2.37},
    {"Phecda", 178.45769583, 53.69475000, 2.43},
    {"Megrez", 183.85650000, 57.03261111, 3.31},
    {"Alioth", 193.50728750, 55.95983333, 1.76},
    {"Mizar", 200.98142917, 54.92536111, 2.23},
    {"Alkaid", 206.88515708, 49.31330556, 1.85}
};

static const StarFieldLine sf_lines[SF_LINE_COUNT] = {
    {"Betelgeuse", "Bellatrix"}, {"Bellatrix", "Mintaka"},
    {"Mintaka", "Alnilam"}, {"Alnilam", "Alnitak"},
    {"Alnitak", "Saiph"}, {"Saiph", "Rigel"},
    {"Rigel", "Mintaka"}, {"Betelgeuse", "Alnilam"},
    {"Betelgeuse", "Saiph"}, {"Aldebaran", "Elnath"},
    {"Aldebaran", "Capella"}, {"Castor", "Pollux"},
    {"Regulus", "Pollux"}, {"Spica", "Arcturus"},
    {"Gienah", "Algorab"}, {"Algorab", "Kraz"},
    {"Kraz", "Minkar"}, {"Minkar", "Gienah"},
    {"Spica", "Gienah"}, {"Antares", "Shaula"},
    {"Antares", "Sargas"}, {"Vega", "Deneb"},
    {"Deneb", "Altair"}, {"Schedar", "Caph"},
    {"Schedar", "Gamma Cas"}, {"Gamma Cas", "Ruchbah"},
    {"Dubhe", "Merak"}, {"Merak", "Phecda"},
    {"Phecda", "Megrez"}, {"Megrez", "Alioth"},
    {"Alioth", "Mizar"}, {"Mizar", "Alkaid"}
};

static StarFieldBody sf_cached_bodies[SF_STAR_COUNT + SF_PLANET_COUNT];
static size_t sf_cached_body_count;
static bool sf_cache_valid;
static double sf_last_compute_t;
static double sf_cache_lat;
static double sf_cache_lon;
static double sf_cache_alt;
static double sf_last_moon_az;
static double sf_last_moon_alt;
static bool sf_has_moon_position;
static double sf_last_heading_deg;
static double sf_iers_auto_max_age_days = 30.0;

static double sf_wrap360(double degrees)
{
    double wrapped = fmod(degrees, 360.0);
    return wrapped < 0.0 ? wrapped + 360.0 : wrapped;
}

static double sf_wrap180(double degrees)
{
    return fmod(fmod(degrees + 180.0, 360.0) + 360.0, 360.0) - 180.0;
}

static double sf_round_even(double value)
{
    double base = floor(value);
    double fraction = value - base;
    if (fraction < 0.5)
        return base;
    if (fraction > 0.5)
        return base + 1.0;
    return fmod(base, 2.0) == 0.0 ? base : base + 1.0;
}

static double sf_unix_time(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_REALTIME, &now) != 0)
        return (double)time(NULL);
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

static double sf_julian_date(double unix_time)
{
    return unix_time / 86400.0 + 2440587.5;
}

static double sf_greenwich_sidereal(double jd)
{
    double t = (jd - 2451545.0) / 36525.0;
    return sf_wrap360(280.46061837 + 360.98564736629 *
        (jd - 2451545.0) + 0.000387933 * t * t -
        t * t * t / 38710000.0);
}

static void sf_vector_to_altaz(StarFieldVector vector, double lat_deg,
                               double lon_deg, double jd,
                               double *azimuth_deg, double *altitude_deg)
{
    double gmst = sf_greenwich_sidereal(jd);
    double ra = atan2(vector.y, vector.x);
    double dec = atan2(vector.z, hypot(vector.x, vector.y));
    double hour_angle = sf_wrap180(gmst + lon_deg - ra * SF_RAD) * SF_DEG;
    double lat = lat_deg * SF_DEG;
    double sin_alt = sin(dec) * sin(lat) +
                     cos(dec) * cos(lat) * cos(hour_angle);
    double altitude = asin(fmax(-1.0, fmin(1.0, sin_alt)));
    double azimuth = atan2(-sin(hour_angle) * cos(dec),
        sin(dec) * cos(lat) - cos(dec) * sin(lat) * cos(hour_angle));
    double alt_deg = altitude * SF_RAD;
    if (sf_config.use_refraction && alt_deg > -1.0)
    {
        double correction = 1.02 /
            tan((alt_deg + 10.3 / (alt_deg + 5.11)) * SF_DEG) / 60.0;
        correction *= (sf_config.pressure_hpa / 1010.0) *
            (283.0 / (273.0 + sf_config.temperature_c));
        alt_deg += correction;
    }
    *azimuth_deg = sf_wrap360(azimuth * SF_RAD);
    *altitude_deg = alt_deg;
}

static StarFieldVector sf_precess_j2000_to_date(StarFieldVector vector,
                                                double jd)
{
    double t = (jd - 2451545.0) / 36525.0;
    double t2 = t * t;
    double zeta = ((2306.2181 + 1.39656 * t -
                    0.000139 * t * t) * t +
                   (0.30188 - 0.000344 * t) * t2 +
                   0.017998 * t2 * t) / 3600.0 * SF_DEG;
    double z = ((2306.2181 + 1.39656 * t -
                 0.000139 * t * t) * t +
                (1.09468 + 0.000066 * t) * t2 +
                0.018203 * t2 * t) / 3600.0 * SF_DEG;
    double theta = ((2004.3109 - 0.85330 * t -
                     0.000217 * t * t) * t -
                    (0.42665 + 0.000217 * t) * t2 -
                    0.041833 * t2 * t) / 3600.0 * SF_DEG;
    double ra = atan2(vector.y, vector.x);
    double dec = atan2(vector.z, hypot(vector.x, vector.y));
    double a = cos(dec) * sin(ra + zeta);
    double b = cos(theta) * cos(dec) * cos(ra + zeta) -
               sin(theta) * sin(dec);
    double c = sin(theta) * cos(dec) * cos(ra + zeta) +
               cos(theta) * sin(dec);
    double new_ra = atan2(a, b) + z;
    double new_dec = asin(fmax(-1.0, fmin(1.0, c)));
    return (StarFieldVector){cos(new_dec) * cos(new_ra),
                             cos(new_dec) * sin(new_ra),
                             sin(new_dec)};
}

static StarFieldVector sf_radec_vector(double ra_deg, double dec_deg)
{
    double ra = ra_deg * SF_DEG;
    double dec = dec_deg * SF_DEG;
    StarFieldVector v = {
        cos(dec) * cos(ra), cos(dec) * sin(ra), sin(dec)
    };
    return v;
}

static double sf_solve_kepler(double mean_anomaly_deg, double eccentricity)
{
    double mean = mean_anomaly_deg * SF_DEG;
    double eccentric = mean + eccentricity * sin(mean) *
                       (1.0 + eccentricity * cos(mean));
    int iteration;
    for (iteration = 0; iteration < 12; ++iteration)
    {
        double delta = (eccentric - eccentricity * sin(eccentric) - mean) /
                       (1.0 - eccentricity * cos(eccentric));
        eccentric -= delta;
        if (fabs(delta) < 1e-12)
            break;
    }
    return eccentric;
}

static StarFieldVector sf_planet_heliocentric_ecliptic(double jd,
                                                       size_t index)
{
    static const double elements[8][6] = {
        {0.38709927, 0.20563593, 7.00497902, 252.25032350, 77.45779628, 48.33076593},
        {0.72333566, 0.00677672, 3.39467605, 181.97909950, 131.60246718, 76.67984255},
        {1.00000261, 0.01671123, -0.00001531, 100.46457166, 102.93768193, 0.0},
        {1.52371034, 0.09339410, 1.84969142, -4.55343205, -23.94362959, 49.55953891},
        {5.20288700, 0.04838624, 1.30439695, 34.39644051, 14.72847983, 100.47390909},
        {9.53667594, 0.05386179, 2.48599187, 49.95424423, 92.59887831, 113.66242448},
        {19.18916464, 0.04725744, 0.77263783, 313.23810451, 170.95427630, 74.01692503},
        {30.06992276, 0.00859048, 1.77004347, -55.12002969, 44.96476227, 131.78422574}
    };
    double d = jd - 2451545.0;
    double a = elements[index][0];
    double e = elements[index][1];
    double inc = elements[index][2] * SF_DEG;
    double mean_longitude = elements[index][3] +
                            (360.0 / (365.256363004 *
                             pow(a, 1.5))) * d;
    double arg_perihelion = elements[index][4] - elements[index][5];
    double mean_anomaly = sf_wrap360(mean_longitude -
                                     elements[index][4]);
    double eccentric_anomaly = sf_solve_kepler(mean_anomaly, e);
    double x_orbit = a * (cos(eccentric_anomaly) - e);
    double y_orbit = a * sqrt(1.0 - e * e) * sin(eccentric_anomaly);
    double omega = elements[index][5] * SF_DEG;
    double argument = arg_perihelion * SF_DEG;
    double x_helio = (cos(omega) * cos(argument) -
                      sin(omega) * sin(argument) * cos(inc)) * x_orbit +
                     (-cos(omega) * sin(argument) -
                      sin(omega) * cos(argument) * cos(inc)) * y_orbit;
    double y_helio = (sin(omega) * cos(argument) +
                      cos(omega) * sin(argument) * cos(inc)) * x_orbit +
                     (-sin(omega) * sin(argument) +
                      cos(omega) * cos(argument) * cos(inc)) * y_orbit;
    double z_helio = sin(argument) * sin(inc) * x_orbit +
                     cos(argument) * sin(inc) * y_orbit;
    return (StarFieldVector){x_helio, y_helio, z_helio};
}

static StarFieldVector sf_ecliptic_to_equatorial(StarFieldVector vector)
{
    double obliquity = 23.439291111 * SF_DEG;
    return (StarFieldVector){
        vector.x,
        vector.y * cos(obliquity) - vector.z * sin(obliquity),
        vector.y * sin(obliquity) + vector.z * cos(obliquity)
    };
}

static StarFieldVector sf_planet_geocentric(double jd, size_t index)
{
    StarFieldVector target = sf_planet_heliocentric_ecliptic(jd, index);
    StarFieldVector earth = sf_planet_heliocentric_ecliptic(jd, 2U);
    return sf_ecliptic_to_equatorial((StarFieldVector){
        target.x - earth.x, target.y - earth.y, target.z - earth.z
    });
}

static StarFieldVector sf_topocentric(StarFieldVector direction, double lat,
                                      double lon, double altitude_m,
                                      double jd, bool moon)
{
    const double semimajor_m = 6378137.0;
    const double flattening = 1.0 / 298.257223563;
    const double eccentricity_squared =
        flattening * (2.0 - flattening);
    const double au_m = 149597870700.0;
    double latitude = lat * SF_DEG;
    double longitude = lon * SF_DEG;
    double sin_latitude = sin(latitude);
    double n = semimajor_m /
        sqrt(1.0 - eccentricity_squared * sin_latitude * sin_latitude);
    double observer_x = (n + altitude_m) * cos(latitude) * cos(longitude);
    double observer_y = (n + altitude_m) * cos(latitude) * sin(longitude);
    double observer_z =
        (n * (1.0 - eccentricity_squared) + altitude_m) * sin_latitude;
    double meters_per_unit = moon ? 1000.0 : au_m;
    double sidereal = sf_greenwich_sidereal(jd) * SF_DEG;
    double inertial_x = cos(sidereal) * observer_x -
                        sin(sidereal) * observer_y;
    double inertial_y = sin(sidereal) * observer_x +
                        cos(sidereal) * observer_y;
    return (StarFieldVector){
        direction.x - inertial_x / meters_per_unit,
        direction.y - inertial_y / meters_per_unit,
        direction.z - observer_z / meters_per_unit
    };
}

static StarFieldVector sf_moon_geocentric(double jd)
{
    double d = jd - 2451543.5;
    double lp = sf_wrap360(218.3164477 + 13.17639648 * d) * SF_DEG;
    double d_mean = sf_wrap360(297.8501921 + 12.19074912 * d) * SF_DEG;
    double sun_m = sf_wrap360(357.5291092 + 0.98560028 * d) * SF_DEG;
    double moon_m = sf_wrap360(134.9633964 + 13.06499295 * d) * SF_DEG;
    double f = sf_wrap360(93.2720950 + 13.22935024 * d) * SF_DEG;
    double longitude = lp +
        (6.289 * sin(moon_m) +
         1.274 * sin(2.0 * d_mean - moon_m) +
         0.658 * sin(2.0 * d_mean) +
         0.214 * sin(2.0 * moon_m) -
         0.186 * sin(sun_m) -
         0.114 * sin(2.0 * f) +
         0.059 * sin(2.0 * d_mean - 2.0 * moon_m) +
         0.057 * sin(2.0 * d_mean - sun_m - moon_m) +
         0.053 * sin(2.0 * d_mean + moon_m) +
         0.046 * sin(2.0 * d_mean - sun_m) +
         0.041 * sin(moon_m - sun_m) -
         0.035 * sin(d_mean) -
         0.031 * sin(moon_m + sun_m) -
         0.015 * sin(2.0 * f - 2.0 * d_mean) +
         0.011 * sin(moon_m - 4.0 * d_mean)) * SF_DEG;
    double latitude =
        (5.128 * sin(f) +
         0.280 * sin(moon_m + f) +
         0.277 * sin(moon_m - f) +
         0.173 * sin(2.0 * d_mean - f) +
         0.055 * sin(2.0 * d_mean + f - moon_m) +
         0.046 * sin(2.0 * d_mean - f - moon_m) +
         0.033 * sin(2.0 * d_mean + f) +
         0.017 * sin(2.0 * moon_m + f)) * SF_DEG;
    double distance_km = 385000.56 -
        20905.0 * cos(moon_m) -
        3699.0 * cos(2.0 * d_mean - moon_m) -
        2956.0 * cos(2.0 * d_mean) -
        570.0 * cos(2.0 * moon_m) +
        246.0 * cos(2.0 * moon_m - 2.0 * d_mean) -
        205.0 * cos(sun_m - 2.0 * d_mean) -
        171.0 * cos(moon_m + 2.0 * d_mean);
    double x = distance_km * cos(latitude) * cos(longitude);
    double y = distance_km * cos(latitude) * sin(longitude);
    double z = distance_km * sin(latitude);
    return sf_ecliptic_to_equatorial((StarFieldVector){x, y, z});
}

void StarField_set_config(const StarFieldConfig *config)
{
    if (config != NULL)
        sf_config = *config;
}

bool StarField_set_config_value(const char *name, double value)
{
    if (name == NULL)
        return false;
#define SF_SET_FLOAT(field, text) \
    if (strcmp(name, (text)) == 0) { sf_config.field = value; return true; }
#define SF_SET_BOOL(field, text) \
    if (strcmp(name, (text)) == 0) { sf_config.field = value != 0.0; return true; }
#define SF_SET_INT(field, text) \
    if (strcmp(name, (text)) == 0) { sf_config.field = (int)value; return true; }
    SF_SET_FLOAT(update_period_s, "update_period_s")
    SF_SET_FLOAT(pan_zero_deg, "pan_zero_deg")
    SF_SET_FLOAT(tilt_zero_deg, "tilt_zero_deg")
    SF_SET_FLOAT(yaw_bias_deg, "yaw_bias_deg")
    SF_SET_FLOAT(pitch_bias_deg, "pitch_bias_deg")
    SF_SET_FLOAT(default_alt_m, "default_alt_m")
    SF_SET_BOOL(use_refraction, "use_refraction")
    SF_SET_FLOAT(pressure_hpa, "pressure_hPa")
    SF_SET_FLOAT(temperature_c, "temperature_C")
    SF_SET_FLOAT(font_scale, "font_scale")
    SF_SET_INT(font_thickness, "font_thickness")
    SF_SET_INT(pan_dir, "pan_dir")
    SF_SET_INT(tilt_dir, "tilt_dir")
    SF_SET_FLOAT(camera_roll_deg, "camera_roll_deg")
    SF_SET_BOOL(image_flip_x, "image_flip_x")
    SF_SET_BOOL(image_flip_y, "image_flip_y")
    SF_SET_FLOAT(star_max_mag, "star_max_mag")
    SF_SET_FLOAT(line_max_mag, "line_max_mag")
    SF_SET_BOOL(draw_labels, "draw_labels")
#undef SF_SET_FLOAT
#undef SF_SET_BOOL
#undef SF_SET_INT
    return false;
}

void StarField_set_astropy_config(bool has_iers_auto_max_age_days,
                                  double iers_auto_max_age_days)
{
    sf_iers_auto_max_age_days = has_iers_auto_max_age_days
        ? iers_auto_max_age_days : 30.0;
}

static void sf_refresh_sky(double lat, double lon, double alt_m)
{
    double now = sf_unix_time();
    double jd;
    double rounded_lat = sf_round_even(lat * 100000.0) / 100000.0;
    double rounded_lon = sf_round_even(lon * 100000.0) / 100000.0;
    double rounded_alt = sf_round_even(alt_m);
    size_t count = 0U;
    size_t i;
    (void)sf_iers_auto_max_age_days;
    if (sf_cache_valid && rounded_lat == sf_cache_lat &&
        rounded_lon == sf_cache_lon && rounded_alt == sf_cache_alt &&
        now - sf_last_compute_t < sf_config.update_period_s)
        return;
    jd = sf_julian_date(now);
    for (i = 0U; i < SF_STAR_COUNT; ++i)
    {
        StarFieldBody *body = &sf_cached_bodies[count++];
        body->name = sf_stars[i].name;
        body->vector = sf_precess_j2000_to_date(
            sf_radec_vector(sf_stars[i].ra_deg, sf_stars[i].dec_deg), jd);
        sf_vector_to_altaz(body->vector, lat, lon, jd, &body->az_deg,
                           &body->alt_deg);
        body->magnitude = sf_stars[i].magnitude;
        body->planet = false;
    }
    for (i = 0U; i < SF_PLANET_COUNT; ++i)
    {
        StarFieldBody *body = &sf_cached_bodies[count++];
        body->name = sf_planets[i].name;
        body->vector = i == 0U ? sf_moon_geocentric(jd) :
            sf_precess_j2000_to_date(sf_planet_geocentric(
                jd, i <= 2U ? i - 1U : i), jd);
        body->vector = sf_topocentric(body->vector, lat, lon, alt_m, jd,
                                      i == 0U);
        sf_vector_to_altaz(body->vector, lat, lon, jd, &body->az_deg,
                           &body->alt_deg);
        body->magnitude = 0.0;
        body->radius_px = sf_planets[i].radius_px;
        memcpy(body->bgr, sf_planets[i].bgr, sizeof(body->bgr));
        body->planet = true;
        if (i == 0U)
        {
            sf_last_moon_az = body->az_deg;
            sf_last_moon_alt = body->alt_deg;
            sf_has_moon_position = true;
        }
    }
    sf_cached_body_count = count;
    sf_last_compute_t = now;
    sf_cache_lat = rounded_lat;
    sf_cache_lon = rounded_lon;
    sf_cache_alt = rounded_alt;
    sf_cache_valid = true;
}

static bool sf_prepare_sky(const StarFieldGps *gps)
{
    if (gps == NULL || !gps->has_lat || !gps->has_lon)
        return false;
    sf_refresh_sky(gps->lat, gps->lon,
                   gps->has_alt_m ? gps->alt_m : sf_config.default_alt_m);
    return sf_cache_valid;
}

static double sf_heading(const StarFieldGps *gps)
{
    if (gps != NULL && gps->has_course_deg)
        sf_last_heading_deg = sf_wrap360(gps->course_deg);
    return sf_last_heading_deg;
}

static StarFieldVector sf_azalt_vector(double azimuth_deg, double altitude_deg)
{
    double az = azimuth_deg * SF_DEG;
    double alt = altitude_deg * SF_DEG;
    double c = cos(alt);
    return (StarFieldVector){c * sin(az), c * cos(az), sin(alt)};
}

static double sf_dot(StarFieldVector a, StarFieldVector b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static StarFieldVector sf_scale(StarFieldVector vector, double scale)
{
    return (StarFieldVector){vector.x * scale, vector.y * scale,
                             vector.z * scale};
}

static StarFieldVector sf_sub(StarFieldVector a, StarFieldVector b)
{
    return (StarFieldVector){a.x - b.x, a.y - b.y, a.z - b.z};
}

static StarFieldVector sf_add(StarFieldVector a, StarFieldVector b)
{
    return (StarFieldVector){a.x + b.x, a.y + b.y, a.z + b.z};
}

static StarFieldVector sf_cross(StarFieldVector a, StarFieldVector b)
{
    return (StarFieldVector){a.y * b.z - a.z * b.y,
                             a.z * b.x - a.x * b.z,
                             a.x * b.y - a.y * b.x};
}

static double sf_norm(StarFieldVector vector)
{
    return sqrt(sf_dot(vector, vector));
}

static void sf_camera_basis(double azimuth_deg, double altitude_deg,
                            double roll_deg, StarFieldVector *e1,
                            StarFieldVector *e2, StarFieldVector *e3)
{
    StarFieldVector up = {0.0, 0.0, 1.0};
    StarFieldVector right = {1.0, 0.0, 0.0};
    double norm;
    double psi;
    double c;
    double s;
    *e3 = sf_azalt_vector(azimuth_deg, altitude_deg);
    *e2 = sf_sub(up, sf_scale(*e3, sf_dot(up, *e3)));
    norm = sf_norm(*e2);
    if (norm < 1e-9)
    {
        *e2 = sf_sub(right, sf_scale(*e3, sf_dot(right, *e3)));
        norm = sf_norm(*e2);
    }
    *e2 = sf_scale(*e2, 1.0 / norm);
    *e1 = sf_cross(*e2, *e3);
    *e1 = sf_scale(*e1, 1.0 / sf_norm(*e1));
    psi = roll_deg * SF_DEG;
    c = cos(psi);
    s = -sin(psi);
    {
        StarFieldVector first = sf_add(sf_scale(*e1, c),
                                       sf_scale(*e2, s));
        StarFieldVector second = sf_add(sf_scale(*e1, -s),
                                        sf_scale(*e2, c));
        *e1 = first;
        *e2 = second;
    }
}

static void sf_camera_solution(const StarFieldGps *gps, double pan_deg,
                              double tilt_deg, const double *heading_true,
                              const double *pitch_true, const double *roll,
                              double mount_yaw_deg, double mount_pitch_deg,
                              double *heading, double *camera_az,
                              double *camera_alt, StarFieldVector *e1,
                              StarFieldVector *e2, StarFieldVector *e3)
{
    double pan_offset;
    double alt_offset;
    *heading = heading_true == NULL ? sf_heading(gps) : *heading_true;
    pan_offset = sf_config.pan_dir * (pan_deg - sf_config.pan_zero_deg);
    alt_offset = -sf_config.tilt_dir *
                 (tilt_deg - sf_config.tilt_zero_deg);
    *camera_az = sf_wrap360(*heading + mount_yaw_deg +
                            sf_config.yaw_bias_deg + pan_offset);
    *camera_alt = sf_config.pitch_bias_deg + alt_offset + mount_pitch_deg +
                  (pitch_true == NULL ? 0.0 : *pitch_true);
    sf_camera_basis(*camera_az, *camera_alt,
                    roll == NULL ? sf_config.camera_roll_deg : *roll,
                    e1, e2, e3);
}

static StarFieldProjection sf_project_target(
    StarFieldVector world, StarFieldVector e1, StarFieldVector e2,
    StarFieldVector e3, int width, int height, double fov_h, double fov_v,
    const StarFieldIntrinsics *intrinsics,
    const StarFieldDistortion *distortion)
{
    StarFieldProjection result = {0, 0, false, 0.0, 0.0, "behind_cam"};
    double vx = sf_dot(world, e1);
    double vy = sf_dot(world, e2);
    double vz = sf_dot(world, e3);
    double fx;
    double fy;
    double cx;
    double cy;
    double xn;
    double yn;
    double xd;
    double yd;
    double max_theta_x;
    double max_theta_y;
    if (vz <= 1e-6)
        return result;
    result.theta_x_deg = atan2(vx, vz) * SF_RAD;
    result.theta_y_deg = atan2(vy, vz) * SF_RAD;
    if (intrinsics != NULL)
    {
        if (!isfinite(intrinsics->fx) || !isfinite(intrinsics->fy) ||
            !isfinite(intrinsics->cx) || !isfinite(intrinsics->cy) ||
            intrinsics->fx <= 0.0 || intrinsics->fy <= 0.0)
        {
            result.reason = "bad_intrinsics";
            result.theta_x_deg = 0.0;
            result.theta_y_deg = 0.0;
            return result;
        }
        fx = intrinsics->fx;
        fy = intrinsics->fy;
        cx = intrinsics->cx;
        cy = intrinsics->cy;
    }
    else
    {
        if (fov_h == 0.0 || fov_v == 0.0)
        {
            result.reason = "outside_fov";
            return result;
        }
        fx = (width * 0.5) / tan(fov_h * SF_DEG * 0.5);
        fy = (height * 0.5) / tan(fov_v * SF_DEG * 0.5);
        cx = width / 2;
        cy = height / 2;
        max_theta_x = fov_h * 0.5;
        max_theta_y = fov_v * 0.5;
        if (fabs(result.theta_x_deg) > max_theta_x ||
            fabs(result.theta_y_deg) > max_theta_y)
        {
            result.reason = "outside_fov";
            return result;
        }
    }
    xn = vx / vz;
    yn = vy / vz;
    xd = xn;
    yd = yn;
    if (distortion != NULL)
    {
        double r2 = xn * xn + yn * yn;
        double r4 = r2 * r2;
        double r6 = r4 * r2;
        double radial = 1.0 + distortion->k1 * r2 +
                        distortion->k2 * r4 + distortion->k3 * r6;
        xd = xn * radial + 2.0 * distortion->p1 * xn * yn +
             distortion->p2 * (r2 + 2.0 * xn * xn);
        yd = yn * radial + distortion->p1 * (r2 + 2.0 * yn * yn) +
             2.0 * distortion->p2 * xn * yn;
    }
    {
        double pixel_x = cx + fx * xd;
        double pixel_y = cy - fy * yd;
        if (!isfinite(pixel_x) || !isfinite(pixel_y) ||
            pixel_x < (double)INT32_MIN || pixel_x > (double)INT32_MAX ||
            pixel_y < (double)INT32_MIN || pixel_y > (double)INT32_MAX)
        {
            result.reason = "outside_fov";
            return result;
        }
        result.x = (int)sf_round_even(pixel_x);
        result.y = (int)sf_round_even(pixel_y);
    }
    if (intrinsics == NULL)
    {
        result.inside = true;
        result.reason = "";
        return result;
    }
    if (result.x < -2 * width || result.x > 3 * width ||
        result.y < -2 * height || result.y > 3 * height)
    {
        result.reason = "outside_fov";
        return result;
    }
    result.inside = true;
    result.reason = "";
    return result;
}

static void sf_set_pixel(StarFieldFrame *frame, int x, int y,
                         const int color[3])
{
    unsigned char *pixel;
    int channel;
    if (x < 0 || y < 0 || x >= frame->width || y >= frame->height)
        return;
    pixel = frame->data + (size_t)y * frame->stride +
            (size_t)x * (size_t)frame->channels;
    for (channel = 0; channel < 3 && channel < frame->channels; ++channel)
        pixel[channel] = (unsigned char)(color[channel] < 0 ? 0 :
            (color[channel] > 255 ? 255 : color[channel]));
}

static void sf_draw_line(StarFieldFrame *frame, int x0, int y0, int x1,
                         int y1, const int color[3], int thickness)
{
    int dx = abs(x1 - x0);
    int sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0);
    int sy = y0 < y1 ? 1 : -1;
    int error = dx + dy;
    int radius = thickness > 1 ? thickness / 2 : 0;
    for (;;)
    {
        int ox;
        int oy;
        for (oy = -radius; oy <= radius; ++oy)
            for (ox = -radius; ox <= radius; ++ox)
                sf_set_pixel(frame, x0 + ox, y0 + oy, color);
        if (x0 == x1 && y0 == y1)
            break;
        {
            int twice = 2 * error;
            if (twice >= dy)
            {
                error += dy;
                x0 += sx;
            }
            if (twice <= dx)
            {
                error += dx;
                y0 += sy;
            }
        }
    }
}

static void sf_draw_circle(StarFieldFrame *frame, int cx, int cy,
                           int radius, const int color[3], bool filled,
                           int thickness)
{
    int y;
    int outer = radius + (filled ? 0 : (thickness > 0 ? thickness - 1 : 0));
    int inner = filled ? -1 : radius - (thickness > 0 ? thickness : 1);
    int outer_sq = outer * outer;
    int inner_sq = inner * inner;
    for (y = -outer; y <= outer; ++y)
    {
        int x;
        for (x = -outer; x <= outer; ++x)
        {
            int d2 = x * x + y * y;
            if (d2 <= outer_sq && (filled || d2 >= inner_sq))
                sf_set_pixel(frame, cx + x, cy + y, color);
        }
    }
}

static const unsigned char *sf_glyph(char c)
{
    static const unsigned char font[37][5] = {
        {0x3e,0x51,0x49,0x45,0x3e}, {0x00,0x42,0x7f,0x40,0x00},
        {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4b,0x31},
        {0x18,0x14,0x12,0x7f,0x10}, {0x27,0x45,0x45,0x45,0x39},
        {0x3c,0x4a,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03},
        {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1e},
        {0x7e,0x11,0x11,0x11,0x7e}, {0x7f,0x49,0x49,0x49,0x36},
        {0x3e,0x41,0x41,0x41,0x22}, {0x7f,0x41,0x41,0x22,0x1c},
        {0x7f,0x49,0x49,0x49,0x41}, {0x7f,0x09,0x09,0x09,0x01},
        {0x3e,0x41,0x49,0x49,0x7a}, {0x7f,0x08,0x08,0x08,0x7f},
        {0x00,0x41,0x7f,0x41,0x00}, {0x20,0x40,0x41,0x3f,0x01},
        {0x7f,0x08,0x14,0x22,0x41}, {0x7f,0x40,0x40,0x40,0x40},
        {0x7f,0x02,0x0c,0x02,0x7f}, {0x7f,0x04,0x08,0x10,0x7f},
        {0x3e,0x41,0x41,0x41,0x3e}, {0x7f,0x09,0x09,0x09,0x06},
        {0x3e,0x41,0x51,0x21,0x5e}, {0x7f,0x09,0x19,0x29,0x46},
        {0x46,0x49,0x49,0x49,0x31}, {0x01,0x01,0x7f,0x01,0x01},
        {0x3f,0x40,0x40,0x40,0x3f}, {0x1f,0x20,0x40,0x20,0x1f},
        {0x3f,0x40,0x38,0x40,0x3f}, {0x63,0x14,0x08,0x14,0x63},
        {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43},
        {0,0,0,0,0}
    };
    c = (char)(c >= 'a' && c <= 'z' ? c - ('a' - 'A') : c);
    if (c >= '0' && c <= '9')
        return font[(size_t)(c - '0')];
    if (c >= 'A' && c <= 'Z')
        return font[(size_t)(c - 'A' + 10)];
    return font[36];
}

static void sf_draw_text(StarFieldFrame *frame, const char *text, int x,
                         int y, const int color[3], double scale,
                         int thickness)
{
    int size = (int)fmax(1.0, sf_round_even(scale * 1.5));
    int weight = thickness > 1 ? thickness : 1;
    const unsigned char *cursor = (const unsigned char *)text;
    while (*cursor != '\0')
    {
        const unsigned char *columns = sf_glyph((char)*cursor++);
        int col;
        for (col = 0; col < 5; ++col)
        {
            int row;
            for (row = 0; row < 7; ++row)
            {
                if ((columns[col] & (1U << row)) != 0U)
                {
                    int px;
                    int py;
                    for (py = 0; py < size; ++py)
                        for (px = 0; px < size; ++px)
                            sf_set_pixel(frame, x + col * size + px,
                                         y + row * size + py, color);
                    if (weight > 1)
                        sf_draw_circle(frame, x + col * size,
                                       y + row * size, weight - 1, color,
                                       true, 1);
                }
            }
        }
        x += 6 * size;
    }
}

static bool sf_frame_valid(const StarFieldFrame *frame)
{
    return frame != NULL && frame->data != NULL && frame->width > 0 &&
           frame->height > 0 && frame->channels >= 3 &&
           frame->stride >= (size_t)frame->width * (size_t)frame->channels;
}

static StarFieldOverlayResult sf_empty_result(const char *status)
{
    StarFieldOverlayResult result;
    memset(&result, 0, sizeof(result));
    (void)snprintf(result.status, sizeof(result.status), "%s", status);
    return result;
}

static size_t sf_star_index(const char *name)
{
    size_t index;
    for (index = 0U; index < SF_STAR_COUNT; ++index)
        if (strcmp(sf_stars[index].name, name) == 0)
            return index;
    return SIZE_MAX;
}

StarFieldOverlayResult StarField_overlay_sky(
    StarFieldFrame *frame, const StarFieldGps *gps,
    double pan_deg, double tilt_deg, double fov_h_deg, double fov_v_deg,
    const double *heading_true_deg, const double *pitch_true_deg,
    const double *roll_deg, const StarFieldIntrinsics *intrinsics,
    const StarFieldDistortion *distortion, bool debug,
    double mount_yaw_deg, double mount_pitch_deg)
{
    StarFieldOverlayResult result;
    StarFieldVector e1, e2, e3;
    double heading, camera_az, camera_alt;
    int star_x[SF_STAR_COUNT];
    int star_y[SF_STAR_COUNT];
    bool star_visible[SF_STAR_COUNT] = {false};
    size_t index;
    int gray[3] = {90, 90, 90};
    int star_white[3] = {235, 235, 235};
    int label_gray[3] = {200, 200, 200};
    memset(&result, 0, sizeof(result));
    if (!sf_frame_valid(frame))
        return sf_empty_result("no_frame");
    if (!sf_prepare_sky(gps))
        return sf_empty_result("no_gps");
    sf_camera_solution(gps, pan_deg, tilt_deg, heading_true_deg,
                       pitch_true_deg, roll_deg, mount_yaw_deg,
                       mount_pitch_deg, &heading, &camera_az,
                       &camera_alt, &e1, &e2, &e3);
    (void)heading;
    (void)camera_az;
    (void)camera_alt;
    for (index = 0U; index < SF_STAR_COUNT; ++index)
    {
        StarFieldVector direction = sf_cached_bodies[index].vector;
        StarFieldProjection projected;
        if (sf_cached_bodies[index].magnitude > sf_config.star_max_mag)
            continue;
        projected = sf_project_target(direction, e1, e2, e3,
            frame->width, frame->height, fov_h_deg, fov_v_deg,
            intrinsics, distortion);
        if (projected.inside)
        {
            star_x[index] = projected.x;
            star_y[index] = projected.y;
            star_visible[index] = true;
            ++result.visible_stars;
        }
    }
    for (index = 0U; index < SF_LINE_COUNT; ++index)
    {
        size_t a = sf_star_index(sf_lines[index].a);
        size_t b = sf_star_index(sf_lines[index].b);
        int line_color[3] = {95, 70, 45};
        if (a == SIZE_MAX || b == SIZE_MAX ||
            !star_visible[a] || !star_visible[b] ||
            fmax(sf_stars[a].magnitude, sf_stars[b].magnitude) >
                sf_config.line_max_mag)
            continue;
        sf_draw_line(frame, star_x[a], star_y[a], star_x[b], star_y[b],
                     line_color, 1);
        ++result.visible_lines;
    }
    for (index = 0U; index < SF_STAR_COUNT; ++index)
    {
        int radius;
        if (!star_visible[index])
            continue;
        radius = sf_stars[index].magnitude <= 0.5 ? 3 :
                 (sf_stars[index].magnitude <= 1.5 ? 2 : 1);
        sf_draw_circle(frame, star_x[index], star_y[index], radius + 1,
                       gray, false, 1);
        sf_draw_circle(frame, star_x[index], star_y[index], radius,
                       star_white, true, 1);
        if (sf_config.draw_labels && sf_stars[index].magnitude <= 1.2)
            sf_draw_text(frame, sf_stars[index].name, star_x[index] + 6,
                         star_y[index] - 6, label_gray,
                         sf_config.font_scale, sf_config.font_thickness);
    }
    for (index = 0U; index < SF_PLANET_COUNT; ++index)
    {
        StarFieldBody *planet = &sf_cached_bodies[SF_STAR_COUNT + index];
        StarFieldProjection projected = sf_project_target(
            planet->vector, e1, e2, e3, frame->width, frame->height,
            fov_h_deg, fov_v_deg, intrinsics, distortion);
        int radius;
        if (!projected.inside)
            continue;
        radius = sf_planets[index].radius_px;
        sf_draw_circle(frame, projected.x, projected.y, radius + 2,
                       planet->bgr, false, 1);
        sf_draw_circle(frame, projected.x, projected.y, radius,
                       planet->bgr, true, 1);
        ++result.visible_planets;
        if (sf_config.draw_labels)
            sf_draw_text(frame, planet->name, projected.x + 8,
                         projected.y - 8, planet->bgr,
                         sf_config.font_scale, sf_config.font_thickness);
    }
    (void)snprintf(result.status, sizeof(result.status), "%s",
        result.visible_planets == 0 && result.visible_stars == 0
            ? "empty_fov" : (debug ? "debug" : "ok"));
    return result;
}

StarFieldFrame *StarField_overlay_moon(
    StarFieldFrame *frame, const StarFieldGps *gps,
    double pan_deg, double tilt_deg, double fov_h_deg, double fov_v_deg,
    const double *heading_true_deg, const double *pitch_true_deg,
    const double *roll_deg, const StarFieldIntrinsics *intrinsics,
    const StarFieldDistortion *distortion, bool debug,
    double mount_yaw_deg, double mount_pitch_deg)
{
    StarFieldVector e1, e2, e3;
    double heading, camera_az, camera_alt;
    StarFieldBody *moon;
    StarFieldProjection projected;
    int ring_color[3] = {200, 200, 200};
    int fill_color[3] = {255, 255, 255};
    int debug_color[3] = {255, 255, 0};
    char label[128];
    if (!sf_prepare_sky(gps) || !sf_frame_valid(frame))
        return frame;
    moon = &sf_cached_bodies[SF_STAR_COUNT];
    sf_camera_solution(gps, pan_deg, tilt_deg, heading_true_deg,
                       pitch_true_deg, roll_deg, mount_yaw_deg,
                       mount_pitch_deg, &heading, &camera_az,
                       &camera_alt, &e1, &e2, &e3);
    projected = sf_project_target(moon->vector, e1, e2, e3,
        frame->width, frame->height, fov_h_deg, fov_v_deg,
        intrinsics, distortion);
    if (projected.inside)
    {
        int x = projected.x;
        int y = projected.y;
        sf_draw_circle(frame, x, y, 7, ring_color, false, 2);
        sf_draw_circle(frame, x, y, 5, fill_color, true, 1);
        (void)snprintf(label, sizeof(label), "Moon Az:%6.2f Alt:%5.2f",
                       moon->az_deg, moon->alt_deg);
        sf_draw_text(frame, label, x + 8 < 8 ? 8 : x + 8,
                     y - 8 < 20 ? 20 : y - 8, fill_color,
                     sf_config.font_scale, sf_config.font_thickness);
    }
    else if (debug)
    {
        (void)snprintf(label, sizeof(label),
                       "[Moon NO DRAW] reason=%s az=%.2f alt=%.2f",
                       projected.reason, moon->az_deg, moon->alt_deg);
        sf_draw_text(frame, label, 8, 20, debug_color,
                     sf_config.font_scale, sf_config.font_thickness);
        (void)snprintf(label, sizeof(label),
                       "cam_az=%.2f cam_alt=%.2f yaw=%.2f",
                       camera_az, camera_alt, heading);
        sf_draw_text(frame, label, 8, 40, debug_color,
                     sf_config.font_scale, sf_config.font_thickness);
    }
    return frame;
}

StarFieldMoonTargets StarField_get_moon_targets(const StarFieldGps *gps)
{
    StarFieldMoonTargets result;
    memset(&result, 0, sizeof(result));
    if (!sf_prepare_sky(gps) || !sf_has_moon_position)
        return result;
    {
        double heading = sf_heading(gps);
        double pan_target = sf_config.pan_zero_deg +
            sf_wrap180(sf_last_moon_az - heading - sf_config.yaw_bias_deg);
        double tilt_target = sf_config.tilt_zero_deg +
            (sf_config.pitch_bias_deg - sf_last_moon_alt);
        result.available = true;
        result.pan_target_deg = sf_wrap360(pan_target);
        result.tilt_target_deg = tilt_target;
        result.az_deg = sf_last_moon_az;
        result.alt_deg = sf_last_moon_alt;
    }
    return result;
}

StarFieldMoonError StarField_get_moon_error(
    const StarFieldGps *gps, double pan_deg, double tilt_deg,
    const double *heading_true_deg, const double *roll_deg,
    const StarFieldIntrinsics *intrinsics,
    const StarFieldDistortion *distortion, double fov_h_deg,
    double fov_v_deg, double mount_yaw_deg, double mount_pitch_deg)
{
    StarFieldMoonError result;
    StarFieldVector e1, e2, e3;
    StarFieldProjection projected;
    double heading, camera_az, camera_alt;
    StarFieldBody *moon;
    memset(&result, 0, sizeof(result));
    if (!sf_prepare_sky(gps) || !sf_has_moon_position)
        return result;
    moon = &sf_cached_bodies[SF_STAR_COUNT];
    sf_camera_solution(gps, pan_deg, tilt_deg, heading_true_deg, NULL,
                       roll_deg, mount_yaw_deg, mount_pitch_deg,
                       &heading, &camera_az, &camera_alt, &e1, &e2, &e3);
    (void)heading;
    (void)camera_az;
    (void)camera_alt;
    projected = sf_project_target(moon->vector, e1, e2, e3, 100, 100,
        fov_h_deg, fov_v_deg, intrinsics, distortion);
    result.available = true;
    result.err_pan_deg = projected.theta_x_deg;
    result.err_tilt_deg = -projected.theta_y_deg;
    result.az_deg = moon->az_deg;
    result.alt_deg = moon->alt_deg;
    return result;
}

#ifndef MAIN_DISPLAY_ADSB_TRACKER_H
#define MAIN_DISPLAY_ADSB_TRACKER_H

/*
 * Native C11 port of modules/adsb_tracker.py (ADSBTrackerModule).
 *
 * Read-only DIAGNOSTIC data source: receives BaseStation / SBS-1 text lines
 * over UDP and maintains a per-ICAO aircraft table with range/bearing
 * relative to an optional observer position.  It has no coupling to camera,
 * radar, drive or tracker-control data and produces no cueing, projection,
 * target selection or actuator output.
 *
 * PPI (plan position indicator): configure_ppi / set_overlay_callback /
 * render_ppi_overlay are ported for ADS-B aircraft only.  Python's
 * `extra_targets` argument (used by main.py to merge radar tracks into the
 * same scope) is intentionally not provided: ADS-B and radar stay separate.
 *
 * TIME BASE
 *   Every timestamp held by the module (AdsbAircraft.last_update,
 *   geometry_time, display_time, the internal last-rx time, and the `now`
 *   arguments of the *_ingest_*, *_purge_stale and *_get_snapshot_at calls)
 *   is in the MODULE CLOCK = CLOCK_MONOTONIC seconds, as returned by
 *   AdsbTrackerModule_now().  (Python used time.time(); monotonic time is
 *   used here so wall-clock steps, e.g. GPS time sync, cannot expire or
 *   freeze tracks.)  The only wall-clock value is
 *   AdsbDiagnostics.timestamp_wall (CLOCK_REALTIME, Unix epoch seconds),
 *   provided for display/logging.  All *_age_sec values are durations.
 *   The SBS-1 "date/time generated/logged" fields are ignored (as in Python);
 *   last_update is the local receive time.
 *
 * Mapping from AdsbSettings (config_loader.h), as done by main.py:
 *   AdsbTrackerModule_init(t, s.udp_host, s.udp_port, s.max_track_age_sec,
 *                          s.max_radius_km);
 *   AdsbTrackerModule_set_geometry_mode(t, s.geometry_mode);
 *   AdsbTrackerModule_configure_display_smoothing(t, true,
 *       s.display_smoothing_sec, true, s.display_prediction_hold_sec, true,
 *       s.display_drop_after_sec);
 *   AdsbTrackerModule_configure_altitude_shim(t, true,
 *       s.altitude_shim_enabled, true, s.qnh_hpa, true, s.baro_bias_ft, true,
 *       s.geoid_sep_m, true, s.clamp_ft_min, s.clamp_ft_max);
 *   AdsbTrackerModule_start(t);
 *
 * Threading: all getters/setters/ingest/snapshot calls are thread-safe
 * (one internal mutex).  _init/_start/_stop/_destroy must be called from a
 * single controlling thread and _destroy must not race any other call.
 */

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pthread.h>

#include "bgr_draw.h"

#define ADSB_SLOT_COUNT 10U
#define ADSB_PPI_MAX_RINGS 32
#define ADSB_PPI_INFO_CAPACITY 192U
#define ADSB_MAX_PREDICTION_SEC 1.2
#define ADSB_VELOCITY_SMOOTHING_ALPHA 0.22
#define ADSB_POSITION_SMOOTHING_ALPHA 0.30
#define ADSB_RX_RATE_EMA_ALPHA 0.2
#define ADSB_RX_TIMEOUT_SEC 0.5
#define ADSB_REBIND_DELAY_SEC 0.5
#define ADSB_HOST_CAPACITY 256U
#define ADSB_ERROR_CAPACITY 256U

typedef enum
{
    ADSB_GEOMETRY_ECEF = 0,      /* WGS-84 ECEF -> local ENU (default) */
    ADSB_GEOMETRY_SPHERICAL = 1  /* haversine range + great-circle bearing */
} AdsbGeometryMode;

typedef struct
{
    bool present;
    double value;
} AdsbOptionalDouble;

typedef struct
{
    bool enabled;          /* default true */
    double qnh_hpa;        /* default 1013.25 */
    double baro_bias_ft;   /* default 0 */
    double geoid_sep_m;    /* default 0 */
    double clamp_ft_min;   /* default -2000 */
    double clamp_ft_max;   /* default 60000 */
} AdsbAltitudeShim;

typedef struct
{
    double smoothing_sec;        /* display EMA time constant, default 0.35 */
    double prediction_hold_sec;  /* max dead-reckoning / stale threshold, 1.0 */
    double drop_after_sec;       /* hide from list after this age (0=never), 2.0 */
} AdsbDisplaySmoothing;

/*
 * One aircraft record (Python `_ac[hex]` dict).  Used both for the internal
 * table and for snapshot entries (deep-copied strings).
 */
typedef struct
{
    char *hex;          /* ICAO id = SBS field 4, ASCII upper-cased; never NULL */
    char *callsign;     /* field 10, NULL until received */
    char *squawk;       /* field 17, NULL until received */
    char *last_subtype; /* field 1 of the last accepted line ("3", ...) */
    AdsbOptionalDouble alt_ft;     /* field 11, barometric altitude, ft */
    AdsbOptionalDouble gs_kt;      /* field 12, ground speed, kt */
    AdsbOptionalDouble track_deg;  /* field 13, track over ground, deg */
    AdsbOptionalDouble lat;        /* field 14, deg */
    AdsbOptionalDouble lon;        /* field 15, deg */
    AdsbOptionalDouble vrate_fpm;  /* field 16, vertical rate, ft/min */
    bool has_on_ground;            /* field 21 was "0" or "1" */
    bool on_ground;
    double last_update;            /* module clock (monotonic) s */

    /* Geometry relative to own position (valid when has_geometry). */
    bool has_geometry;     /* computed at least once (own pos + lat/lon) */
    double range_km;       /* ecef: slant range; spherical: haversine */
    double bearing_deg;    /* true bearing, 0..360 */
    double pan_deg;        /* == bearing_deg (Python key kept) */
    double tilt_deg;       /* elevation, 0 when alt_ft unknown */
    double east_m, north_m, up_m;                     /* ENU of observer */
    double east_smooth_m, north_smooth_m, up_smooth_m;
    double geometry_time;  /* module clock s */
    double vel_east_mps, vel_north_mps, vel_up_mps;
    bool has_display;      /* display smoothing state initialised */
    double display_east_m, display_north_m, display_up_m;
    double display_time;   /* module clock s */
    bool in_range;         /* Python `_in_range` (range_km <= max_radius_km) */
    int slot;              /* Python list_no 0..9, -1 = None */

    /* Snapshot-only fields (zero in the internal table). */
    bool listed;           /* would appear in Python get_snapshot()["aircraft"]:
                              stored in_range && not dropped (drop_after) */
    bool range_available;  /* has_geometry && own lat/lon currently set */
    bool stale;            /* last_update_age_sec > prediction_hold_sec */
    double last_update_age_sec;
    double prediction_age_sec; /* dead-reckoning interval applied (listed) */
} AdsbAircraft;

typedef struct
{
    char udp_host[ADSB_HOST_CAPACITY];
    int udp_port;               /* configured port (0 = ephemeral) */
    int bound_port;             /* actual bound port, -1 when no socket */
    bool running;               /* receiver thread active */
    bool socket_ok;             /* Python connection.connected */
    uint64_t datagrams_received;/* non-empty datagrams (Python _rx_count) */
    uint64_t lines_parsed;      /* lines accepted into the table */
    uint64_t lines_rejected;    /* non-blank lines rejected by the parser */
    uint64_t socket_errors;     /* bind / recv failures */
    bool has_last_rx_age_sec;
    double last_rx_age_sec;     /* seconds since last non-empty datagram */
    double rx_rate_hz_ema;      /* datagram rate EMA (alpha 0.2, 1 s steps) */
    char last_error[ADSB_ERROR_CAPACITY]; /* "" when none */
    size_t aircraft_count;      /* records in the table (all, incl. unlisted) */
    double timestamp;           /* module clock (monotonic) of the read */
    double timestamp_wall;      /* CLOCK_REALTIME epoch s of the read */
} AdsbDiagnostics;

typedef struct
{
    AdsbDiagnostics diag;
    AdsbGeometryMode geometry_mode;
    double max_track_age_sec;
    double max_radius_km;
    AdsbAltitudeShim altitude_shim;
    AdsbDisplaySmoothing display;
    bool has_own_lat;
    double own_lat;
    bool has_own_lon;
    double own_lon;
    bool has_own_alt_m;
    double own_alt_m;
    bool has_own_course_deg;
    double own_course_deg;
    /*
     * ALL records (deep copies).  Sorted: listed entries first in the exact
     * Python order (range_km, hex); then unlisted by (range or +inf, hex).
     * Listed entries carry the predicted + display-smoothed geometry exactly
     * like Python get_snapshot(); unlisted entries carry the stored values.
     */
    AdsbAircraft *aircraft;
    size_t aircraft_count;
    size_t listed_count;
} AdsbSnapshot;

/* Python _ppi_cfg.  "None" values are represented by has_* = false or by a
 * value <= 0 where noted.  Defaults: AdsbPpiConfig_default(). */
typedef struct
{
    bool enabled;            /* default true; render does nothing when false */
    bool north_up;           /* default true; false = course-up (own course) */
    bool has_center;         /* default false: frame centre */
    int center_x, center_y;  /* pixels */
    bool has_radius_km;      /* default false: tracker max_radius_km */
    double radius_km;        /* clamped >= 0.1 */
    double pixels_per_km;    /* <= 0: none (default) */
    int diameter_px;         /* <= 0: none (default) */
    double opacity;          /* 0..1, default 0.75 */
    int ring_count;          /* >= 0, default 3 */
    bool show_labels;        /* squawk labels, default true */
} AdsbPpiConfig;

/* Per-call overrides of render_ppi_overlay (Python keyword arguments);
 * pass NULL for none.  Unset fields fall back to the stored configuration. */
typedef struct
{
    bool has_north_up;
    bool north_up;
    bool has_radius_km;
    double radius_km;
    bool has_center;
    int center_x, center_y;
    bool has_pixels_per_km;
    double pixels_per_km;
    bool has_diameter_px;
    int diameter_px;
} AdsbPpiOptions;

/* One aircraft on the scope, in frame pixels. */
typedef struct
{
    int x, y;
    char hex[16];
    char squawk[16];
    bool has_alt_ft;
    double alt_ft;
    unsigned char color_bgr[3];   /* Python _alt_color_bgr (blue low .. red high) */
} AdsbPpiBlip;

/* Resolved scope geometry shared by every renderer (BGR frame, GTK, ...). */
typedef struct
{
    bool enabled;
    bool north_up;
    int center_x, center_y;
    int radius_px;
    double radius_km;
    double px_per_km;
    double rotation_offset_deg;   /* 0 north-up; own course when course-up */
    int ring_count;               /* clamped to ADSB_PPI_MAX_RINGS */
    int ring_radius_px[ADSB_PPI_MAX_RINGS];
    double opacity;
    bool show_labels;
    AdsbPpiBlip *blips;           /* owned; AdsbPpiScene_destroy() */
    size_t blip_count;
    size_t aircraft_count;        /* Python len(snap["aircraft"]) (TGT=) */
    bool connected;
    double rx_rate_hz;
    char info[ADSB_PPI_INFO_CAPACITY];  /* "ADSB NORTH-UP R=... TGT=... RX=..." */
} AdsbPpiScene;

/* Python set_overlay_callback: called with the finished overlay (after the
 * opacity blend) before it is copied into the caller's frame. */
typedef void (*AdsbOverlayCallback)(BgrCanvas *overlay, void *user_data);

typedef struct
{
    char udp_host[ADSB_HOST_CAPACITY];
    int udp_port;
    double max_track_age_sec;
    double max_radius_km;
    AdsbGeometryMode geometry_mode;
    AdsbAltitudeShim altitude_shim;
    AdsbDisplaySmoothing display;
    bool has_own_lat;
    double own_lat;
    bool has_own_lon;
    double own_lon;
    bool has_own_alt_m;
    double own_alt_m;
    bool has_own_course_deg;
    double own_course_deg;

    AdsbAircraft *aircraft;
    size_t aircraft_count;
    size_t aircraft_capacity;

    pthread_mutex_t mutex;
    bool mutex_initialized;
    pthread_cond_t stop_condition;
    atomic_bool running;
    bool stop_requested;
    pthread_t rx_thread;
    bool rx_thread_started;
    int socket_fd;
    bool socket_ok;
    int bound_port;

    uint64_t datagrams_received;
    uint64_t lines_parsed;
    uint64_t lines_rejected;
    uint64_t socket_errors;
    bool has_last_rx_time;
    double last_rx_time;        /* module clock s */
    double rx_rate_ema;
    char last_error[ADSB_ERROR_CAPACITY];

    AdsbPpiConfig ppi;                 /* guarded by mutex */
    AdsbOverlayCallback overlay_callback;
    void *overlay_user_data;
} AdsbTrackerModule;

#ifdef __cplusplus
extern "C" {
#endif

/* Module clock: CLOCK_MONOTONIC seconds. */
double AdsbTrackerModule_now(void);

/* Python _baro_to_geo_height_m (clamp_ft = (clamp_ft_min, clamp_ft_max)). */
double AdsbTracker_baro_to_geo_height_m(double alt_baro_ft, double qnh_hpa,
                                        double bias_ft, double geoid_sep_m,
                                        double clamp_ft_min,
                                        double clamp_ft_max);

/* host NULL -> "0.0.0.0"; "" binds INADDR_ANY.  port 0 = ephemeral.
 * max_track_age_sec clamped >= 1.0, max_radius_km >= 0.1 (as Python). */
bool AdsbTrackerModule_init(AdsbTrackerModule *tracker, const char *host,
                            int port, double max_track_age_sec,
                            double max_radius_km);

/* Python defaults: 0.0.0.0:30003, 15 s, 20 km. */
bool AdsbTrackerModule_init_default(AdsbTrackerModule *tracker);

/* Mode text starting with 'e'/'E' (after trim) -> ECEF, otherwise spherical. */
void AdsbTrackerModule_set_geometry_mode(AdsbTrackerModule *tracker,
                                         const char *mode);

void AdsbTrackerModule_configure_altitude_shim(
    AdsbTrackerModule *tracker,
    bool set_enabled, bool enabled,
    bool set_qnh_hpa, double qnh_hpa,
    bool set_baro_bias_ft, double baro_bias_ft,
    bool set_geoid_sep_m, double geoid_sep_m,
    bool set_clamp_ft, double clamp_ft_low, double clamp_ft_high);

void AdsbTrackerModule_configure_display_smoothing(
    AdsbTrackerModule *tracker,
    bool set_smoothing_sec, double smoothing_sec,
    bool set_prediction_hold_sec, double prediction_hold_sec,
    bool set_drop_after_sec, double drop_after_sec);

/* Observer position; pass has_lat/has_lon false when unknown. */
void AdsbTrackerModule_set_own_gps(AdsbTrackerModule *tracker,
                                   bool has_lat, double lat,
                                   bool has_lon, double lon,
                                   bool has_alt_m, double alt_m,
                                   bool has_course_deg, double course_deg);

/* Binds the UDP socket synchronously, then starts the receiver thread.
 * Returns false (last_error set, no thread, no socket) on failure.
 * Returns true if already running. */
bool AdsbTrackerModule_start(AdsbTrackerModule *tracker);

/* Idempotent; returns promptly (socket shutdown + <= ADSB_RX_TIMEOUT_SEC). */
void AdsbTrackerModule_stop(AdsbTrackerModule *tracker);

/* Stops and frees everything; safe to call twice. */
void AdsbTrackerModule_destroy(AdsbTrackerModule *tracker);

/* One SBS-1 line, exact Python _ingest_basesation_line semantics (no
 * newline splitting).  has_now=false -> AdsbTrackerModule_now().
 * Returns true if the line was accepted. Counts parsed/rejected. */
bool AdsbTrackerModule_ingest_line(AdsbTrackerModule *tracker,
                                   const char *line, bool has_now,
                                   double now);

/* One datagram payload as received from UDP: invalid UTF-8 dropped, split
 * into lines on CR/LF, blank lines skipped, then each line ingested; counts
 * the datagram and updates last-rx time; purges stale tracks afterwards.
 * Returns the number of accepted lines. */
size_t AdsbTrackerModule_ingest_datagram(AdsbTrackerModule *tracker,
                                         const void *data, size_t length,
                                         bool has_now, double now);

/* Python _purge_stale: drop records with now - last_update > max age. */
void AdsbTrackerModule_purge_stale(AdsbTrackerModule *tracker, bool has_now,
                                   double now);

/* Deep copy made under the mutex at now = AdsbTrackerModule_now().  Like
 * Python, advances the display-smoothing state of listed rows. */
bool AdsbTrackerModule_get_snapshot(AdsbTrackerModule *tracker,
                                    AdsbSnapshot *snapshot);

bool AdsbTrackerModule_get_snapshot_at(AdsbTrackerModule *tracker,
                                       bool has_now, double now,
                                       AdsbSnapshot *snapshot);

/* Cheap counters/status only (no allocation, no display-state change). */
bool AdsbTrackerModule_get_diagnostics(AdsbTrackerModule *tracker,
                                       AdsbDiagnostics *diagnostics);

void AdsbSnapshot_destroy(AdsbSnapshot *snapshot);

/* ---- PPI (Python configure_ppi / set_overlay_callback / render_ppi_overlay) */

/* Python defaults: enabled, north-up, frame centre, no fixed radius/scale,
 * opacity 0.75, 3 rings, labels on. */
AdsbPpiConfig AdsbPpiConfig_default(void);

/* Replaces the PPI configuration, normalised like Python configure_ppi
 * (radius >= 0.1, pixels_per_km/diameter <= 0 -> none, opacity clamped to
 * 0..1, ring_count >= 0).  For a partial update: get, change, configure. */
void AdsbTrackerModule_configure_ppi(AdsbTrackerModule *tracker,
                                     const AdsbPpiConfig *config);
bool AdsbTrackerModule_get_ppi_config(AdsbTrackerModule *tracker,
                                      AdsbPpiConfig *config);

/* NULL callback removes it. */
void AdsbTrackerModule_set_overlay_callback(AdsbTrackerModule *tracker,
                                            AdsbOverlayCallback callback,
                                            void *user_data);

/* Scope geometry for a width x height frame: takes a snapshot (advancing
 * display smoothing, as Python's render does) and lays out rings and listed
 * aircraft within range.  Free with AdsbPpiScene_destroy(). */
bool AdsbTrackerModule_build_ppi_scene(AdsbTrackerModule *tracker, int width,
                                       int height, const AdsbPpiOptions *options,
                                       const char *extra_info,
                                       AdsbPpiScene *scene);
void AdsbPpiScene_destroy(AdsbPpiScene *scene);

/* Python render_ppi_overlay: draws the scope (outer circle, range rings,
 * north tick and "N", cross lines, altitude-coloured aircraft dots, squawk
 * labels, status line) into `frame` with the configured opacity, then runs
 * the overlay callback.  Returns false only on invalid arguments or
 * allocation failure; a disabled PPI leaves the frame unchanged (true). */
bool AdsbTrackerModule_render_ppi_overlay(AdsbTrackerModule *tracker,
                                          BgrCanvas *frame,
                                          const AdsbPpiOptions *options,
                                          const char *extra_info);

#ifdef __cplusplus
}
#endif

#endif

#ifndef MAIN_DISPLAY_RADAR_TRACKER_H
#define MAIN_DISPLAY_RADAR_TRACKER_H

#if !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#if !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <ctype.h>

#include <float.h>

#include <errno.h>

#include <math.h>

#include <stdbool.h>

#include <stddef.h>

#include <stdint.h>

#include <stdio.h>

#include <stdlib.h>

#include <string.h>

#include <time.h>

#include <arpa/inet.h>

#include <netdb.h>

#include <netinet/in.h>

#include <pthread.h>

#include <stdatomic.h>

#include <sys/socket.h>

#include <sys/time.h>

#include <unistd.h>

#include <strings.h>

#define radar_casecmp strcasecmp

#define RADAR_INVALID_SOCKET (-1)

#define radar_close_socket close

#define RADAR_HTTP_LIMIT (16U * 1024U * 1024U)

#define RADAR_MAX_PREDICTION_SEC 1.2

#define RADAR_POSITION_ALPHA 0.30

#define RADAR_VELOCITY_ALPHA 0.22

#define RADAR_SLOT_COUNT 10U

#define RADAR_PI 3.14159265358979323846

typedef int RadarSocket;

typedef pthread_t RadarThread;

typedef pthread_mutex_t RadarMutex;

typedef struct
{
    bool present;
    double value;
} RadarOptionalDouble;

typedef struct
{
    char *drone_id;
    char *target_name;
    char *target_type_json;
    RadarOptionalDouble radar_time_ms;
    RadarOptionalDouble lat;
    RadarOptionalDouble lon;
    RadarOptionalDouble alt_m;
    RadarOptionalDouble alt_ft;
    double last_update;
    bool in_range;
    bool has_geometry;
    double east_m;
    double north_m;
    double up_m;
    double east_smooth_m;
    double north_smooth_m;
    double up_smooth_m;
    double geometry_time;
    double vel_east_mps;
    double vel_north_mps;
    double vel_up_mps;
    double range_km;
    double bearing_deg;
    double pan_deg;
    double tilt_deg;
    bool has_display;
    double display_east_m;
    double display_north_m;
    double display_up_m;
    double display_time;
    double prediction_age_sec;
    double last_update_age_sec;
    bool stale;
    int slot;
} RadarTrack;

/*
 * Receive statistics of the HTTP poll thread (read-only diagnostics).
 * Only the background poll path updates these; RadarTrackerModule_ingest_payload
 * does not.  Wall times are CLOCK_REALTIME seconds since the Unix epoch (same
 * base as RadarTrack.last_update and RadarSnapshot.timestamp); monotonic times
 * are CLOCK_MONOTONIC seconds and are what freshness is judged on.
 */
typedef struct
{
    uint64_t poll_count;          /* completed HTTP attempts (any outcome)   */
    uint64_t success_count;       /* 2xx response whose body parsed as JSON  */
    uint64_t http_error_count;    /* transport errors, timeouts, non-2xx     */
    uint64_t timeout_count;       /* subset of http_error_count: timed out   */
    uint64_t parse_error_count;   /* 2xx response with invalid JSON body     */
    int last_http_status;         /* last HTTP status code seen, 0 if none   */
    size_t last_payload_records;  /* elements in "tracks" of last good body  */
    size_t last_payload_accepted; /* of those, records applied to the table  */
    size_t last_payload_bytes;    /* decoded body size of last good response */
    bool link_ok;                 /* last attempt succeeded                  */
    bool has_last_rx;             /* at least one successful response        */
    double last_rx_wall;          /* CLOCK_REALTIME s of last success        */
    double last_rx_monotonic;     /* CLOCK_MONOTONIC s of last success       */
    double last_rx_age_sec;       /* monotonic age at query time (0 if none) */
} RadarRxStats;

typedef struct
{
    bool connected;
    char *url;
    bool has_last_rx_age_sec;
    double last_rx_age_sec;
    char *last_error;
    bool has_own_lat;
    double own_lat;
    bool has_own_lon;
    double own_lon;
    bool has_own_alt_m;
    double own_alt_m;
    bool has_own_course_deg;
    double own_course_deg;
    double timestamp;
    RadarTrack *targets;
    size_t target_count;
    /* Added diagnostics (copied under the module mutex). */
    double timestamp_monotonic; /* CLOCK_MONOTONIC s when snapshot taken   */
    RadarRxStats rx_stats;      /* poll statistics at snapshot time        */
} RadarSnapshot;

typedef struct
{
    char *host;
    int port;
    char *path;
    char *url;
    double poll_interval_sec;
    double request_timeout_sec;
    double max_track_age_sec;
    double max_radius_km;
    bool altitude_reference_msl;
    double smoothing_sec;
    double prediction_hold_sec;
    double drop_after_sec;
    bool has_own_lat;
    double own_lat;
    bool has_own_lon;
    double own_lon;
    bool has_own_alt_m;
    double own_alt_m;
    bool has_own_course_deg;
    double own_course_deg;
    RadarMutex mutex;
    bool mutex_initialized;
    pthread_cond_t stop_condition;
    atomic_bool running;
    bool stop_requested;
    RadarThread rx_thread;
    bool rx_thread_started;
    bool link_ok;
    char *last_error;
    bool has_last_rx_time;
    double last_rx_time;
    uint64_t rx_count;
    RadarTrack *tracks;
    size_t track_count;
    char *slot_ids[RADAR_SLOT_COUNT];
    /* Added diagnostics state (guarded by mutex). */
    RadarRxStats stats;
} RadarTrackerModule;

typedef struct
{
    char *data;
    size_t length;
    size_t capacity;
} RadarString;

typedef enum
{
    RADAR_JSON_OBJECT,
    RADAR_JSON_ARRAY,
    RADAR_JSON_STRING,
    RADAR_JSON_NUMBER,
    RADAR_JSON_TRUE,
    RADAR_JSON_FALSE,
    RADAR_JSON_NULL
} RadarJsonType;

typedef struct
{
    RadarJsonType type;
    size_t start;
    size_t end;
    size_t first_child;
    size_t next_sibling;
} RadarJsonToken;

typedef struct
{
    const unsigned char *text;
    size_t length;
    size_t cursor;
    RadarJsonToken *tokens;
    size_t count;
    size_t capacity;
} RadarJson;

#ifdef __cplusplus
extern "C"
#endif
bool RadarTrackerModule_init(RadarTrackerModule *tracker, const char *host,
                             int port, const char *path,
                             double poll_interval_sec,
                             double request_timeout_sec,
                             double max_track_age_sec,
                             double max_radius_km,
                             const char *altitude_reference);

#ifdef __cplusplus
extern "C"
#endif
bool RadarTrackerModule_init_default(RadarTrackerModule *tracker);

#ifdef __cplusplus
extern "C"
#endif
bool RadarTrackerModule_start(RadarTrackerModule *tracker);

#ifdef __cplusplus
extern "C"
#endif
void RadarTrackerModule_stop(RadarTrackerModule *tracker);

#ifdef __cplusplus
extern "C"
#endif
void RadarTrackerModule_destroy(RadarTrackerModule *tracker);

#ifdef __cplusplus
extern "C"
#endif
void RadarTrackerModule_set_own_gps(RadarTrackerModule *tracker,
                                   bool has_lat, double lat,
                                   bool has_lon, double lon,
                                   bool has_alt_m, double alt_m,
                                   bool has_course_deg, double course_deg);

#ifdef __cplusplus
extern "C"
#endif
void RadarTrackerModule_configure_display_smoothing(
    RadarTrackerModule *tracker, bool set_smoothing_sec,
    double smoothing_sec, bool set_prediction_hold_sec,
    double prediction_hold_sec, bool set_drop_after_sec,
    double drop_after_sec);

#ifdef __cplusplus
extern "C"
#endif
bool RadarTrackerModule_ingest_payload(RadarTrackerModule *tracker,
                                       const unsigned char *payload,
                                       size_t payload_length,
                                       bool has_now, double now);

#ifdef __cplusplus
extern "C"
#endif
bool RadarTrackerModule_get_snapshot(RadarTrackerModule *tracker,
                                     RadarSnapshot *snapshot);

#ifdef __cplusplus
extern "C"
#endif
void RadarSnapshot_destroy(RadarSnapshot *snapshot);

#ifdef __cplusplus
extern "C"
#endif
char *RadarSnapshot_to_json(const RadarSnapshot *snapshot);

/* ---- Read-only diagnostics additions ---------------------------------- */

/* Like get_snapshot, but prediction/age/drop are evaluated at the given
 * wall-clock time `now` (CLOCK_REALTIME seconds); for deterministic tests. */
#ifdef __cplusplus
extern "C"
#endif
bool RadarTrackerModule_get_snapshot_at(RadarTrackerModule *tracker,
                                        double now,
                                        RadarSnapshot *snapshot);

/* Copy the poll statistics under the mutex; last_rx_age_sec is filled in. */
#ifdef __cplusplus
extern "C"
#endif
bool RadarTrackerModule_get_rx_stats(RadarTrackerModule *tracker,
                                     RadarRxStats *stats);

/* True when the last poll succeeded and the last successful response is at
 * most max_age_sec old (CLOCK_MONOTONIC).  False before any response. */
#ifdef __cplusplus
extern "C"
#endif
bool RadarTrackerModule_is_fresh(RadarTrackerModule *tracker,
                                 double max_age_sec);

/* Remove tracks whose last_update is older than max_track_age_sec relative
 * to `now` (wall clock; current time when has_now is false).  Returns the
 * number of tracks removed.  The poll thread does this after every poll. */
#ifdef __cplusplus
extern "C"
#endif
size_t RadarTrackerModule_purge_stale(RadarTrackerModule *tracker,
                                      bool has_now, double now);

#endif

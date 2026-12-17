#ifndef MAIN_DISPLAY_MULTICAST_TELEMETRY_H
#define MAIN_DISPLAY_MULTICAST_TELEMETRY_H

#if !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#if !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <ctype.h>

#include <errno.h>

#include <inttypes.h>

#include <limits.h>

#include <math.h>

#include <stdbool.h>

#include <stddef.h>

#include <stdint.h>

#include <stdatomic.h>

#include <stdio.h>

#include <stdlib.h>

#include <string.h>

#include <arpa/inet.h>

#include <netdb.h>

#include <netinet/in.h>

#include <net/if.h>

#include <pthread.h>

#include <sys/ioctl.h>

#include <sys/socket.h>

#include <sys/time.h>

#include <time.h>

#include <unistd.h>

#define MT_INVALID_SOCKET (-1)

#define mt_close_socket close

#define MT_TRANSPORT_MAGIC UINT32_C(0x4c435531)

#define MT_TRANSPORT_HEADER_LEN 24U

#define MT_UMC_MAGIC UINT32_C(0x554d4331)

#define MT_UMC_HEADER_LEN 26U

#define MT_DEFAULT_CAMERA_GROUP "239.255.2.4"

#define MT_DEFAULT_CAMERA_PORT 50104

#define MT_DEFAULT_DRIVE_GROUP "239.255.0.1"

#define MT_DEFAULT_DRIVE_PORT 50100

#define MT_DEFAULT_IMU_GROUP "239.255.0.2"

#define MT_DEFAULT_IMU_PORT 50000

#define MT_DEFAULT_WCS_GROUP "239.255.2.7"

#define MT_DEFAULT_WCS_PORT 50107

#define MT_DEFAULT_WCS_STALENESS_MS 2000

#define MT_DEFAULT_CCE_GROUP "239.255.0.8"

#define MT_DEFAULT_CCE_PORT 50108

#define MT_DEFAULT_CCE_STALENESS_MS 2000

#define MT_CONTINUOUS_SCHEMA_V2 2

#define MT_CONTINUOUS_SCHEMA_V3 3

#define MT_CONTINUOUS_COMPLETED_CACHE_LIMIT 4U

#define MT_RECEIVE_BUFFER_SIZE 65535U

#define MT_MAX_JSON_DEPTH 512U

#define MT_PUBLISH_SOURCE "main_display_tracker_tx"

#define MT_THREAD_RETURN void *

typedef int MtSocket;

typedef pthread_mutex_t MtMutex;

typedef pthread_t MtThread;

typedef atomic_bool MtStopFlag;

typedef enum MtJsonType {
    MT_JSON_NULL, MT_JSON_BOOL, MT_JSON_NUMBER, MT_JSON_STRING,
    MT_JSON_ARRAY, MT_JSON_OBJECT
} MtJsonType;

typedef struct MtJson MtJson;

typedef struct MtJsonMember {
    char *key;
    MtJson *value;
} MtJsonMember;

struct MtJson {
    MtJsonType type;
    union {
        bool boolean;
        char *text;
        struct { MtJson **items; size_t count, capacity; } array;
        struct { MtJsonMember *items; size_t count, capacity; } object;
    } as;
};

typedef struct MtParser {
    const unsigned char *cursor;
    const unsigned char *end;
    unsigned int depth;
} MtParser;

typedef struct MtBuffer {
    char *data;
    size_t length, capacity;
    bool failed;
} MtBuffer;

typedef struct MtValue {
    bool present;
    MtJson *json;
} MtValue;

typedef struct TelemetrySnapshot {
    double pan_deg, tilt_deg, updated_ms;
} TelemetrySnapshot;

typedef struct DriveAxisStateSnapshot {
    int has_motion_params;
    double velocity, accel, decel, target_deg, target_pos, last_update_ms;
} DriveAxisStateSnapshot;

typedef struct TrackerTelemetrySnapshot {
    bool active;
    int camera_id, track_cam_id, track_mode, track_type, detection_mode;
    int tracker_ret_x, tracker_ret_y, tracker_bb_w, tracker_bb_h;
    int tracker_pan_err, tracker_tilt_err;
    double pan_deg, tilt_deg, tracker_pan_offset_deg, tracker_tilt_offset_deg;
    int thermal_ret_x, thermal_ret_y;
    double thermal_fov_deg;
    int low_light_ret_x, low_light_ret_y;
    double low_light_fov_deg;
    int day_ret_x, day_ret_y;
    double day_fov_deg, lrf_range_m, updated_ms;
    int64_t owl_timestamp_us, owl_rx_wallclock_us, owl_tx_wallclock_us;
    int64_t camera_timestamp_us, camera_source_sequence;
    bool camera_source_sequence_synthetic;
    int64_t owl_packet_sequence;
    MtValue owl_boot_id, source_event_id;
    int64_t camera_to_owl_raw_offset_us, camera_to_owl_min_offset_us;
    int64_t camera_to_owl_excess_delay_us;
    double camera_clock_drift_ppm;
    int64_t tracker_time_us, trk_latency_us;
    MtValue tracker_valid, tracker_status, tracker_age_ms, tracker_frame_id;
    MtValue tracker_confidence, tracker_camera_id, tracker_camera_key;
    MtValue tracker_hfov_deg, tracker_vfov_deg, tracker_pixel_dx, tracker_pixel_dy;
    MtValue tracker_raw_pan_offset_deg, tracker_raw_tilt_offset_deg;
    MtValue tracker_publish_reason;
    bool camera_timestamp_parse_valid, camera_timestamp_range_valid;
    bool camera_timestamp_clock_valid, timestamp_sequence_valid;
} TrackerTelemetrySnapshot;

typedef struct WcsStatusSnapshot {
    char *system_condition, *system_reason, *control_slew_source;
    char *control_tracker_mode, *control_tracking_status, *control_tracker_profile;
    bool control_tracker_enabled;
    char *control_tracker_reason;
    bool control_motion_permitted, control_estop_active;
    MtJson *links, *axes, *payload;
    double updated_ms;
} WcsStatusSnapshot;

typedef struct CceTierAvailability {
    int left_bcu_count, right_bcu_count, left_article_count, right_article_count;
} CceTierAvailability;

typedef struct CceStatusSnapshot {
    CceTierAvailability first_tier, second_tier;
    MtJson *station_states;
    char *selected_article_location, *selected_article_status;
    char *fcs_requested_mode, *fcs_confirmed_mode;
    bool bcu_request, article_available, article_active, article_ready, bcu_available;
    double updated_ms;
    MtJson *payload;
} CceStatusSnapshot;

typedef void (*MtTrackerSnapshotCallback)(
    const TrackerTelemetrySnapshot *snapshot,
    int64_t md_rx_wallclock_us,
    int64_t md_rx_monotonic_us,
    void *user_data);

/* Default staleness used by the IMU/drive freshness helpers when the caller
 * passes staleness_ms <= 0 (the camera receiver uses its configured value). */
#define MT_DEFAULT_DIAG_STALENESS_MS 1000

#define MT_STATS_ERROR_LEN 128U

/* Per-receiver diagnostic counters (camera, IMU, drive). All times are on the
 * mt_now_ms() clock (wall clock, milliseconds since the Unix epoch). Copied
 * out under the receiver mutex by mt_*_get_stats(). */
typedef struct MtReceiverStats {
    uint64_t rx_count;        /* datagrams handed to the decoder (thread or *_process_datagram) */
    uint64_t accepted_count;  /* datagrams that updated the snapshot */
    uint64_t ignored_count;   /* decoded JSON objects that were not applicable
                                 (wrong type/axis, own publish source, incomplete segment bundle) */
    uint64_t parse_errors;    /* framing / JSON decode failures (not a JSON object) */
    uint64_t recv_errors;     /* recvfrom() failures other than timeout/EINTR */
    double last_rx_ms;        /* time of last datagram, 0 if none */
    double last_accept_ms;    /* time of last accepted datagram, 0 if none */
    bool socket_ok;           /* socket open, bound and multicast group joined */
    bool running;             /* receive thread running */
    char last_error[MT_STATS_ERROR_LEN]; /* last error/warning text, "" if none */
    /* Same events on mt_monotonic_ms() (CLOCK_MONOTONIC), immune to wall
     * clock steps (NTP/GPS/host resync); use these for freshness. 0 if none. */
    double last_rx_monotonic_ms;
    double last_accept_monotonic_ms;
} MtReceiverStats;

typedef struct MtReceiverBase {
    MtSocket socket_fd;
    MtThread thread;
    MtMutex mutex;
    MtStopFlag stop_requested;
    bool thread_valid;
    char *group_addr;
    int port;
    char *iface;
    bool initialized;         /* mutex valid, resources owned; cleared by dispose */
    MtReceiverStats stats;    /* guarded by mutex */
} MtReceiverBase;

typedef struct MtContinuousSegment {
    char *name;
    MtJson *body;
} MtContinuousSegment;

typedef struct MtCompletedBundle {
    int axis;
    int64_t sequence;
    int64_t segment_count, schema_version;
    bool schema_present;
    size_t count;
    MtContinuousSegment *segments;
    MtJson *merged;
    struct MtCompletedBundle *next;
} MtCompletedBundle;

typedef struct MtPendingBundle {
    int axis;
    int64_t sequence;
    int64_t segment_count, schema_version;
    bool schema_present;
    size_t count;
    MtContinuousSegment *segments;
    struct MtPendingBundle *next;
} MtPendingBundle;

typedef struct DriveMulticastTelemetryReceiver {
    MtReceiverBase base;
    int axis_tilt, axis_pan;
    TelemetrySnapshot snapshot;
    DriveAxisStateSnapshot pan_axis_state, tilt_axis_state;
    MtPendingBundle *pending;
    MtCompletedBundle *completed;
} DriveMulticastTelemetryReceiver;

typedef struct CameraMulticastTelemetryReceiver {
    MtReceiverBase base;
    int staleness_ms;
    bool ignore_publish_source;
    TrackerTelemetrySnapshot snapshot;
    MtTrackerSnapshotCallback callback;
    void *callback_user_data;
} CameraMulticastTelemetryReceiver;

typedef struct ImuMulticastReceiver {
    MtReceiverBase base;
    MtJson *payload;
    double updated_ms;
} ImuMulticastReceiver;

typedef struct WcsStatusMulticastReceiver {
    MtReceiverBase base;
    int staleness_ms;
    WcsStatusSnapshot snapshot;
} WcsStatusMulticastReceiver;

typedef struct CceStatusMulticastReceiver {
    MtReceiverBase base;
    int staleness_ms;
    CceStatusSnapshot snapshot;
} CceStatusMulticastReceiver;

typedef void *(*MtThreadEntry)(void *);

#ifdef __cplusplus
extern "C"
#endif
void mt_json_free(MtJson *v);

#ifdef __cplusplus
extern "C"
#endif
char *mt_json_stringify(const MtJson *value);

#ifdef __cplusplus
extern "C"
#endif
void mt_telemetry_snapshot_init(TelemetrySnapshot *s);

#ifdef __cplusplus
extern "C"
#endif
void mt_drive_axis_state_snapshot_init(DriveAxisStateSnapshot *s);

#ifdef __cplusplus
extern "C"
#endif
void mt_tracker_snapshot_init(TrackerTelemetrySnapshot *s);

#ifdef __cplusplus
extern "C"
#endif
void mt_tracker_snapshot_free(TrackerTelemetrySnapshot *s);

#ifdef __cplusplus
extern "C"
#endif
void mt_wcs_snapshot_free(WcsStatusSnapshot *s);

#ifdef __cplusplus
extern "C"
#endif
void mt_cce_snapshot_free(CceStatusSnapshot *s);

#ifdef __cplusplus
extern "C"
#endif
void mt_drive_process_datagram(DriveMulticastTelemetryReceiver *r, const unsigned char *data, size_t length);

#ifdef __cplusplus
extern "C"
#endif
int mt_drive_init(DriveMulticastTelemetryReceiver *r, const char *group, int port,
                 int axis_tilt, int axis_pan, const char *iface);

#ifdef __cplusplus
extern "C"
#endif
int mt_drive_start(DriveMulticastTelemetryReceiver *r);

#ifdef __cplusplus
extern "C"
#endif
void mt_drive_stop(DriveMulticastTelemetryReceiver *r);

#ifdef __cplusplus
extern "C"
#endif
void mt_drive_get_snapshot(DriveMulticastTelemetryReceiver *r, TelemetrySnapshot *out);

#ifdef __cplusplus
extern "C"
#endif
void mt_drive_get_axis_states(DriveMulticastTelemetryReceiver *r,
                              DriveAxisStateSnapshot *pan, DriveAxisStateSnapshot *tilt);

#ifdef __cplusplus
extern "C"
#endif
char *mt_drive_axis_state_as_json(const DriveAxisStateSnapshot *state);

#ifdef __cplusplus
extern "C"
#endif
void mt_drive_dispose(DriveMulticastTelemetryReceiver *r);

#ifdef __cplusplus
extern "C"
#endif
void mt_camera_process_datagram(CameraMulticastTelemetryReceiver *r, const unsigned char *data, size_t length);

#ifdef __cplusplus
extern "C"
#endif
int mt_camera_init(CameraMulticastTelemetryReceiver *r, const char *group, int port,
                   int staleness_ms, const char *iface, bool ignore_publish_source,
                   MtTrackerSnapshotCallback callback, void *user_data);

#ifdef __cplusplus
extern "C"
#endif
int mt_camera_start(CameraMulticastTelemetryReceiver *r);

#ifdef __cplusplus
extern "C"
#endif
void mt_camera_stop(CameraMulticastTelemetryReceiver *r);

#ifdef __cplusplus
extern "C"
#endif
void mt_camera_get_snapshot(CameraMulticastTelemetryReceiver *r, TrackerTelemetrySnapshot *out);

#ifdef __cplusplus
extern "C"
#endif
void mt_camera_dispose(CameraMulticastTelemetryReceiver *r);

#ifdef __cplusplus
extern "C"
#endif
void mt_imu_process_datagram(ImuMulticastReceiver *r, const unsigned char *data, size_t length);

#ifdef __cplusplus
extern "C"
#endif
int mt_imu_init(ImuMulticastReceiver *r, const char *group, int port, const char *iface);

#ifdef __cplusplus
extern "C"
#endif
int mt_imu_start(ImuMulticastReceiver *r);

#ifdef __cplusplus
extern "C"
#endif
void mt_imu_stop(ImuMulticastReceiver *r);

#ifdef __cplusplus
extern "C"
#endif
MtJson *mt_imu_get_snapshot(ImuMulticastReceiver *r);

#ifdef __cplusplus
extern "C"
#endif
void mt_imu_dispose(ImuMulticastReceiver *r);

#ifdef __cplusplus
extern "C"
#endif
void mt_wcs_snapshot_init(WcsStatusSnapshot *s);

#ifdef __cplusplus
extern "C"
#endif
bool mt_wcs_snapshot_is_fresh(const WcsStatusSnapshot *s, bool has_now_ms,
                              double now_ms, int staleness_ms);

#ifdef __cplusplus
extern "C"
#endif
void mt_wcs_process_datagram(WcsStatusMulticastReceiver *r, const unsigned char *data, size_t length);

#ifdef __cplusplus
extern "C"
#endif
int mt_wcs_init(WcsStatusMulticastReceiver *r, const char *group, int port,
                const char *iface, int staleness_ms);

#ifdef __cplusplus
extern "C"
#endif
int mt_wcs_start(WcsStatusMulticastReceiver *r);

#ifdef __cplusplus
extern "C"
#endif
void mt_wcs_stop(WcsStatusMulticastReceiver *r);

#ifdef __cplusplus
extern "C"
#endif
void mt_wcs_get_snapshot(WcsStatusMulticastReceiver *r, WcsStatusSnapshot *out);

#ifdef __cplusplus
extern "C"
#endif
bool mt_wcs_is_link_ok(WcsStatusMulticastReceiver *r, bool has_now_ms, double now_ms);

#ifdef __cplusplus
extern "C"
#endif
void mt_wcs_dispose(WcsStatusMulticastReceiver *r);

#ifdef __cplusplus
extern "C"
#endif
void mt_cce_snapshot_init(CceStatusSnapshot *s);

#ifdef __cplusplus
extern "C"
#endif
bool mt_cce_snapshot_is_fresh(const CceStatusSnapshot *s, bool has_now_ms,
                              double now_ms, int staleness_ms);

#ifdef __cplusplus
extern "C"
#endif
void mt_cce_process_datagram(CceStatusMulticastReceiver *r, const unsigned char *data, size_t length);

#ifdef __cplusplus
extern "C"
#endif
int mt_cce_init(CceStatusMulticastReceiver *r, const char *group, int port,
                const char *iface, int staleness_ms);

#ifdef __cplusplus
extern "C"
#endif
int mt_cce_start(CceStatusMulticastReceiver *r);

#ifdef __cplusplus
extern "C"
#endif
void mt_cce_stop(CceStatusMulticastReceiver *r);

#ifdef __cplusplus
extern "C"
#endif
void mt_cce_get_snapshot(CceStatusMulticastReceiver *r, CceStatusSnapshot *out);

#ifdef __cplusplus
extern "C"
#endif
bool mt_cce_is_link_ok(CceStatusMulticastReceiver *r, bool has_now_ms, double now_ms);

#ifdef __cplusplus
extern "C"
#endif
void mt_cce_dispose(CceStatusMulticastReceiver *r);

#ifdef __cplusplus
extern "C"
#endif
void mt_cce_tier_as_json(const CceTierAvailability *tier, char *buffer, size_t capacity);

/* ---- Diagnostics API (camera / IMU / drive receivers; read-only) ---------- */

#ifdef __cplusplus
extern "C" {
#endif

/* Current time on the same clock as every updated_ms / last_update_ms /
 * MtReceiverStats time field: CLOCK_REALTIME wall clock, in milliseconds
 * (fractional) since the Unix epoch -- identical to Python time.time()*1000.
 * Note: being a wall clock it can jump if the system time is stepped. */
double mt_now_ms(void);

/* CLOCK_MONOTONIC in milliseconds: the clock of the *_monotonic_ms stats. */
double mt_monotonic_ms(void);

/* True when updated_ms > 0 and (now - updated_ms) <= staleness_ms.
 * now = now_ms if has_now_ms, else mt_now_ms(). staleness_ms <= 0 uses
 * MT_DEFAULT_DIAG_STALENESS_MS. Usable on any previously copied snapshot. */
bool mt_updated_ms_is_fresh(double updated_ms, int staleness_ms, bool has_now_ms, double now_ms);

/* Freshness of the receiver's latest snapshot (read under the mutex).
 * Camera: staleness_ms <= 0 uses the receiver's configured staleness_ms.
 * IMU/drive: staleness_ms <= 0 uses MT_DEFAULT_DIAG_STALENESS_MS.
 * Drive freshness is based on TelemetrySnapshot.updated_ms (either axis).
 * Returns false for NULL or uninitialized receivers. */
bool mt_camera_is_fresh(CameraMulticastTelemetryReceiver *r, int staleness_ms,
                        bool has_now_ms, double now_ms);
bool mt_imu_is_fresh(ImuMulticastReceiver *r, int staleness_ms,
                     bool has_now_ms, double now_ms);
bool mt_drive_is_fresh(DriveMulticastTelemetryReceiver *r, int staleness_ms,
                       bool has_now_ms, double now_ms);

/* Copy the receiver statistics (under the mutex). Safe to call on a receiver
 * whose init failed: then socket_ok/running are false and last_error holds the
 * failure reason. A NULL receiver yields an all-zero struct. */
void mt_camera_get_stats(CameraMulticastTelemetryReceiver *r, MtReceiverStats *out);
void mt_imu_get_stats(ImuMulticastReceiver *r, MtReceiverStats *out);
void mt_drive_get_stats(DriveMulticastTelemetryReceiver *r, MtReceiverStats *out);

/* Like mt_imu_get_snapshot() (caller frees with mt_json_free) but also returns
 * the last update time (mt_now_ms() clock, 0 if never updated) taken under the
 * same lock. updated_ms_out may be NULL. */
MtJson *mt_imu_get_snapshot_ex(ImuMulticastReceiver *r, double *updated_ms_out);

/* Read helpers for MtJson trees returned by the getters. mt_json_object_get
 * returns a borrowed pointer (NULL if obj is not an object or key absent).
 * mt_json_as_double converts a JSON number or numeric string. */
const MtJson *mt_json_object_get(const MtJson *obj, const char *key);
bool mt_json_as_double(const MtJson *v, double *out);

#ifdef __cplusplus
}
#endif

#endif

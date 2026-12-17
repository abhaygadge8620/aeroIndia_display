#ifndef MAIN_DISPLAY_TELEMETRY_STRUCTS_H
#define MAIN_DISPLAY_TELEMETRY_STRUCTS_H

#include <stdio.h>

#include <stdbool.h>

#include <stddef.h>

#include <stdint.h>

typedef struct
{
    int telemetry_version;

    int lrf_range_m;

    int thermal_reticle_x;
    int thermal_reticle_y;
    int thermal_fov_index;
    double thermal_fov_deg;
    bool thermal_nuc_cap;

    int low_light_reticle_x;
    int low_light_reticle_y;
    int low_light_fov_index;
    double low_light_fov_deg;

    int day_reticle_x;
    int day_reticle_y;
    int day_fov_index;
    double day_fov_deg;

    bool tracker_enabled;
    int tracker_x;
    int tracker_y;
    int tracker_width;
    int tracker_height;
    int tracker_pan_error;
    int tracker_tilt_error;

    double pan_deg;
    double tilt_deg;
    double tracker_pan_offset_deg;
    double tracker_tilt_offset_deg;

    double system_temp_c;

    double gps_latitude;
    const char *gps_lat_dir;
    double gps_longitude;
    const char *gps_long_dir;
    double gps_altitude_m;
    int gps_satellites;
    int gps_quality;

    const char *power_low_light_cam;
    const char *power_day_cam;
    const char *power_thermal_cam;
    const char *power_plcb;
    const char *power_lrf;

    int total_power_w;

} TelemetryData;

#ifdef __cplusplus
extern "C"
#endif
bool telemetry_data_as_json(
    const TelemetryData *data,
    FILE *output);

/* =====================================================================
 * Additions.
 *
 * Conventions for every structure below:
 *   *_init(x)            zero/neutral defaults (never fails for non-NULL)
 *   *_validate(x,e,cap)  true when finite / in plausible range / required
 *                        strings present; otherwise the first problem is
 *                        written to e ("field: reason") and false returned
 *   *_to_json(x,buf,cap) compact JSON, snprintf semantics: returns the
 *                        length the full text needs (excluding NUL); the
 *                        output is complete iff return < cap.  Returns 0
 *                        for NULL x.  Non-finite numbers are written as
 *                        null so the output is always strict JSON.
 *   *_from_json(t,n,x)   parse the object produced by *_to_json (fields
 *                        may be in any order, unknown keys are ignored,
 *                        missing keys keep *_init defaults); false on
 *                        malformed JSON or wrongly typed fields.
 * These are passive data helpers: nothing here opens sockets or drives
 * hardware.
 * ===================================================================== */

#define TELEMETRY_TRANSPORT_MAGIC 0x4C435531u      /* "LCU1" */
#define TELEMETRY_TRANSPORT_VERSION 1u
#define TELEMETRY_TRANSPORT_MAX_DATAGRAM 1400u
#define TELEMETRY_TRANSPORT_HEADER_LEN 24u

/* telemetry.h TelemetryMode_t */
typedef enum
{
    TELEMETRY_MODE_ONCE = 0,
    TELEMETRY_MODE_PERIODIC = 1,
    TELEMETRY_MODE_CONTINUOUS = 2
} TelemetryMode;

/* TransportDatagramHeader: 24 bytes big-endian before the JSON payload. */
typedef struct
{
    uint32_t magic;
    uint16_t version;
    uint16_t topic_id;
    uint32_t seq;
    uint64_t timestamp_ms;
    uint32_t payload_len;
} TelemetryTransportHeader;

/* DriveAxisState (drive_state.h) as found in status/ack payloads. */
typedef struct
{
    bool has_motion_params;
    double velocity;
    double accel;
    double decel;
    double target_deg;
    double target_pos;
    uint32_t last_update_ms;
} TelemetryDriveAxisState;

/* FaultStatus_t (drive_feedback.h) decoded fault bits. */
typedef struct
{
    uint16_t raw_code;
    bool short_circuit;
    bool system_ok;
    bool rated_current;
    bool over_temp;
    bool over_volt;
    bool under_volt;
    bool motion_error;
    bool drive_disable;
    bool eeprom_error;
    bool commutation_err;
    bool lock_rotor;
    bool emergency_err;
    bool command_error;
    bool motion_complete;
} TelemetryDriveFaultStatus;

/* TelemetryPeriodicEvent body (per axis). */
typedef struct
{
    int axis;
    bool drive_connected;
    double motor_current;
    double dc_bus;
    TelemetryDriveFaultStatus fault;  /* fault_raw + fault_bits */
} TelemetryDrivePeriodic;

/* TelemetryContinuousPayload (per axis). */
typedef struct
{
    int axis;
    double actual_pos_mm;
    bool has_angle_feedback;
    double angle_feedback;            /* raw, degrees * 100 */
    char angle_feedback_register[64]; /* optional, "" when absent */
    bool has_pos_mm;
    double pos_mm;                    /* legacy fallback */
    double rpm;
    uint16_t io_status;
} TelemetryDriveContinuous;

/* TelemetryOncePayload (per axis). */
typedef struct
{
    int axis;
    uint16_t version;
    uint16_t revision;
    uint16_t release;
} TelemetryDriveOnce;

/* TelemetryDioPeriodic/ContinuousEvent body. */
typedef struct
{
    bool dio_connected;
    uint16_t di_bits;
    uint16_t do_bits;
} TelemetryDioStatus;

/* Attitude merged from IMU nav_para1.euler_deg / pure_ins.angles_deg
 * (multicast_telemetry.py keys roll/pitch/heading). */
typedef struct
{
    bool valid;
    double roll_deg;     /* [-180, 180] */
    double pitch_deg;    /* [-90, 90]   */
    double heading_deg;  /* [0, 360]    */
} TelemetryImuAttitude;

/* GPS fix merged from nav_para1.wgs84 / gps_para (lat/lon/cog/sog). */
typedef struct
{
    bool valid;
    double lat_deg;      /* WGS84, north positive */
    double lon_deg;      /* WGS84, east positive  */
    bool has_alt;
    double alt_m;
    bool has_cog;
    double cog_deg;      /* [0, 360] */
    bool has_sog;
    double sog_kn;       /* >= 0 */
} TelemetryGpsFix;

#ifdef __cplusplus
extern "C" {
#endif

/* ---- TelemetryData (camera telemetry, telemetry_structs.py) ---- */
/* Defaults: zeros, "N"/"E" directions, every power field "OFF". */
void telemetry_data_init(TelemetryData *data);
/* Finite numbers, fov in [0,180], lat/lon magnitudes, satellites 0..255,
 * quality 0..9, dirs N/S and E/W, power fields ON/OFF (non-NULL). */
bool telemetry_data_validate(const TelemetryData *data, char *error,
                             size_t capacity);
/* Same text as telemetry_data_as_json() (pretty, trailing newline). */
size_t telemetry_data_to_json(const TelemetryData *data, char *buffer,
                              size_t capacity);
/* String fields are set to static literals ("N","S","E","W","ON","OFF");
 * any other value is rejected. */
bool telemetry_data_from_json(const char *json, size_t length,
                              TelemetryData *data);

/* ---- Transport header ---- */
void telemetry_transport_header_init(TelemetryTransportHeader *header);
bool telemetry_transport_header_validate(
    const TelemetryTransportHeader *header, char *error, size_t capacity);
/* Decode 24 big-endian bytes; false if length < 24. */
bool telemetry_transport_header_decode(const void *bytes, size_t length,
                                       TelemetryTransportHeader *header);
/* Encode to 24 big-endian bytes; false if capacity < 24. */
bool telemetry_transport_header_encode(
    const TelemetryTransportHeader *header, void *bytes, size_t capacity);
size_t telemetry_transport_header_to_json(
    const TelemetryTransportHeader *header, char *buffer, size_t capacity);

/* ---- Drive axis state ---- */
void telemetry_drive_axis_state_init(TelemetryDriveAxisState *state);
bool telemetry_drive_axis_state_validate(const TelemetryDriveAxisState *state,
                                         char *error, size_t capacity);
size_t telemetry_drive_axis_state_to_json(const TelemetryDriveAxisState *state,
                                          char *buffer, size_t capacity);
bool telemetry_drive_axis_state_from_json(const char *json, size_t length,
                                          TelemetryDriveAxisState *state);

/* ---- Drive fault status ---- */
void telemetry_drive_fault_status_init(TelemetryDriveFaultStatus *fault);
size_t telemetry_drive_fault_status_to_json(
    const TelemetryDriveFaultStatus *fault, char *buffer, size_t capacity);

/* ---- Drive periodic ---- */
void telemetry_drive_periodic_init(TelemetryDrivePeriodic *periodic);
bool telemetry_drive_periodic_validate(const TelemetryDrivePeriodic *periodic,
                                       char *error, size_t capacity);
size_t telemetry_drive_periodic_to_json(const TelemetryDrivePeriodic *periodic,
                                        char *buffer, size_t capacity);
bool telemetry_drive_periodic_from_json(const char *json, size_t length,
                                        TelemetryDrivePeriodic *periodic);

/* ---- Drive continuous ---- */
void telemetry_drive_continuous_init(TelemetryDriveContinuous *continuous);
bool telemetry_drive_continuous_validate(
    const TelemetryDriveContinuous *continuous, char *error, size_t capacity);
size_t telemetry_drive_continuous_to_json(
    const TelemetryDriveContinuous *continuous, char *buffer, size_t capacity);
bool telemetry_drive_continuous_from_json(const char *json, size_t length,
                                          TelemetryDriveContinuous *continuous);
/* Degrees from angle_feedback (/100), else pos_mm; false if neither. */
bool telemetry_drive_continuous_angle_deg(
    const TelemetryDriveContinuous *continuous, double *degrees);

/* ---- Drive once ---- */
void telemetry_drive_once_init(TelemetryDriveOnce *once);
bool telemetry_drive_once_validate(const TelemetryDriveOnce *once,
                                   char *error, size_t capacity);
size_t telemetry_drive_once_to_json(const TelemetryDriveOnce *once,
                                    char *buffer, size_t capacity);

/* ---- Digital I/O status ---- */
void telemetry_dio_status_init(TelemetryDioStatus *status);
size_t telemetry_dio_status_to_json(const TelemetryDioStatus *status,
                                    char *buffer, size_t capacity);
bool telemetry_dio_status_from_json(const char *json, size_t length,
                                    TelemetryDioStatus *status);

/* ---- IMU attitude ---- */
void telemetry_imu_attitude_init(TelemetryImuAttitude *attitude);
bool telemetry_imu_attitude_validate(const TelemetryImuAttitude *attitude,
                                     char *error, size_t capacity);
size_t telemetry_imu_attitude_to_json(const TelemetryImuAttitude *attitude,
                                      char *buffer, size_t capacity);
bool telemetry_imu_attitude_from_json(const char *json, size_t length,
                                      TelemetryImuAttitude *attitude);

/* ---- GPS fix ---- */
void telemetry_gps_fix_init(TelemetryGpsFix *fix);
bool telemetry_gps_fix_validate(const TelemetryGpsFix *fix, char *error,
                                size_t capacity);
size_t telemetry_gps_fix_to_json(const TelemetryGpsFix *fix, char *buffer,
                                 size_t capacity);
bool telemetry_gps_fix_from_json(const char *json, size_t length,
                                 TelemetryGpsFix *fix);

#ifdef __cplusplus
}
#endif

#endif

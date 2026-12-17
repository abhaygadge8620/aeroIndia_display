#ifndef MAIN_DISPLAY_PANEL_IO_H
#define MAIN_DISPLAY_PANEL_IO_H

#if !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#include <stdbool.h>

#include <stddef.h>

#include <stdint.h>

#include <inttypes.h>

#include <stdio.h>

#include <stdlib.h>

#include <string.h>

#include <ctype.h>

#include <errno.h>

#include <limits.h>

#include <math.h>

#include <time.h>

#include <stdatomic.h>

#include <arpa/inet.h>

#include <netinet/in.h>

#include <pthread.h>

#include <sys/socket.h>

#include <sys/time.h>

#include <unistd.h>

#define PANEL_INVALID_SOCKET (-1)

#define panel_close_socket close

#define DEFAULT_PANEL_GROUP_ADDR "239.255.2.3"

#define DEFAULT_PANEL_PORT 50103

#define DEFAULT_PANEL_STALENESS_MS 1500

#define PANEL_RX_BUFFER_SIZE 65535U

typedef int PanelSocket;

typedef pthread_t PanelThread;

typedef struct
{
    int id;
    char *name;
    char *key;
    int value;
} PanelElementState;

typedef struct
{
    bool connected;
    char *description;
    bool has_last_rx_time_ms;
    int64_t last_rx_time_ms;
    PanelElementState *inputs_by_id;
    size_t inputs_by_id_count;
    PanelElementState *inputs_by_name;
    size_t inputs_by_name_count;
} PanelSnapshot;

typedef struct
{
    char group_addr[INET_ADDRSTRLEN];
    int port;
    char iface[INET_ADDRSTRLEN];
    int staleness_ms;
    atomic_bool stop_requested;
    bool running;
    PanelSocket rx_sock;
    PanelSocket tx_sock;
    PanelThread rx_thread;
    bool rx_thread_started;
    uint64_t seq;
    bool has_last_rx_time_ms;
    int64_t last_rx_time_ms;
    PanelElementState *inputs_by_id;
    size_t inputs_by_id_count;
    PanelElementState *inputs_by_name;
    size_t inputs_by_name_count;
    char error[256];
    pthread_mutex_t lock;
    pthread_cond_t pulse_condition;
    bool lock_initialized;
    size_t active_pulses;
    /* Receive-side diagnostics; every field below is protected by lock. */
    uint64_t rx_datagrams;
    uint64_t rx_bytes;
    uint64_t rx_snapshots;
    uint64_t rx_parse_errors;
    uint64_t rx_ignored;
    uint64_t rx_socket_errors;
    char last_error[256];
    bool has_last_error_time_ms;
    int64_t last_error_time_ms;
    bool iface_join_fallback;
    /* CLOCK_MONOTONIC ms of the last accepted snapshot (clock-step proof). */
    int64_t last_rx_monotonic_ms;
} PanelIoController;

/* Outcome of processing one received datagram. */
typedef enum
{
    PANEL_IO_INGEST_ACCEPTED = 0,     /* valid button_led_snapshot applied */
    PANEL_IO_INGEST_IGNORED,          /* valid JSON, other channel/type */
    PANEL_IO_INGEST_PARSE_ERROR,      /* not UTF-8 / not JSON / root not object */
    PANEL_IO_INGEST_NO_MEMORY,        /* allocation failed while applying */
    PANEL_IO_INGEST_INVALID_ARGUMENT  /* NULL/uninitialised controller */
} PanelIoIngestResult;

/* Copy of the receive diagnostics taken under the controller lock. */
typedef struct
{
    uint64_t rx_datagrams;      /* datagrams handed to the parser */
    uint64_t rx_bytes;          /* payload bytes of those datagrams */
    uint64_t rx_snapshots;      /* accepted button_led_snapshot payloads */
    uint64_t rx_parse_errors;   /* malformed / non-object payloads */
    uint64_t rx_ignored;        /* well-formed but other channel/type */
    uint64_t rx_socket_errors;  /* recvfrom failures other than timeout */
    bool running;
    bool connected;             /* same rule as PanelSnapshot.connected */
    bool has_last_rx_time_ms;
    int64_t last_rx_time_ms;
    int64_t age_ms;             /* now - last_rx_time_ms, -1 if never */
    int staleness_ms;
    bool iface_join_fallback;   /* iface join failed; joined on INADDR_ANY */
    size_t input_count;         /* entries in inputs_by_id */
    char last_error[256];       /* empty when no error has been recorded */
    bool has_last_error_time_ms;
    int64_t last_error_time_ms;
    /* Age of the last accepted snapshot on CLOCK_MONOTONIC, -1 if never.
     * Unaffected by wall-clock steps; prefer it for freshness. */
    int64_t age_monotonic_ms;
} PanelIoStats;

typedef enum
{
    PANEL_JSON_OBJECT,
    PANEL_JSON_ARRAY,
    PANEL_JSON_STRING,
    PANEL_JSON_NUMBER,
    PANEL_JSON_TRUE,
    PANEL_JSON_FALSE,
    PANEL_JSON_NULL
} PanelJsonType;

typedef struct
{
    PanelJsonType type;
    size_t start;
    size_t end;
    size_t first_child;
    size_t next_sibling;
    size_t child_count;
} PanelJsonToken;

typedef struct
{
    const unsigned char *text;
    size_t length;
    size_t cursor;
    PanelJsonToken *tokens;
    size_t token_count;
    size_t token_capacity;
    char error[128];
} PanelJsonParser;

typedef struct
{
    PanelIoController *controller;
    int led_id;
    int duration_ms;
    char *name;
} PanelPulseTask;

typedef struct
{
    char *data;
    size_t length;
    size_t capacity;
} PanelString;

#ifdef __cplusplus
extern "C"
#endif
bool PanelIoController_init(PanelIoController *controller,
                            const char *group_addr, int port,
                            const char *iface, int staleness_ms);

#ifdef __cplusplus
extern "C"
#endif
bool PanelIoController_init_default(PanelIoController *controller);

#ifdef __cplusplus
extern "C"
#endif
bool PanelIoController_start(PanelIoController *controller);

#ifdef __cplusplus
extern "C"
#endif
void PanelIoController_stop(PanelIoController *controller);

#ifdef __cplusplus
extern "C"
#endif
void PanelIoController_destroy(PanelIoController *controller);

#ifdef __cplusplus
extern "C"
#endif
bool PanelIoController_snapshot(PanelIoController *controller,
                                PanelSnapshot *snapshot);

#ifdef __cplusplus
extern "C"
#endif
void PanelSnapshot_destroy(PanelSnapshot *snapshot);

#ifdef __cplusplus
extern "C"
#endif
const PanelElementState *PanelSnapshot_get_by_id(const PanelSnapshot *snapshot,
                                                 int id);

#ifdef __cplusplus
extern "C"
#endif
const PanelElementState *PanelSnapshot_get_by_name(
    const PanelSnapshot *snapshot, const char *name);

/* Current value of one input from inputs_by_id, without copying the
 * snapshot; false when the id has not been received. */
#ifdef __cplusplus
extern "C"
#endif
bool PanelIoController_input_value(PanelIoController *controller, int id,
                                   int *value);

#ifdef __cplusplus
extern "C"
#endif
bool PanelIoController_set_led(PanelIoController *controller, int led_id,
                               const char *name, int value);

#ifdef __cplusplus
extern "C"
#endif
bool PanelIoController_pulse_led(PanelIoController *controller, int led_id,
                                 const char *name, int duration_ms);

/* ---- Read-only receive diagnostics (no transmit side effects) ---- */

/* Wall-clock milliseconds; same clock as last_rx_time_ms. */
#ifdef __cplusplus
extern "C"
#endif
int64_t PanelIoController_now_ms(void);

/* Process one datagram exactly as the receive thread does (counters,
 * staleness timestamp, input maps).  Useful for replay and tests. */
#ifdef __cplusplus
extern "C"
#endif
PanelIoIngestResult PanelIoController_ingest_datagram(
    PanelIoController *controller, const void *data, size_t length);

/* Milliseconds since the last accepted snapshot at now_ms, -1 if none. */
#ifdef __cplusplus
extern "C"
#endif
int64_t PanelIoController_age_ms(PanelIoController *controller,
                                 int64_t now_ms);

/* True when a snapshot was accepted and (now_ms - last) <= staleness_ms. */
#ifdef __cplusplus
extern "C"
#endif
bool PanelIoController_is_connected(PanelIoController *controller,
                                    int64_t now_ms);

/* Fill stats under the lock; connected/age evaluated at now_ms. */
#ifdef __cplusplus
extern "C"
#endif
bool PanelIoController_get_stats(PanelIoController *controller,
                                 int64_t now_ms, PanelIoStats *stats);

/* Zero the counters and clear last_error (input state is kept). */
#ifdef __cplusplus
extern "C"
#endif
void PanelIoController_reset_stats(PanelIoController *controller);

/* Copy the last recorded error; returns false when none is recorded. */
#ifdef __cplusplus
extern "C"
#endif
bool PanelIoController_last_error(PanelIoController *controller,
                                  char *buffer, size_t capacity);

#endif

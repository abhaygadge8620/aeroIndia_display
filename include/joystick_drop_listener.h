#ifndef MAIN_DISPLAY_JOYSTICK_DROP_LISTENER_H
#define MAIN_DISPLAY_JOYSTICK_DROP_LISTENER_H

#if !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#if !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <ctype.h>

#include <errno.h>

#include <inttypes.h>

#include <math.h>

#include <stdbool.h>

#include <stddef.h>

#include <stdint.h>

#include <stdio.h>

#include <stdlib.h>

#include <string.h>

#include <arpa/inet.h>

#include <netinet/in.h>

#include <pthread.h>

#include <sys/socket.h>

#include <sys/time.h>

#include <time.h>

#include <unistd.h>

#include <stdatomic.h>

#define JDL_INVALID_SOCKET (-1)

#define jdl_close_socket close

#define DEFAULT_JOYSTICK_GROUP_ADDR "239.255.2.2"

#define DEFAULT_JOYSTICK_PORT 50101

#define DEFAULT_JOYSTICK_STALENESS_MS 1500

#define JDL_MAX_JSON_DEPTH 1024U

#define JDL_RECEIVE_BUFFER_SIZE 65535U

typedef int JdlSocket;

typedef pthread_mutex_t JdlMutex;

typedef pthread_t JdlThread;

typedef atomic_bool JdlStopFlag;

typedef struct JoystickDropButton {
    char *index;
    int value;
} JoystickDropButton;

typedef struct JoystickDropSnapshot {
    bool connected;
    char *description;
    bool has_last_rx_time_ms;
    int64_t last_rx_time_ms;
    JoystickDropButton *buttons;
    size_t button_count;
    uint64_t rx_count;        /* datagrams received */
    uint64_t parse_errors;    /* datagrams without a valid "buttons" object */
} JoystickDropSnapshot;

typedef struct JoystickDropListener {
    bool enabled;
    char *group_addr;
    int port;
    char *iface;
    int staleness_ms;
    JdlStopFlag stop_requested;
    JdlMutex lock;
    JdlThread thread;
    bool thread_valid;
    JdlSocket socket_fd;
    bool has_last_rx_time_ms;
    int64_t last_rx_time_ms;
    JoystickDropButton *buttons;
    size_t button_count;
    uint64_t rx_count;
    uint64_t parse_errors;
} JoystickDropListener;

typedef enum JdlJsonType {
    JDL_JSON_OTHER,
    JDL_JSON_STRING,
    JDL_JSON_NUMBER,
    JDL_JSON_TRUE,
    JDL_JSON_FALSE,
    JDL_JSON_NULL
} JdlJsonType;

typedef struct JdlJsonValue {
    JdlJsonType type;
    char *text;
} JdlJsonValue;

typedef struct JdlJsonParser {
    const unsigned char *cursor;
    const unsigned char *end;
    unsigned int depth;
} JdlJsonParser;

typedef struct JdlStringBuilder {
    char *data;
    size_t length;
    size_t capacity;
} JdlStringBuilder;

#ifdef __cplusplus
extern "C"
#endif
JoystickDropListener *joystick_drop_listener_create(
    bool enabled,
    const char *group_addr,
    int port,
    const char *iface,
    int staleness_ms,
    char *error,
    size_t error_capacity);

#ifdef __cplusplus
extern "C"
#endif
bool joystick_drop_listener_start(JoystickDropListener *listener,
                                  char *error,
                                  size_t error_capacity);

#ifdef __cplusplus
extern "C"
#endif
void joystick_drop_listener_stop(JoystickDropListener *listener);

#ifdef __cplusplus
extern "C"
#endif
bool joystick_drop_listener_snapshot(JoystickDropListener *listener,
                                     JoystickDropSnapshot *snapshot,
                                     char *error,
                                     size_t error_capacity);

#ifdef __cplusplus
extern "C"
#endif
void joystick_drop_listener_snapshot_free(JoystickDropSnapshot *snapshot);

#ifdef __cplusplus
extern "C"
#endif
void joystick_drop_listener_destroy(JoystickDropListener *listener);

#endif

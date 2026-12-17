#ifndef MAIN_DISPLAY_OWL_MD860_INTERFACE_H
#define MAIN_DISPLAY_OWL_MD860_INTERFACE_H

#if !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#include <stdbool.h>

#include <stddef.h>

#include <stdint.h>

#include <stdio.h>

#include <stdlib.h>

#include <string.h>

#include <math.h>

#include <arpa/inet.h>

#include <fcntl.h>

#include <netdb.h>

#include <netinet/in.h>

#include <sys/socket.h>

#include <sys/time.h>

#include <termios.h>

#include <pthread.h>

#include <unistd.h>

#include <time.h>

#define OWL_INVALID_SOCKET (-1)

#define owl_socket_close close

#define OWL_HEADER_BYTE 0xCCU

#define OWL_CMD_READ 0x52U

#define OWL_CMD_WRITE 0x57U

#define OWL_MAX_DATA_LEN 1024U

#define OWL_MAX_PACKET_LEN (OWL_MAX_DATA_LEN + 9U)

#define OWL_UDP_QUEUE_MAX_PACKET 2048U

typedef int OwlSocket;

typedef struct OwlPacketNode
{
    struct OwlPacketNode *next;
    size_t length;
    uint8_t data[OWL_UDP_QUEUE_MAX_PACKET];
} OwlPacketNode;

typedef enum
{
    OWL_COMM_NONE,
    OWL_COMM_SERIAL,
    OWL_COMM_TCP,
    OWL_COMM_UDP
} OwlCommKind;

typedef bool (*OwlCommSendFn)(void *context, const uint8_t *packet,
                              size_t length);

typedef size_t (*OwlCommReceiveFn)(void *context, uint8_t *packet,
                                   size_t capacity);

typedef void (*OwlCommCloseFn)(void *context);

typedef struct
{
    OwlCommKind kind;
    bool connected;
    OwlSocket socket;
    int serial_fd;
    struct sockaddr_in target;
    uint8_t receive_buffer[OWL_MAX_PACKET_LEN];
    size_t receive_length;
    char error[256];
    void *custom_context;
    OwlCommSendFn custom_send;
    OwlCommReceiveFn custom_receive;
    OwlCommCloseFn custom_close;
    volatile bool listeners_running;
    bool receiver_started;
    bool telemetry_started;
    OwlPacketNode *queue_head;
    OwlPacketNode *queue_tail;
    size_t queue_count;
    pthread_t receiver_thread;
    pthread_t telemetry_thread;
    pthread_mutex_t queue_lock;
    bool queue_lock_initialized;
} OwlComm;

typedef struct IPCChannel
{
    void *api;
    void *context;
    bool owns_context;
    char last_error[256];
} IPCChannel;

typedef struct IPCSocket IPCSocket;

typedef struct
{
    OwlComm *comm;
    OwlComm telemetry_comm;
    bool has_telemetry_comm;
} OwlMD860Controller;

typedef struct
{
    bool valid;
    bool too_short;
    char error[32];
    uint8_t header;
    uint8_t status;
    uint8_t interface_id;
    uint16_t address;
    uint16_t message_length;
    uint16_t crc;
    const uint8_t *data;
    size_t data_length;
    size_t expected_length;
} OwlParsedHeader;

typedef enum
{
    OWL_VALUE_NONE,
    OWL_VALUE_BOOLEAN,
    OWL_VALUE_INTEGER,
    OWL_VALUE_FLOAT,
    OWL_VALUE_STRING,
    OWL_VALUE_BYTES,
    OWL_VALUE_TUPLE,
    OWL_VALUE_TRACKER_STATUS
} OwlValueType;

typedef struct
{
    OwlValueType type;
    bool boolean;
    int64_t integer;
    double real;
    char text[96];
    uint8_t bytes[OWL_MAX_PACKET_LEN];
    size_t length;
    int64_t tuple[4];
    double tuple_real[4];
    size_t tuple_length;
    int64_t tracker_cam_id;
    int64_t tracker_x;
    int64_t tracker_y;
    char tracker_mode[8];
} OwlValue;

typedef struct
{
    int64_t integer;
    double real;
    bool boolean;
} OwlArgument;

typedef enum
{
    OWL_ENCODE_NONE,
    OWL_ENCODE_ONE,
    OWL_ENCODE_BYTE,
    OWL_ENCODE_BOOL,
    OWL_ENCODE_BOOL_REVERSED,
    OWL_ENCODE_BOOL_TRIPLE,
    OWL_ENCODE_U16,
    OWL_ENCODE_I16,
    OWL_ENCODE_PAIR,
    OWL_ENCODE_TRIPLE,
    OWL_ENCODE_QUAD,
    OWL_ENCODE_TRACKER_START,
    OWL_ENCODE_CONFIDENCE,
    OWL_ENCODE_QUAD_U16,
    OWL_ENCODE_TENTHS
} OwlEncode;

typedef enum
{
    OWL_DECODE_NONE,
    OWL_DECODE_STATUS_BYTE,
    OWL_DECODE_FIRST_BYTE,
    OWL_DECODE_DATA_INTEGER,
    OWL_DECODE_DATA_U16,
    OWL_DECODE_DATA_S16_100,
    OWL_DECODE_DATA_F32_LE,
    OWL_DECODE_RANGE,
    OWL_DECODE_TUPLE2,
    OWL_DECODE_TUPLE3,
    OWL_DECODE_TUPLE4,
    OWL_DECODE_CONFIDENCE,
    OWL_DECODE_TRACKER
} OwlDecode;

typedef struct
{
    const char *name;
    uint8_t interface_id;
    uint16_t address;
    bool write;
    OwlEncode encode;
    OwlDecode decode;
    const char *error_text;
} OwlCommandSpec;

typedef struct
{
    bool success;
    bool has_status;
    bool has_response;
    char status_text[48];
    uint8_t response[OWL_MAX_PACKET_LEN];
    size_t response_length;
} OwlSendResult;

#ifdef __cplusplus
extern "C"
#endif
OwlArgument OwlArgument_integer(int64_t number);

#ifdef __cplusplus
extern "C"
#endif
OwlArgument OwlArgument_float(double number);

#ifdef __cplusplus
extern "C"
#endif
OwlArgument OwlArgument_boolean(bool boolean);

#ifdef __cplusplus
extern "C"
#endif
void OwlComm_init(OwlComm *comm);

#ifdef __cplusplus
extern "C"
#endif
bool OwlComm_init_custom(OwlComm *comm, void *context,
                         OwlCommSendFn send_callback,
                         OwlCommReceiveFn receive_callback,
                         OwlCommCloseFn close_callback);

#ifdef __cplusplus
extern "C"
#endif
bool OwlSerialComm_init(OwlComm *comm, const char *port, unsigned int baudrate);

#ifdef __cplusplus
extern "C"
#endif
bool OwlTCPComm_init(OwlComm *comm, const char *ip, uint16_t port);

#ifdef __cplusplus
extern "C"
#endif
bool OwlUDPComm_init(OwlComm *comm, const char *ip, uint16_t port,
                     uint16_t local_port);

#ifdef __cplusplus
extern "C"
#endif
void OwlComm_close(OwlComm *comm);

#ifdef __cplusplus
extern "C"
#endif
bool OwlComm_is_connected(const OwlComm *comm);

#ifdef __cplusplus
extern "C"
#endif
bool OwlSerialComm_send_packet(OwlComm *comm, const uint8_t *packet,
                               size_t length);

#ifdef __cplusplus
extern "C"
#endif
size_t OwlSerialComm_receive_packet(OwlComm *comm, uint8_t *packet,
                                    size_t capacity);

#ifdef __cplusplus
extern "C"
#endif
bool OwlUDPComm_send_packet(OwlComm *comm, const uint8_t *packet,
                            size_t length);

#ifdef __cplusplus
extern "C"
#endif
size_t OwlUDPComm_receive_packet(OwlComm *comm, uint8_t *packet,
                                 size_t capacity);

#ifdef __cplusplus
extern "C"
#endif
bool OwlSerialComm_is_connected(const OwlComm *comm);

#ifdef __cplusplus
extern "C"
#endif
bool OwlTCPComm_is_connected(const OwlComm *comm);

#ifdef __cplusplus
extern "C"
#endif
bool OwlUDPComm_is_connected(const OwlComm *comm);

#ifdef __cplusplus
extern "C"
#endif
OwlParsedHeader OwlTCPComm_parse_response_header(const uint8_t *response,
                                                 size_t length);

#ifdef __cplusplus
extern "C"
#endif
OwlSendResult OwlTCPComm_send_packet(OwlComm *comm,
                                     const uint8_t *packet, size_t length);

#ifdef __cplusplus
extern "C"
#endif
uint16_t OwlProtocol_calculate_crc(const uint8_t *data, size_t length);

#ifdef __cplusplus
extern "C"
#endif
bool OwlProtocol_build_packet(char command_type, uint8_t interface_id,
                              uint16_t address, const uint8_t *data,
                              size_t data_length, uint8_t *packet,
                              size_t packet_capacity, size_t *packet_length);

#ifdef __cplusplus
extern "C"
#endif
bool OwlComm_send_packet(OwlComm *comm, const uint8_t *packet, size_t length);

#ifdef __cplusplus
extern "C"
#endif
size_t OwlComm_receive_packet(OwlComm *comm, uint8_t *packet,
                              size_t capacity);

#ifdef __cplusplus
extern "C"
#endif
bool OwlMD860Controller_init(OwlMD860Controller *controller, OwlComm *comm);

#ifdef __cplusplus
extern "C"
#endif
bool OwlMD860Controller_open(OwlMD860Controller *controller,
                             OwlComm *comm_storage, const char *mode,
                             const char *ip, uint16_t port,
                             uint16_t local_port, const char *serial_port,
                             unsigned int baudrate);

#ifdef __cplusplus
extern "C"
#endif
void OwlMD860Controller_close(OwlMD860Controller *controller);

#ifdef __cplusplus
extern "C"
#endif
OwlValue OwlMD860Controller_invoke(OwlMD860Controller *controller,
                                   const char *method,
                                   const OwlArgument *arguments,
                                   size_t argument_count);

#ifdef __cplusplus
extern "C"
#endif
bool OwlMD860Controller_check_liveliness(OwlMD860Controller *controller);

#ifdef __cplusplus
extern "C"
#endif
OwlValue OwlMD860Controller_get_datetime(OwlMD860Controller *controller);

#ifdef __cplusplus
extern "C"
#endif
const char *OwlMD860_status_text(uint8_t status);

extern bool ipc_channel_init(IPCChannel *channel, void *context);

extern IPCSocket *ipc_channel_create_publisher(IPCChannel *channel, int port);

extern bool ipc_socket_close(IPCSocket *socket);

extern bool ipc_channel_close(IPCChannel *channel);

#ifdef __cplusplus
extern "C" {
#endif
OwlValue OwlMD860Controller_lrf_single_measurement(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_lrf_start_continuous(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_lrf_stop_continuous(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_lrf_align_pointer(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_lrf_read_range(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_tracker_enable(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_tracker_read_status(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_tracker_set_box_size(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_tracker_read_box_size(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_tracker_set_mode(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_tracker_read_mode(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_tracker_set_lock(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_tracker_read_lock_mode(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_tracker_auto_target_detection(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_tracker_read_auto_detection(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_tracker_set_type(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_tracker_read_type(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_tracker_set_search_area(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_tracker_read_search_area(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_tracker_set_confidence(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_tracker_read_confidence(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_icr_mode(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_icr_mode(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_ircut_filter(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_ircut_filter(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_video_orientation(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_video_orientation(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_black_light_comp(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_black_light_comp(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_noise_reduction(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_noise_reduction(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_white_balance_mode(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_white_balance_mode(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_wdr_mode(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_wdr_mode(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_auto_exposure(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_auto_exposure(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_defog(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_defog(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_gamma_enable(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_gamma_enable(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_laser_enable(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_laser_enable(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_day_config_control(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_exposure_compensation(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_exposure_compensation_level(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_exposure_mode(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_day_zoom(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_day_focus(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_day_lens_stop(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_day_auto_focus(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_day_fov(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_day_fov(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_day_focus_type(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_day_focus_mode(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_day_focus_mode(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_day_focus_sensitivity(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_day_focus_sensitivity(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_day_dzoom_enable(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_day_dzoom_enable(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_day_dzoom(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_day_dzoom_stop(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_day_dzoom_direct(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_day_dzoom_direct(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_day_dzoom_mode(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_day_dzoom_mode(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_day_absolute_focus(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_day_absolute_focus(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_zoom(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_focus(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_lens_stop(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_autofocus(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_fov(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_fov(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_lens_stepval(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_lens_stepval(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_fov_deg(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_abs_focus(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_abs_focus(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_lens_temp(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_zoom_speed(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_zoom_speed(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_focus_speed(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_focus_speed(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_config_control(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_int_time(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_integration_time(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_video_orientation(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_video_orientation(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_video_palette(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_video_palette(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_sharpen(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_sharpen(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_noise_filter(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_noise_filter(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_do_1nuc(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_agc_type(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_agc_type(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_plateau_value(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_plateau_value(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_brightness(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_brightness(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_contrast(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_contrast(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_reticle_cord(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_reticle(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_enable_1nuc(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_enable_1nuc(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_gain_limits(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_gain_limits(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_bpr(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_bpr(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_nuc_gain(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_nuc_gain(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_nuc_offset(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_nuc_offset(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_fps(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_fps(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_nuc_routine(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_roi(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_roi(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_focal_length(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_tail_min(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_tail_min(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_tail_max(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_tail_max(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_gain(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_gain(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_itt_mean(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_itt_mean(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_unsharpmask(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_unsharp_mask(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_unsharpmask_weight(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_unsharp_mask_weight(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_manual_brightness(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_manual_brightness(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_brightness_bias(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_brightness_bias(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_agcfiltermode(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_agc_filter_mode(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_agcfiltervalue(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_agc_filter_value(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_normal_mode_th(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_normal_mode_th(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_digital_zoom(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_digital_zoom(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_roi_enhancemode(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_roi_enhance_mode(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_sleepmodeen(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_sleep_mode_en(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_systemp(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_fpatemp(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_hdsdien(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_hdsdi_en(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_digitalzoom_cont(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_digital_zoom_cont(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_columnfactor(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_column_factor(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_rowfactor(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_row_factor(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_strengthen_global(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_strengthen_global(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_strengthen_en(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_strengthen_en(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_strengthen_factor(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_strengthen_factor(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_shutter_en(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_shutter_en(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_shutter_type(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_shutter_type(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_shutter_operation(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_shutter_operation(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_thermal_tnr_filter(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_thermal_tnr_filter(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_restart(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_bist(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_pwr_ctrls_day(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_pwr_ctrls_day(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_pwr_ctrls_thermal(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_read_pwr_ctrls_lrf(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
OwlValue OwlMD860Controller_write_pwr_ctrls_lrf(OwlMD860Controller *controller, const OwlArgument *arguments, size_t argument_count);
#ifdef __cplusplus
}
#endif

#endif

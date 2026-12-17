/*
 * Native C interface for the OWL MD-860 command protocol.
 *
 * This is a single-file C API: Python classes are represented by the
 * OwlComm/OwlMD860Controller structures and controller methods by
 * OwlMD860Controller_<method> functions. No C++ or project header is needed.
 *
 * Link with ipc_Channels.c, libm, pthreads, and libdl on Linux.
 */

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include "owl_md860_interface.h"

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

extern bool ipc_channel_init(IPCChannel *channel, void *context);
extern IPCSocket *ipc_channel_create_publisher(IPCChannel *channel, int port);
extern bool ipc_socket_close(IPCSocket *socket);
extern bool ipc_channel_close(IPCChannel *channel);

void OwlComm_close(OwlComm *comm);
bool OwlComm_send_packet(OwlComm *comm, const uint8_t *packet, size_t length);
size_t OwlComm_receive_packet(OwlComm *comm, uint8_t *packet, size_t capacity);

OwlArgument OwlArgument_integer(int64_t number)
{
    OwlArgument argument;
    memset(&argument, 0, sizeof(argument));
    argument.integer = number;
    return argument;
}

OwlArgument OwlArgument_float(double number)
{
    OwlArgument argument;
    memset(&argument, 0, sizeof(argument));
    argument.real = number;
    return argument;
}

OwlArgument OwlArgument_boolean(bool boolean)
{
    OwlArgument argument;
    memset(&argument, 0, sizeof(argument));
    argument.boolean = boolean;
    return argument;
}

static OwlValue owl_value_error(const char *message)
{
    OwlValue value;
    memset(&value, 0, sizeof(value));
    value.type = OWL_VALUE_STRING;
    (void)snprintf(value.text, sizeof(value.text), "%.*s",
                   (int)sizeof(value.text) - 1,
                   message == NULL ? "ERROR" : message);
    return value;
}

static OwlValue owl_value_integer(int64_t number)
{
    OwlValue value;
    memset(&value, 0, sizeof(value));
    value.type = OWL_VALUE_INTEGER;
    value.integer = number;
    return value;
}

static OwlValue owl_value_none(void)
{
    OwlValue value;
    memset(&value, 0, sizeof(value));
    value.type = OWL_VALUE_NONE;
    return value;
}

static void owl_set_error(OwlComm *comm, const char *message)
{
    if (comm != NULL)
        (void)snprintf(comm->error, sizeof(comm->error), "%s",
                       message == NULL ? "unknown error" : message);
}

static bool owl_resolve_ipv4(const char *host, struct in_addr *address)
{
    struct addrinfo hints;
    struct addrinfo *result = NULL;
    int status;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    status = getaddrinfo(host, NULL, &hints, &result);
    if (status != 0 || result == NULL)
    {
        if (result != NULL)
            freeaddrinfo(result);
        return false;
    }
    *address = ((struct sockaddr_in *)result->ai_addr)->sin_addr;
    freeaddrinfo(result);
    return true;
}

static bool owl_socket_runtime_start(OwlComm *comm)
{
    (void)comm;
    return true;
}

static void owl_socket_runtime_stop(OwlComm *comm)
{
    (void)comm;
}

void OwlComm_init(OwlComm *comm)
{
    if (comm == NULL)
        return;
    memset(comm, 0, sizeof(*comm));
    comm->socket = OWL_INVALID_SOCKET;
    comm->serial_fd = -1;
    if (pthread_mutex_init(&comm->queue_lock, NULL) == 0)
        comm->queue_lock_initialized = true;
}

bool OwlComm_init_custom(OwlComm *comm, void *context,
                         OwlCommSendFn send_callback,
                         OwlCommReceiveFn receive_callback,
                         OwlCommCloseFn close_callback)
{
    if (comm == NULL || send_callback == NULL || receive_callback == NULL)
        return false;
    OwlComm_init(comm);
    comm->kind = OWL_COMM_NONE;
    comm->connected = true;
    comm->custom_context = context;
    comm->custom_send = send_callback;
    comm->custom_receive = receive_callback;
    comm->custom_close = close_callback;
    return true;
}

static void owl_queue_lock(OwlComm *comm)
{
    (void)pthread_mutex_lock(&comm->queue_lock);
}

static void owl_queue_unlock(OwlComm *comm)
{
    (void)pthread_mutex_unlock(&comm->queue_lock);
}

static void owl_sleep_10ms(void)
{
    {
        struct timespec delay = {0, 10000000L};
        (void)nanosleep(&delay, NULL);
    }
}

static bool owl_queue_packet(OwlComm *comm, const uint8_t *data, size_t length)
{
    OwlPacketNode *node;
    if (length > OWL_UDP_QUEUE_MAX_PACKET)
        return false;
    node = (OwlPacketNode *)malloc(sizeof(*node));
    if (node == NULL)
        return false;
    node->next = NULL;
    node->length = length;
    memcpy(node->data, data, length);
    owl_queue_lock(comm);
    if (comm->queue_tail == NULL)
        comm->queue_head = node;
    else
        comm->queue_tail->next = node;
    comm->queue_tail = node;
    ++comm->queue_count;
    owl_queue_unlock(comm);
    return true;
}

static void *owl_udp_receiver_thread(void *context)
{
    OwlComm *comm = (OwlComm *)context;
    uint8_t packet[OWL_UDP_QUEUE_MAX_PACKET];
    while (comm->listeners_running)
    {
        struct sockaddr_in sender;
        socklen_t sender_length = sizeof(sender);
        ssize_t received = recvfrom(comm->socket, packet, sizeof(packet), 0,
                                    (struct sockaddr *)&sender,
                                    &sender_length);
        if (received > 0)
        {
            if (!owl_queue_packet(comm, packet, (size_t)received))
                (void)fprintf(stderr, "[Background] UDP receive queue allocation failed.\n");
        }
        else if (comm->listeners_running)
        {
            owl_sleep_10ms();
        }
    }
    return NULL;
}

static bool owl_telemetry_frame_ready(uint8_t *buffer, size_t length,
                                      size_t *header_position)
{
    static const uint8_t header[] = {0xCCU, 0x00U, 0x00U, 0x00U, 0x04U, 0x00U};
    size_t i;
    if (length < sizeof(header))
        return false;
    for (i = 0U; i + sizeof(header) <= length; ++i)
    {
        if (memcmp(buffer + i, header, sizeof(header)) == 0)
        {
            *header_position = i;
            return true;
        }
    }
    return false;
}

static void *owl_telemetry_thread(void *context)
{
    OwlComm *comm = (OwlComm *)context;
    IPCChannel channel;
    IPCSocket *publisher;
    OwlSocket telemetry_socket;
    struct sockaddr_in address;
    uint8_t incoming[2048];
    uint8_t buffer[8192];
    size_t buffered = 0U;
    int reuse = 1;
    int broadcast = 1;
    bool channel_ready;
    memset(&channel, 0, sizeof(channel));
    channel_ready = ipc_channel_init(&channel, NULL);
    publisher = channel_ready
        ? ipc_channel_create_publisher(&channel, 5566) : NULL;
    if (!channel_ready || publisher == NULL)
    {
        (void)fprintf(stderr, "[Telemetry] IPC publisher initialization failed.\n");
        goto telemetry_done;
    }
    telemetry_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (telemetry_socket == OWL_INVALID_SOCKET)
    {
        (void)fprintf(stderr, "[Telemetry] UDP socket creation failed.\n");
        goto telemetry_done;
    }
    (void)setsockopt(telemetry_socket, SOL_SOCKET, SO_REUSEADDR,
                     (const char *)&reuse, sizeof(reuse));
    (void)setsockopt(telemetry_socket, SOL_SOCKET, SO_BROADCAST,
                     (const char *)&broadcast, sizeof(broadcast));
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons(8005U);
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(telemetry_socket, (struct sockaddr *)&address,
             sizeof(address)) != 0)
    {
        (void)fprintf(stderr, "[Telemetry] UDP bind to port 8005 failed.\n");
        owl_socket_close(telemetry_socket);
        goto telemetry_done;
    }
    {
        struct timeval timeout = {3, 0};
        (void)setsockopt(telemetry_socket, SOL_SOCKET, SO_RCVTIMEO,
                         &timeout, sizeof(timeout));
    }
    while (comm->listeners_running)
    {
        struct sockaddr_in sender;
        socklen_t sender_length = sizeof(sender);
        ssize_t received = recvfrom(telemetry_socket, incoming,
                                    sizeof(incoming), 0,
                                    (struct sockaddr *)&sender,
                                    &sender_length);
        if (received <= 0)
            continue;
        if ((size_t)received > sizeof(buffer) - buffered)
            buffered = 0U;
        memcpy(buffer + buffered, incoming, (size_t)received);
        buffered += (size_t)received;
        for (;;)
        {
            size_t header_position;
            size_t frame_end;
            if (!owl_telemetry_frame_ready(buffer, buffered, &header_position))
            {
                if (buffered > 5U)
                {
                    memmove(buffer, buffer + buffered - 5U, 5U);
                    buffered = 5U;
                }
                break;
            }
            frame_end = header_position + 176U;
            if (buffered < frame_end)
            {
                if (header_position != 0U)
                {
                    memmove(buffer, buffer + header_position,
                            buffered - header_position);
                    buffered -= header_position;
                }
                break;
            }
            /*
             * The Python TelemetryData constructor omits required dataclass
             * fields, so every otherwise complete frame follows its existing
             * parse-error path and is not published.
             */
            (void)fprintf(stderr,
                "[Telemetry] Frame parse error: TelemetryData.__init__() "
                "missing 9 required positional arguments: "
                "'low_light_reticle_x', 'low_light_reticle_y', "
                "'low_light_fov_index', 'low_light_fov_deg', 'pan_deg', "
                "'tilt_deg', 'tracker_pan_offset_deg', "
                "'tracker_tilt_offset_deg', and 'power_low_light_cam'.\n");
            memmove(buffer, buffer + frame_end, buffered - frame_end);
            buffered -= frame_end;
        }
    }
    owl_socket_close(telemetry_socket);
telemetry_done:
    if (publisher != NULL)
        (void)ipc_socket_close(publisher);
    if (channel_ready)
        (void)ipc_channel_close(&channel);
    return NULL;
}

static bool owl_start_udp_threads(OwlComm *comm)
{
    if (comm == NULL || !comm->queue_lock_initialized)
        return false;
    comm->listeners_running = true;
    if (pthread_create(&comm->receiver_thread, NULL,
                       owl_udp_receiver_thread, comm) != 0)
        return false;
    comm->receiver_started = true;
    if (pthread_create(&comm->telemetry_thread, NULL,
                       owl_telemetry_thread, comm) != 0)
    {
        return false;
    }
    comm->telemetry_started = true;
    return true;
}

static void owl_stop_udp_threads(OwlComm *comm)
{
    if (comm == NULL)
        return;
    comm->listeners_running = false;
    if (comm->receiver_started)
    {
        (void)pthread_join(comm->receiver_thread, NULL);
        comm->receiver_started = false;
    }
    if (comm->telemetry_started)
    {
        (void)pthread_join(comm->telemetry_thread, NULL);
        comm->telemetry_started = false;
    }
}

bool OwlSerialComm_init(OwlComm *comm, const char *port, unsigned int baudrate)
{
    if (comm == NULL || port == NULL)
        return false;
    OwlComm_init(comm);
    comm->kind = OWL_COMM_SERIAL;
    {
        struct termios settings;
        speed_t speed;
        switch (baudrate)
        {
        case 9600: speed = B9600; break;
        case 19200: speed = B19200; break;
        case 38400: speed = B38400; break;
        case 57600: speed = B57600; break;
        case 115200: speed = B115200; break;
        default:
            owl_set_error(comm, "Unsupported serial baud rate");
            return false;
        }
        comm->serial_fd = open(port, O_RDWR | O_NOCTTY);
        if (comm->serial_fd < 0)
        {
            owl_set_error(comm, "Unable to open serial port");
            return false;
        }
        if (tcgetattr(comm->serial_fd, &settings) != 0)
        {
            owl_set_error(comm, "Unable to read serial port settings");
            close(comm->serial_fd);
            comm->serial_fd = -1;
            return false;
        }
        cfmakeraw(&settings);
        (void)cfsetispeed(&settings, speed);
        (void)cfsetospeed(&settings, speed);
        settings.c_cflag |= (CLOCAL | CREAD);
        settings.c_cflag &= ~(PARENB | CSTOPB | CSIZE);
        settings.c_cflag |= CS8;
        settings.c_cc[VMIN] = 0;
        settings.c_cc[VTIME] = 10;
        if (tcsetattr(comm->serial_fd, TCSANOW, &settings) != 0)
        {
            owl_set_error(comm, "Unable to configure serial port");
            close(comm->serial_fd);
            comm->serial_fd = -1;
            return false;
        }
    }
    comm->connected = true;
    return true;
}

bool OwlTCPComm_init(OwlComm *comm, const char *ip, uint16_t port)
{
    struct sockaddr_in address;
    struct in_addr target_address;
    if (comm == NULL || ip == NULL)
        return false;
    OwlComm_init(comm);
    comm->kind = OWL_COMM_TCP;
    if (!owl_socket_runtime_start(comm))
        return false;
    comm->socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (comm->socket == OWL_INVALID_SOCKET)
    {
        owl_set_error(comm, "TCP socket creation failed");
        owl_socket_runtime_stop(comm);
        return false;
    }
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    if (!owl_resolve_ipv4(ip, &target_address))
    {
        owl_set_error(comm, "Unable to resolve TCP target IPv4 address");
        owl_socket_close(comm->socket);
        comm->socket = OWL_INVALID_SOCKET;
        owl_socket_runtime_stop(comm);
        return false;
    }
    address.sin_addr = target_address;
    if (connect(comm->socket, (struct sockaddr *)&address, sizeof(address)) != 0)
    {
        owl_set_error(comm, "TCP connection failed");
        owl_socket_close(comm->socket);
        comm->socket = OWL_INVALID_SOCKET;
        owl_socket_runtime_stop(comm);
        return false;
    }
    {
        struct timeval timeout = {3, 0};
        (void)setsockopt(comm->socket, SOL_SOCKET, SO_RCVTIMEO,
                         &timeout, sizeof(timeout));
    }
    comm->connected = true;
    return true;
}

bool OwlUDPComm_init(OwlComm *comm, const char *ip, uint16_t port,
                     uint16_t local_port)
{
    struct sockaddr_in local_address;
    struct in_addr target_address;
    int reuse = 1;
    if (comm == NULL || ip == NULL)
        return false;
    OwlComm_init(comm);
    comm->kind = OWL_COMM_UDP;
    if (!owl_socket_runtime_start(comm))
        return false;
    comm->socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (comm->socket == OWL_INVALID_SOCKET)
    {
        owl_set_error(comm, "UDP socket creation failed");
        owl_socket_runtime_stop(comm);
        return false;
    }
    (void)setsockopt(comm->socket, SOL_SOCKET, SO_REUSEADDR,
                     (const char *)&reuse, sizeof(reuse));
    memset(&local_address, 0, sizeof(local_address));
    local_address.sin_family = AF_INET;
    local_address.sin_port = htons(local_port);
    if (inet_pton(AF_INET, "192.168.8.1", &local_address.sin_addr) != 1 ||
        bind(comm->socket, (struct sockaddr *)&local_address,
             sizeof(local_address)) != 0)
    {
        owl_set_error(comm, "UDP local bind failed");
        owl_socket_close(comm->socket);
        comm->socket = OWL_INVALID_SOCKET;
        owl_socket_runtime_stop(comm);
        return false;
    }
    memset(&comm->target, 0, sizeof(comm->target));
    comm->target.sin_family = AF_INET;
    comm->target.sin_port = htons(port);
    if (!owl_resolve_ipv4(ip, &target_address))
    {
        owl_set_error(comm, "Unable to resolve UDP target IPv4 address");
        owl_socket_close(comm->socket);
        comm->socket = OWL_INVALID_SOCKET;
        owl_socket_runtime_stop(comm);
        return false;
    }
    comm->target.sin_addr = target_address;
    {
        struct timeval timeout = {3, 0};
        (void)setsockopt(comm->socket, SOL_SOCKET, SO_RCVTIMEO,
                         &timeout, sizeof(timeout));
    }
    comm->connected = true;
    if (!owl_start_udp_threads(comm))
    {
        owl_set_error(comm, "Unable to start UDP receive or telemetry listener");
        OwlComm_close(comm);
        return false;
    }
    return true;
}

void OwlComm_close(OwlComm *comm)
{
    OwlPacketNode *node;
    if (comm == NULL)
        return;
    if (comm->kind == OWL_COMM_NONE && comm->custom_close != NULL)
    {
        comm->custom_close(comm->custom_context);
        comm->custom_close = NULL;
    }
    if (comm->kind == OWL_COMM_UDP)
        owl_stop_udp_threads(comm);
    if (comm->serial_fd >= 0)
    {
        (void)close(comm->serial_fd);
        comm->serial_fd = -1;
    }
    if (comm->socket != OWL_INVALID_SOCKET)
    {
        (void)owl_socket_close(comm->socket);
        comm->socket = OWL_INVALID_SOCKET;
    }
    comm->connected = false;
    owl_socket_runtime_stop(comm);
    while ((node = comm->queue_head) != NULL)
    {
        comm->queue_head = node->next;
        free(node);
    }
    comm->queue_tail = NULL;
    comm->queue_count = 0U;
    if (comm->queue_lock_initialized)
    {
        (void)pthread_mutex_destroy(&comm->queue_lock);
        comm->queue_lock_initialized = false;
    }
}

bool OwlComm_is_connected(const OwlComm *comm)
{
    return comm != NULL && comm->connected;
}

bool OwlSerialComm_send_packet(OwlComm *comm, const uint8_t *packet,
                               size_t length)
{
    return comm != NULL && comm->kind == OWL_COMM_SERIAL &&
           OwlComm_send_packet(comm, packet, length);
}

size_t OwlSerialComm_receive_packet(OwlComm *comm, uint8_t *packet,
                                    size_t capacity)
{
    return comm != NULL && comm->kind == OWL_COMM_SERIAL
        ? OwlComm_receive_packet(comm, packet, capacity) : 0U;
}

bool OwlUDPComm_send_packet(OwlComm *comm, const uint8_t *packet,
                            size_t length)
{
    return comm != NULL && comm->kind == OWL_COMM_UDP &&
           OwlComm_send_packet(comm, packet, length);
}

size_t OwlUDPComm_receive_packet(OwlComm *comm, uint8_t *packet,
                                 size_t capacity)
{
    return comm != NULL && comm->kind == OWL_COMM_UDP
        ? OwlComm_receive_packet(comm, packet, capacity) : 0U;
}

bool OwlSerialComm_is_connected(const OwlComm *comm)
{
    return comm != NULL && comm->kind == OWL_COMM_SERIAL && comm->connected;
}

bool OwlTCPComm_is_connected(const OwlComm *comm)
{
    return comm != NULL && comm->kind == OWL_COMM_TCP && comm->connected;
}

bool OwlUDPComm_is_connected(const OwlComm *comm)
{
    return comm != NULL && comm->kind == OWL_COMM_UDP && comm->connected;
}

static const char *owl_status_text(uint8_t status);
uint16_t OwlProtocol_calculate_crc(const uint8_t *data, size_t length);

OwlParsedHeader OwlTCPComm_parse_response_header(const uint8_t *response,
                                                 size_t length)
{
    OwlParsedHeader parsed;
    size_t available;
    memset(&parsed, 0, sizeof(parsed));
    if (response == NULL || length < 9U)
    {
        (void)snprintf(parsed.error, sizeof(parsed.error), "%s",
                       "Incomplete packet");
        return parsed;
    }
    parsed.valid = true;
    parsed.header = response[0];
    parsed.status = response[1];
    parsed.interface_id = response[2];
    parsed.address = (uint16_t)(((uint16_t)response[3] << 8) | response[4]);
    parsed.message_length =
        (uint16_t)(((uint16_t)response[5] << 8) | response[6]);
    parsed.expected_length = 9U + (size_t)parsed.message_length;
    parsed.too_short = length < parsed.expected_length;
    available = length > 7U ? length - 7U : 0U;
    parsed.data_length = available < parsed.message_length
        ? available : parsed.message_length;
    parsed.data = response + 7U;
    parsed.crc = (uint16_t)(((uint16_t)response[length - 2U] << 8) |
                             response[length - 1U]);
    return parsed;
}

OwlSendResult OwlTCPComm_send_packet(OwlComm *comm,
                                     const uint8_t *packet, size_t length)
{
    OwlSendResult result;
    uint16_t received_crc;
    uint16_t calculated_crc;
    memset(&result, 0, sizeof(result));
    if (comm == NULL || comm->kind != OWL_COMM_TCP ||
        !OwlComm_send_packet(comm, packet, length))
        return result;
    result.response_length = OwlComm_receive_packet(comm, result.response,
                                                     sizeof(result.response));
    if (result.response_length < 4U)
    {
        result.response_length = 0U;
        return result;
    }
    received_crc = (uint16_t)(
        ((uint16_t)result.response[result.response_length - 2U] << 8) |
        result.response[result.response_length - 1U]);
    calculated_crc = OwlProtocol_calculate_crc(
        result.response, result.response_length - 2U);
    if (received_crc != calculated_crc)
    {
        result.response_length = 0U;
        return result;
    }
    if (result.response[1] < 13U)
        (void)snprintf(result.status_text, sizeof(result.status_text), "%s",
                       owl_status_text(result.response[1]));
    else
        (void)snprintf(result.status_text, sizeof(result.status_text),
                       "UNKNOWN_STATUS (0x%02X)", result.response[1]);
    result.success = true;
    result.has_status = true;
    result.has_response = true;
    return result;
}

uint16_t OwlProtocol_calculate_crc(const uint8_t *data, size_t length)
{
    uint16_t crc = 0;
    size_t index;
    unsigned int bit;
    if (data == NULL && length != 0U)
        return 0;
    for (index = 0; index < length; ++index)
    {
        crc ^= (uint16_t)((uint16_t)data[index] << 8);
        for (bit = 0; bit < 8U; ++bit)
            crc = (crc & 0x8000U) != 0U
                ? (uint16_t)((crc << 1) ^ 0x1021U)
                : (uint16_t)(crc << 1);
    }
    return crc;
}

bool OwlProtocol_build_packet(char command_type, uint8_t interface_id,
                              uint16_t address, const uint8_t *data,
                              size_t data_length, uint8_t *packet,
                              size_t packet_capacity, size_t *packet_length)
{
    uint16_t crc;
    if (packet == NULL || packet_length == NULL ||
        (data == NULL && data_length != 0U) ||
        data_length > OWL_MAX_DATA_LEN ||
        packet_capacity < data_length + 9U)
        return false;
    packet[0] = OWL_HEADER_BYTE;
    packet[1] = (command_type == 'R' || command_type == 'r')
        ? OWL_CMD_READ : OWL_CMD_WRITE;
    packet[2] = interface_id;
    packet[3] = (uint8_t)(address >> 8);
    packet[4] = (uint8_t)address;
    packet[5] = (uint8_t)(data_length >> 8);
    packet[6] = (uint8_t)data_length;
    if (data_length != 0U)
        memcpy(packet + 7, data, data_length);
    crc = OwlProtocol_calculate_crc(packet, data_length + 7U);
    packet[data_length + 7U] = (uint8_t)(crc >> 8);
    packet[data_length + 8U] = (uint8_t)crc;
    *packet_length = data_length + 9U;
    return true;
}

static bool owl_send_all(OwlComm *comm, const uint8_t *data, size_t length)
{
    size_t sent = 0;
    while (sent < length)
    {
        int count;
        if (comm->kind == OWL_COMM_SERIAL)
        {
            ssize_t written = write(comm->serial_fd, data + sent, length - sent);
            if (written <= 0)
                return false;
            count = (int)written;
        }
        else if (comm->kind == OWL_COMM_TCP)
        {
            count = (int)send(comm->socket, data + sent, length - sent, 0);
            if (count <= 0)
                return false;
        }
        else if (comm->kind == OWL_COMM_UDP)
        {
            count = (int)sendto(comm->socket, data, length, 0,
                                (const struct sockaddr *)&comm->target,
                                sizeof(comm->target));
            if (count < 0 || (size_t)count != length)
                return false;
            return true;
        }
        else
            return false;
        sent += (size_t)count;
    }
    return true;
}

static bool owl_receive_exact(OwlComm *comm, uint8_t *buffer,
                              size_t wanted, size_t *received)
{
    size_t total = 0;
    while (total < wanted)
    {
        int count;
        if (comm->kind == OWL_COMM_SERIAL)
        {
            ssize_t got = read(comm->serial_fd, buffer + total, wanted - total);
            if (got < 0)
                return false;
            count = (int)got;
            if (count == 0)
                break;
        }
        else if (comm->kind == OWL_COMM_TCP)
        {
            count = (int)recv(comm->socket, buffer + total, wanted - total, 0);
            if (count <= 0)
                return false;
        }
        else if (comm->kind == OWL_COMM_UDP)
        {
            struct sockaddr_in sender;
            socklen_t sender_length = sizeof(sender);
            count = (int)recvfrom(comm->socket, buffer, wanted, 0,
                                  (struct sockaddr *)&sender, &sender_length);
            if (count < 0)
                return false;
            total = (size_t)count;
            *received = total;
            return true;
        }
        else
            return false;
        total += (size_t)count;
    }
    *received = total;
    return true;
}

bool OwlComm_send_packet(OwlComm *comm, const uint8_t *packet, size_t length)
{
    if (comm == NULL || !comm->connected || packet == NULL)
    {
        owl_set_error(comm, "Communication endpoint is not connected");
        return false;
    }
    if (comm->kind == OWL_COMM_NONE && comm->custom_send != NULL)
    {
        if (!comm->custom_send(comm->custom_context, packet, length))
        {
            owl_set_error(comm, "Custom communication send failed");
            return false;
        }
        return true;
    }
    if (!owl_send_all(comm, packet, length))
    {
        owl_set_error(comm, "Packet send failed");
        return false;
    }
    return true;
}

size_t OwlComm_receive_packet(OwlComm *comm, uint8_t *packet,
                              size_t capacity)
{
    size_t received = 0;
    size_t wanted;
    uint8_t header[8];
    if (comm == NULL || !comm->connected || packet == NULL || capacity == 0U)
        return 0U;
    if (comm->kind == OWL_COMM_NONE && comm->custom_receive != NULL)
        return comm->custom_receive(comm->custom_context, packet, capacity);
    if (capacity < 8U)
        return 0U;
    if (comm->kind == OWL_COMM_UDP)
    {
        unsigned int wait;
        for (wait = 0U; wait < 300U; ++wait)
        {
            OwlPacketNode *node;
            owl_queue_lock(comm);
            node = comm->queue_head;
            if (node != NULL)
            {
                size_t copy_length = node->length < capacity
                    ? node->length : capacity;
                comm->queue_head = node->next;
                if (comm->queue_head == NULL)
                    comm->queue_tail = NULL;
                --comm->queue_count;
                owl_queue_unlock(comm);
                memcpy(packet, node->data, copy_length);
                free(node);
                return copy_length;
            }
            owl_queue_unlock(comm);
            owl_sleep_10ms();
        }
        owl_set_error(comm, "UDP receive timeout (queue empty)");
        return 0U;
    }
    if (comm->kind == OWL_COMM_SERIAL && capacity > 1024U)
        capacity = 1024U;
    if (comm->kind == OWL_COMM_TCP)
    {
        size_t header_length = 0;
        if (!owl_receive_exact(comm, header, sizeof(header), &header_length) ||
            header_length < sizeof(header))
        {
            owl_set_error(comm, "TCP receive timeout or incomplete header");
            return 0U;
        }
        wanted = ((size_t)header[5] << 8) | header[6];
        wanted += 2U;
        if (wanted > capacity - sizeof(header))
        {
            owl_set_error(comm, "TCP response exceeds receive buffer");
            return 0U;
        }
        memcpy(packet, header, sizeof(header));
        if (!owl_receive_exact(comm, packet + sizeof(header), wanted, &received))
        {
            owl_set_error(comm, "TCP response payload receive failed");
            return 0U;
        }
        return sizeof(header) + received;
    }
    if (!owl_receive_exact(comm, packet, capacity, &received))
    {
        owl_set_error(comm, "Packet receive failed or timed out");
        return 0U;
    }
    return received;
}

static const char *owl_status_text(uint8_t status)
{
    static const char *const names[13] = {
        "OK", "TIMEOUT_ERROR", "BAD_HEADER", "CHECKSUM_ERROR",
        "BYTE_COUNT_ERROR", "BAD_RDWR", "BAD_CMD", "CMD_NOT_SUPPORTED",
        "NOT_VALID", "FAILED", "INVALID_RANGE", "INVALID_IP",
        "INVALID_SUBNETMASK"
    };
    return status < sizeof(names) / sizeof(names[0])
        ? names[status] : "UNKNOWN_STATUS";
}

bool OwlMD860Controller_init(OwlMD860Controller *controller, OwlComm *comm)
{
    if (controller == NULL || comm == NULL)
        return false;
    memset(controller, 0, sizeof(*controller));
    controller->comm = comm;
    return true;
}

bool OwlMD860Controller_open(OwlMD860Controller *controller,
                             OwlComm *comm_storage, const char *mode,
                             const char *ip, uint16_t port,
                             uint16_t local_port, const char *serial_port,
                             unsigned int baudrate)
{
    const char *host = ip == NULL ? "192.168.8.100" : ip;
    if (controller == NULL || comm_storage == NULL || mode == NULL)
        return false;
    if (strcmp(mode, "serial") == 0)
    {
        if (!OwlSerialComm_init(comm_storage,
                serial_port == NULL ? "/dev/ttyUSB0" : serial_port,
                baudrate == 0U ? 115200U : baudrate))
            return false;
    }
    else if (strcmp(mode, "udp") == 0)
    {
        /* UDPComm logs setup failures but returns an unconnected instance. */
        (void)OwlUDPComm_init(comm_storage, host,
            port == 0U ? 8088U : port,
            local_port == 0U ? 8088U : local_port);
        memset(controller, 0, sizeof(*controller));
        controller->comm = comm_storage;
        return true;
    }
    else if (strcmp(mode, "tcp") == 0)
    {
        if (!OwlTCPComm_init(comm_storage, host, port == 0U ? 8088U : port))
            return false;
    }
    else
    {
        owl_set_error(comm_storage,
            "Unsupported communication mode; use serial, udp, or tcp");
        return false;
    }
    memset(controller, 0, sizeof(*controller));
    controller->comm = comm_storage;
    if (strcmp(mode, "tcp") == 0)
    {
        if (!OwlUDPComm_init(&controller->telemetry_comm, host, 8005U, 8088U))
        {
            OwlComm_close(&controller->telemetry_comm);
        }
        else
            controller->has_telemetry_comm = true;
    }
    return true;
}

void OwlMD860Controller_close(OwlMD860Controller *controller)
{
    if (controller == NULL)
        return;
    if (controller->has_telemetry_comm)
    {
        OwlComm_close(&controller->telemetry_comm);
        controller->has_telemetry_comm = false;
    }
    if (controller->comm != NULL)
    {
        OwlComm_close(controller->comm);
        controller->comm = NULL;
    }
}

static bool owl_response_read(OwlMD860Controller *controller,
                              uint8_t interface_id, uint16_t address,
                              uint8_t *response, size_t *response_length)
{
    uint8_t request[9];
    size_t request_length = 0;
    if (controller == NULL || controller->comm == NULL ||
        !OwlProtocol_build_packet('R', interface_id, address, NULL, 0U,
                                  request, sizeof(request), &request_length) ||
        !OwlComm_send_packet(controller->comm, request, request_length))
        return false;
    *response_length = OwlComm_receive_packet(controller->comm, response,
                                               OWL_MAX_PACKET_LEN);
    return *response_length != 0U;
}

static bool owl_response_write(OwlMD860Controller *controller,
                               uint8_t interface_id, uint16_t address,
                               const uint8_t *data, size_t data_length)
{
    uint8_t packet[OWL_MAX_PACKET_LEN];
    size_t packet_length = 0;
    return controller != NULL && controller->comm != NULL &&
        OwlProtocol_build_packet('W', interface_id, address, data, data_length,
                                 packet, sizeof(packet), &packet_length) &&
        OwlComm_send_packet(controller->comm, packet, packet_length);
}

static bool owl_encode_payload(OwlEncode encoding, const OwlArgument *args,
                               size_t count, uint8_t *payload,
                               size_t *length)
{
    size_t index;
    *length = 0U;
    if (encoding == OWL_ENCODE_NONE)
        return count == 0U;
    if (args == NULL && count != 0U)
        return false;
#define REQUIRE_ARGS(n) do { if (count != (n)) return false; } while (0)
    switch (encoding)
    {
    case OWL_ENCODE_ONE:
        REQUIRE_ARGS(0);
        payload[0] = 0x01U;
        *length = 1U;
        return true;
    case OWL_ENCODE_BYTE:
        REQUIRE_ARGS(1);
        if (args[0].integer < 0 || args[0].integer > 255)
            return false;
        payload[0] = (uint8_t)args[0].integer;
        *length = 1U;
        return true;
    case OWL_ENCODE_BOOL:
        REQUIRE_ARGS(1);
        payload[0] = args[0].boolean ? 0x01U : 0x02U;
        *length = 1U;
        return true;
    case OWL_ENCODE_BOOL_REVERSED:
        REQUIRE_ARGS(1);
        payload[0] = args[0].boolean ? 0x02U : 0x01U;
        *length = 1U;
        return true;
    case OWL_ENCODE_U16:
    case OWL_ENCODE_I16:
        REQUIRE_ARGS(1);
        if ((encoding == OWL_ENCODE_U16 &&
             (args[0].integer < 0 || args[0].integer > 65535)) ||
            (encoding == OWL_ENCODE_I16 &&
             (args[0].integer < -32768 || args[0].integer > 32767)))
            return false;
        payload[0] = (uint8_t)((uint16_t)args[0].integer >> 8);
        payload[1] = (uint8_t)args[0].integer;
        *length = 2U;
        return true;
    case OWL_ENCODE_PAIR:
    case OWL_ENCODE_TRIPLE:
    case OWL_ENCODE_QUAD:
        *length = encoding == OWL_ENCODE_PAIR ? 2U :
                  encoding == OWL_ENCODE_TRIPLE ? 3U : 4U;
        REQUIRE_ARGS(*length);
        for (index = 0U; index < *length; ++index)
        {
            if (args[index].integer < 0 || args[index].integer > 255)
                return false;
            payload[index] = (uint8_t)args[index].integer;
        }
        return true;
    case OWL_ENCODE_BOOL_TRIPLE:
        REQUIRE_ARGS(3);
        if (args[1].integer < 0 || args[1].integer > 255 ||
            args[2].integer < 0 || args[2].integer > 255)
            return false;
        payload[0] = args[0].boolean ? 0x01U : 0x02U;
        payload[1] = (uint8_t)args[1].integer;
        payload[2] = (uint8_t)args[2].integer;
        *length = 3U;
        return true;
    case OWL_ENCODE_TRACKER_START:
        REQUIRE_ARGS(4);
        if (args[0].integer < 0 || args[0].integer > 255 ||
            args[1].integer < 0 || args[1].integer > 65535 ||
            args[2].integer < 0 || args[2].integer > 65535)
            return false;
        payload[0] = (uint8_t)args[0].integer;
        payload[1] = (uint8_t)((uint16_t)args[1].integer >> 8);
        payload[2] = (uint8_t)args[1].integer;
        payload[3] = (uint8_t)((uint16_t)args[2].integer >> 8);
        payload[4] = (uint8_t)args[2].integer;
        payload[5] = args[3].boolean ? 0x01U : 0x02U;
        *length = 6U;
        return true;
    case OWL_ENCODE_CONFIDENCE:
        REQUIRE_ARGS(2);
        if (args[0].integer < 0 || args[0].integer > 255 ||
            !isfinite(args[1].real) ||
            args[1].real * 10.0 < (double)INT32_MIN ||
            args[1].real * 10.0 > (double)INT32_MAX)
            return false;
        if ((int32_t)(args[1].real * 10.0) < 0 ||
            (int32_t)(args[1].real * 10.0) > 255)
            return false;
        payload[0] = (uint8_t)args[0].integer;
        payload[1] = (uint8_t)(int32_t)(args[1].real * 10.0);
        *length = 2U;
        return true;
    case OWL_ENCODE_QUAD_U16:
        REQUIRE_ARGS(4);
        for (index = 0U; index < 4U; ++index)
        {
            if (args[index].integer < 0 || args[index].integer > 65535)
                return false;
            payload[index * 2U] =
                (uint8_t)((uint16_t)args[index].integer >> 8);
            payload[index * 2U + 1U] = (uint8_t)args[index].integer;
        }
        *length = 8U;
        return true;
    case OWL_ENCODE_TENTHS:
        REQUIRE_ARGS(1);
        if (!isfinite(args[0].real) ||
            args[0].real * 10.0 < (double)INT32_MIN ||
            args[0].real * 10.0 > (double)INT32_MAX)
            return false;
        if ((int)(args[0].real * 10.0) < 0 ||
            (int)(args[0].real * 10.0) > 255)
            return false;
        payload[0] = (uint8_t)(int)(args[0].real * 10.0);
        *length = 1U;
        return true;
    default:
        return false;
    }
#undef REQUIRE_ARGS
}

static uint64_t owl_read_be(const uint8_t *data, size_t length)
{
    uint64_t result = 0U;
    size_t index;
    for (index = 0U; index < length; ++index)
        result = (result << 8) | data[index];
    return result;
}

static OwlValue owl_decode_response(const OwlCommandSpec *spec,
                                   const uint8_t *response, size_t length)
{
    OwlValue value;
    size_t msl;
    size_t data_length;
    memset(&value, 0, sizeof(value));
    if (spec->decode == OWL_DECODE_RANGE &&
        (response == NULL || length < 9U))
        return owl_value_error("ERROR: No response or invalid");
    if (response == NULL || length < 9U || response[1] != 0U)
    {
        if (spec->decode == OWL_DECODE_RANGE && response != NULL &&
            length >= 2U)
        {
            char error[96];
            (void)snprintf(error, sizeof(error), "ERROR: Status 0x%02x",
                           response[1]);
            return owl_value_error(error);
        }
        return owl_value_error(spec->error_text);
    }
    msl = ((size_t)response[5] << 8) | response[6];
    if (spec->decode == OWL_DECODE_RANGE)
    {
        if (msl != 2U || length < 9U)
            return owl_value_error("ERROR: Invalid range data size");
        return owl_value_integer((int64_t)owl_read_be(response + 7, 2U));
    }
    if (spec->decode == OWL_DECODE_STATUS_BYTE)
    {
        value.type = OWL_VALUE_INTEGER;
        value.integer = response[1];
        return value;
    }
    if (spec->decode == OWL_DECODE_FIRST_BYTE)
    {
        value.type = OWL_VALUE_INTEGER;
        value.integer = response[6];
        return value;
    }
    data_length = length >= 9U ? length - 9U : 0U;
    if (data_length > msl)
        data_length = msl;
    switch (spec->decode)
    {
    case OWL_DECODE_DATA_INTEGER:
        if (data_length > 8U)
            return owl_value_error(spec->error_text);
        return owl_value_integer((int64_t)owl_read_be(response + 7,
                                                       data_length));
    case OWL_DECODE_DATA_U16:
        if (length < 9U || data_length < 2U)
            return owl_value_error(spec->error_text);
        return owl_value_integer((int64_t)owl_read_be(response + 7, 2U));
    case OWL_DECODE_DATA_S16_100:
        if (length < 9U || data_length < 2U)
            return owl_value_error(spec->error_text);
        value.type = OWL_VALUE_FLOAT;
        {
            uint16_t raw = (uint16_t)owl_read_be(response + 7, 2U);
            int32_t signed_raw = raw <= 0x7FFFU
                ? (int32_t)raw : (int32_t)raw - 0x10000;
            value.real = (double)signed_raw / 100.0;
        }
        value.real = nearbyint(value.real * 100.0) / 100.0;
        return value;
    case OWL_DECODE_DATA_F32_LE:
        if (length < 11U || data_length < 4U)
            return owl_value_error(spec->error_text);
        {
            uint32_t bits = (uint32_t)response[7] |
                ((uint32_t)response[8] << 8) |
                ((uint32_t)response[9] << 16) |
                ((uint32_t)response[10] << 24);
            float f;
            memcpy(&f, &bits, sizeof(f));
            value.type = OWL_VALUE_FLOAT;
            value.real = nearbyint((double)f * 1000.0) / 1000.0;
            return value;
        }
    case OWL_DECODE_TUPLE2:
    case OWL_DECODE_TUPLE3:
    case OWL_DECODE_TUPLE4:
    {
        size_t needed = spec->decode == OWL_DECODE_TUPLE2 ? 2U :
                        spec->decode == OWL_DECODE_TUPLE3 ? 3U : 4U;
        if (length < 7U + needed)
            return owl_value_error(spec->error_text);
        value.type = OWL_VALUE_TUPLE;
        value.tuple_length = needed;
        for (size_t i = 0U; i < needed; ++i)
            value.tuple[i] = response[7U + i];
        return value;
    }
    case OWL_DECODE_CONFIDENCE:
        if (length < 9U || data_length < 2U)
            return owl_value_error(spec->error_text);
        value.type = OWL_VALUE_TUPLE;
        value.tuple_length = 2U;
        value.tuple[0] = response[7];
        value.tuple[1] = response[8];
        value.tuple_real[1] = (double)response[8] / 10.0;
        return value;
    case OWL_DECODE_TRACKER:
        if (msl < 6U || length < 13U)
            return owl_value_error("ERROR: Tracker response too short");
        value.type = OWL_VALUE_TRACKER_STATUS;
        value.tracker_cam_id = response[7];
        value.tracker_x = (int64_t)owl_read_be(response + 8, 2U);
        value.tracker_y = (int64_t)owl_read_be(response + 10, 2U);
        (void)snprintf(value.tracker_mode, sizeof(value.tracker_mode), "%s",
                       response[12] == 0x01U ? "Start" : "Stop");
        return value;
    default:
        return owl_value_error(spec->error_text);
    }
}

#define OWL_COMMANDS(X) \
X(lrf_single_measurement,3,0x0001,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(lrf_start_continuous,3,0x0002,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(lrf_stop_continuous,3,0x0003,1,OWL_ENCODE_ONE,OWL_DECODE_NONE,"ERROR") \
X(lrf_align_pointer,3,0x0007,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(lrf_read_range,3,0x0008,0,OWL_ENCODE_NONE,OWL_DECODE_RANGE,"ERROR: No response or invalid") \
X(tracker_enable,7,0x0001,1,OWL_ENCODE_TRACKER_START,OWL_DECODE_NONE,"ERROR") \
X(tracker_read_status,7,0x0001,0,OWL_ENCODE_NONE,OWL_DECODE_TRACKER,"ERROR: No or invalid tracker status response") \
X(tracker_set_box_size,7,0x0002,1,OWL_ENCODE_TRIPLE,OWL_DECODE_NONE,"ERROR") \
X(tracker_read_box_size,7,0x0002,0,OWL_ENCODE_NONE,OWL_DECODE_TUPLE3,"ERROR: Failed to read") \
X(tracker_set_mode,7,0x0003,1,OWL_ENCODE_PAIR,OWL_DECODE_NONE,"ERROR") \
X(tracker_read_mode,7,0x0003,0,OWL_ENCODE_NONE,OWL_DECODE_TUPLE2,"ERROR: Failed to read") \
X(tracker_set_lock,7,0x0004,1,OWL_ENCODE_PAIR,OWL_DECODE_NONE,"ERROR") \
X(tracker_read_lock_mode,7,0x0004,0,OWL_ENCODE_NONE,OWL_DECODE_TUPLE2,"ERROR") \
X(tracker_auto_target_detection,7,0x0008,1,OWL_ENCODE_QUAD,OWL_DECODE_NONE,"ERROR") \
X(tracker_read_auto_detection,7,0x0008,0,OWL_ENCODE_NONE,OWL_DECODE_TUPLE4,"ERROR") \
X(tracker_set_type,7,0x000F,1,OWL_ENCODE_PAIR,OWL_DECODE_NONE,"ERROR") \
X(tracker_read_type,7,0x000F,0,OWL_ENCODE_NONE,OWL_DECODE_TUPLE2,"ERROR") \
X(tracker_set_search_area,7,0x0010,1,OWL_ENCODE_PAIR,OWL_DECODE_NONE,"ERROR") \
X(tracker_read_search_area,7,0x0010,0,OWL_ENCODE_NONE,OWL_DECODE_TUPLE2,"ERROR") \
X(tracker_set_confidence,7,0x0011,1,OWL_ENCODE_CONFIDENCE,OWL_DECODE_NONE,"ERROR") \
X(tracker_read_confidence,7,0x0011,0,OWL_ENCODE_NONE,OWL_DECODE_CONFIDENCE,"ERROR") \
X(read_icr_mode,9,0x0004,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR: No or invalid response") \
X(write_icr_mode,9,0x0004,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_ircut_filter,9,0x0005,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_ircut_filter,9,0x0005,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_video_orientation,9,0x0007,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_video_orientation,9,0x0007,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_black_light_comp,9,0x0009,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_black_light_comp,9,0x0009,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_noise_reduction,9,0x0006,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_noise_reduction,9,0x0006,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_white_balance_mode,9,0x0008,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_white_balance_mode,9,0x0008,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_wdr_mode,9,0x000A,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_wdr_mode,9,0x000A,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_auto_exposure,9,0x000B,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_auto_exposure,9,0x000B,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_defog,9,0x000D,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_defog,9,0x000D,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_gamma_enable,9,0x000E,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_gamma_enable,9,0x000E,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_laser_enable,9,0x000F,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_laser_enable,9,0x000F,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(write_day_config_control,9,0x0001,1,OWL_ENCODE_ONE,OWL_DECODE_NONE,"ERROR") \
X(write_exposure_compensation,9,0x0002,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(write_exposure_compensation_level,9,0x0003,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(write_exposure_mode,9,0x000C,1,OWL_ENCODE_PAIR,OWL_DECODE_NONE,"ERROR") \
X(write_day_zoom,9,0x0100,1,OWL_ENCODE_TRIPLE,OWL_DECODE_NONE,"ERROR") \
X(write_day_focus,9,0x0101,1,OWL_ENCODE_TRIPLE,OWL_DECODE_NONE,"ERROR") \
X(write_day_lens_stop,9,0x0102,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(write_day_auto_focus,9,0x0103,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(read_day_fov,9,0x0104,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_day_fov,9,0x0104,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(write_day_focus_type,9,0x0105,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(read_day_focus_mode,9,0x0106,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_day_focus_mode,9,0x0106,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_day_focus_sensitivity,9,0x0107,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_day_focus_sensitivity,9,0x0107,1,OWL_ENCODE_BOOL_REVERSED,OWL_DECODE_NONE,"ERROR") \
X(read_day_dzoom_enable,9,0x0108,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_day_dzoom_enable,9,0x0108,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(write_day_dzoom,9,0x0109,1,OWL_ENCODE_TRIPLE,OWL_DECODE_NONE,"ERROR") \
X(write_day_dzoom_stop,9,0x010A,1,OWL_ENCODE_ONE,OWL_DECODE_NONE,"ERROR") \
X(read_day_dzoom_direct,9,0x010B,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_day_dzoom_direct,9,0x010B,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_day_dzoom_mode,9,0x010C,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_day_dzoom_mode,9,0x010C,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_day_absolute_focus,9,0x010D,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_U16,"ERROR") \
X(write_day_absolute_focus,9,0x010D,1,OWL_ENCODE_U16,OWL_DECODE_NONE,"ERROR") \
X(write_thermal_zoom,1,0x0100,1,OWL_ENCODE_TRIPLE,OWL_DECODE_NONE,"ERROR") \
X(write_thermal_focus,1,0x0101,1,OWL_ENCODE_TRIPLE,OWL_DECODE_NONE,"ERROR") \
X(write_thermal_lens_stop,1,0x0102,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(write_thermal_autofocus,1,0x000B,1,OWL_ENCODE_ONE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_fov,1,0x0104,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_thermal_fov,1,0x0104,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_lens_stepval,1,0x0105,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_thermal_lens_stepval,1,0x0105,1,OWL_ENCODE_U16,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_fov_deg,1,0x0106,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_F32_LE,"ERROR") \
X(read_thermal_abs_focus,1,0x0107,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_U16,"ERROR") \
X(write_thermal_abs_focus,1,0x0107,1,OWL_ENCODE_U16,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_lens_temp,1,0x0108,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_S16_100,"ERROR") \
X(read_thermal_zoom_speed,1,0x0109,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_thermal_zoom_speed,1,0x0109,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_focus_speed,1,0x010A,0,OWL_ENCODE_NONE,OWL_DECODE_FIRST_BYTE,"ERROR") \
X(write_thermal_focus_speed,1,0x010A,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(write_thermal_config_control,1,0x0002,1,OWL_ENCODE_ONE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_int_time,1,0x0003,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_integration_time,1,0x0003,1,OWL_ENCODE_U16,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_video_orientation,1,0x0004,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_video_orientation,1,0x0004,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_video_palette,1,0x0005,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_video_palette,1,0x0005,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_sharpen,1,0x0006,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_sharpen,1,0x0006,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_noise_filter,1,0x0007,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_noise_filter,1,0x0007,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(write_thermal_do_1nuc,1,0x0008,1,OWL_ENCODE_ONE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_agc_type,1,0x0009,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_agc_type,1,0x0009,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_plateau_value,1,0x000A,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_plateau_value,1,0x000A,1,OWL_ENCODE_U16,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_brightness,1,0x000B,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_brightness,1,0x000B,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_contrast,1,0x000C,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_contrast,1,0x000C,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_reticle_cord,1,0x000D,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_reticle,1,0x000E,1,OWL_ENCODE_BOOL_TRIPLE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_enable_1nuc,1,0x000F,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_enable_1nuc,1,0x000F,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_gain_limits,1,0x0010,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_gain_limits,1,0x0010,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_bpr,1,0x0011,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_bpr,1,0x0011,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_nuc_gain,1,0x0012,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_nuc_gain,1,0x0012,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_nuc_offset,1,0x0013,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_nuc_offset,1,0x0013,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_fps,1,0x0014,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_fps,1,0x0014,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(write_thermal_nuc_routine,1,0x0015,1,OWL_ENCODE_ONE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_roi,1,0x0016,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_roi,1,0x0016,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_focal_length,1,0x0017,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(read_thermal_tail_min,1,0x0018,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_tail_min,1,0x0018,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_tail_max,1,0x0019,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_tail_max,1,0x0019,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_gain,1,0x001A,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_gain,1,0x001A,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_itt_mean,1,0x001B,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_itt_mean,1,0x001B,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_unsharpmask,1,0x001C,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_unsharp_mask,1,0x001C,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_unsharpmask_weight,1,0x001D,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_unsharp_mask_weight,1,0x001D,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_manual_brightness,1,0x001E,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_manual_brightness,1,0x001E,1,OWL_ENCODE_U16,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_brightness_bias,1,0x001F,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_brightness_bias,1,0x001F,1,OWL_ENCODE_I16,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_agcfiltermode,1,0x0020,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_agc_filter_mode,1,0x0020,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_agcfiltervalue,1,0x0021,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_agc_filter_value,1,0x0021,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_normal_mode_th,1,0x0022,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_normal_mode_th,1,0x0022,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_digital_zoom,1,0x0023,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_digital_zoom,1,0x0023,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_roi_enhancemode,1,0x0024,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_roi_enhance_mode,1,0x0024,1,OWL_ENCODE_QUAD_U16,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_sleepmodeen,1,0x0025,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_sleep_mode_en,1,0x0025,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_systemp,1,0x0026,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(read_thermal_fpatemp,1,0x0027,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(read_thermal_hdsdien,1,0x0028,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_hdsdi_en,1,0x0028,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_digitalzoom_cont,1,0x0029,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_digital_zoom_cont,1,0x0029,1,OWL_ENCODE_TENTHS,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_columnfactor,1,0x002A,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_column_factor,1,0x002A,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_rowfactor,1,0x002B,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_row_factor,1,0x002B,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_strengthen_global,1,0x002C,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_strengthen_global,1,0x002C,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_strengthen_en,1,0x002D,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_strengthen_en,1,0x002D,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_strengthen_factor,1,0x002E,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_strengthen_factor,1,0x002E,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_shutter_en,1,0x002F,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_shutter_en,1,0x002F,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_shutter_type,1,0x0030,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_shutter_type,1,0x0030,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_shutter_operation,1,0x0031,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_shutter_operation,1,0x0031,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_thermal_tnr_filter,1,0x0032,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_thermal_tnr_filter,1,0x0032,1,OWL_ENCODE_BOOL,OWL_DECODE_NONE,"ERROR") \
X(write_restart,0,0x000B,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_bist,0,0x000E,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(read_pwr_ctrls_day,0,0x0019,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_pwr_ctrls_day,0,0x0019,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR") \
X(read_pwr_ctrls_thermal,0,0x001A,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(read_pwr_ctrls_lrf,0,0x001C,0,OWL_ENCODE_NONE,OWL_DECODE_DATA_INTEGER,"ERROR") \
X(write_pwr_ctrls_lrf,0,0x001C,1,OWL_ENCODE_BYTE,OWL_DECODE_NONE,"ERROR")

#define OWL_SPEC(name, interface_id, address, is_write, encoder, decoder, error) \
    {#name, interface_id, address, is_write != 0, encoder, decoder, error},
static const OwlCommandSpec owl_commands[] = { OWL_COMMANDS(OWL_SPEC) };
#undef OWL_SPEC

static const OwlCommandSpec *owl_find_command(const char *name)
{
    size_t index;
    for (index = 0U; index < sizeof(owl_commands) / sizeof(owl_commands[0]);
         ++index)
        if (strcmp(name, owl_commands[index].name) == 0)
            return &owl_commands[index];
    return NULL;
}

OwlValue OwlMD860Controller_invoke(OwlMD860Controller *controller,
                                   const char *method,
                                   const OwlArgument *arguments,
                                   size_t argument_count)
{
    const OwlCommandSpec *spec;
    uint8_t payload[16];
    size_t payload_length;
    if (method == NULL)
        return owl_value_error("Method name is required");
    spec = owl_find_command(method);
    if (spec == NULL)
        return owl_value_error("Unsupported controller method");
    if (spec->write)
    {
        if (!owl_encode_payload(spec->encode, arguments, argument_count,
                                payload, &payload_length))
            return owl_value_error("Invalid argument count or value");
        if (!owl_response_write(controller, spec->interface_id, spec->address,
                                payload, payload_length))
            return owl_value_error(controller != NULL &&
                controller->comm != NULL ? controller->comm->error :
                "Communication endpoint is not connected");
        return owl_value_none();
    }
    if (argument_count != 0U)
        return owl_value_error("Read method takes no arguments");
    {
        uint8_t response[OWL_MAX_PACKET_LEN];
        size_t response_length = 0U;
        if (!owl_response_read(controller, spec->interface_id, spec->address,
                               response, &response_length))
            return owl_value_error(controller != NULL &&
                controller->comm != NULL ? controller->comm->error :
                spec->error_text);
        return owl_decode_response(spec, response, response_length);
    }
}

#define OWL_CONTROLLER_FUNCTION(name, interface_id, address, is_write, encoder, decoder, error) \
    OwlValue OwlMD860Controller_##name(OwlMD860Controller *controller, \
                                       const OwlArgument *arguments, \
                                       size_t argument_count) \
    { \
        return OwlMD860Controller_invoke(controller, #name, arguments, \
                                         argument_count); \
    }
OWL_COMMANDS(OWL_CONTROLLER_FUNCTION)
#undef OWL_CONTROLLER_FUNCTION

bool OwlMD860Controller_check_liveliness(OwlMD860Controller *controller)
{
    unsigned int attempt;
    for (attempt = 0U; attempt < 3U; ++attempt)
    {
        uint8_t response[OWL_MAX_PACKET_LEN];
        size_t response_length = 0U;
        if (!owl_response_read(controller, 0x00U, 0x0001U,
                               response, &response_length))
            continue;
        if (response_length >= 2U && response[1] == 0x00U)
            return true;
    }
    return false;
}

OwlValue OwlMD860Controller_get_datetime(OwlMD860Controller *controller)
{
    uint8_t response[OWL_MAX_PACKET_LEN];
    size_t response_length = 0U;
    size_t msl;
    size_t index;
    OwlValue value;
    memset(&value, 0, sizeof(value));
    if (!owl_response_read(controller, 0x00U, 0x000CU,
                           response, &response_length) ||
        response_length < 8U)
        return owl_value_error("ERROR: No response");
    if (response[1] != 0U)
    {
        (void)snprintf(value.text, sizeof(value.text),
                       "ERROR: Status 0x%02x", response[1]);
        value.type = OWL_VALUE_STRING;
        return value;
    }
    msl = ((size_t)response[5] << 8) | response[6];
    if (msl == 0U)
        return owl_value_error("ERROR: Empty date/time");
    if (msl > response_length - 7U)
        msl = response_length - 7U;
    if (msl >= sizeof(value.text))
        msl = sizeof(value.text) - 1U;
    for (index = 0U; index < msl; ++index)
    {
        if (response[7U + index] > 0x7FU)
            return owl_value_error("ERROR: Decode failure");
        value.text[index] = (char)response[7U + index];
    }
    value.text[msl] = '\0';
    value.type = OWL_VALUE_STRING;
    return value;
}

const char *OwlMD860_status_text(uint8_t status)
{
    return owl_status_text(status);
}

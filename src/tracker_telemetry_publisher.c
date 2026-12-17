#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "tracker_telemetry_publisher.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <errno.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define TRACKER_PUBLISHER_INVALID_SOCKET (-1)

#define TRACKER_PUBLISHER_REASON_CAPACITY 256U
#define TRACKER_PUBLISHER_ID_CAPACITY 256U
#define TRACKER_PUBLISHER_SOURCE "main_display_tracker_tx"

const char tracker_telemetry_publisher_source[] =
    TRACKER_PUBLISHER_SOURCE;

extern bool tracker_measurement_to_payload_json(
    const RelativeAngleMeasurement *measurement,
    FILE *output);

static void tracker_publisher_mutex_lock(TrackerPublisherMutex *mutex)
{
    (void)pthread_mutex_lock(mutex);
}

static void tracker_publisher_mutex_unlock(TrackerPublisherMutex *mutex)
{
    (void)pthread_mutex_unlock(mutex);
}

static void tracker_publisher_wake(TrackerTelemetryPublisher *publisher)
{
    (void)pthread_cond_broadcast(&publisher->condition);
}

static void tracker_publisher_sleep(unsigned int milliseconds)
{
    struct timespec delay;
    delay.tv_sec = (time_t)(milliseconds / 1000U);
    delay.tv_nsec = (long)(milliseconds % 1000U) * 1000000L;
    while (nanosleep(&delay, &delay) != 0 && errno == EINTR)
    {
    }
}

static bool tracker_publisher_copy_text(char *destination,
                                        size_t capacity,
                                        const char *source)
{
    size_t length;
    if (destination == NULL || capacity == 0 || source == NULL)
        return false;
    length = strlen(source);
    if (length >= capacity)
        return false;
    memcpy(destination, source, length + 1);
    return true;
}

static void tracker_publisher_set_error(TrackerTelemetryPublisher *publisher,
                                        const char *message)
{
    if (publisher != NULL && message != NULL)
        (void)tracker_publisher_copy_text(publisher->error,
                                          sizeof(publisher->error), message);
}

static bool tracker_publisher_json_to_buffer(
    const RelativeAngleMeasurement *measurement,
    char **data,
    size_t *length)
{
    FILE *temporary;
    long file_length;
    char *buffer;

    temporary = tmpfile();
    if (temporary == NULL)
        return false;
    if (!tracker_measurement_to_payload_json(measurement, temporary) ||
        fflush(temporary) != 0 ||
        fseek(temporary, 0, SEEK_END) != 0)
    {
        (void)fclose(temporary);
        return false;
    }
    file_length = ftell(temporary);
    if (file_length < 0 || fseek(temporary, 0, SEEK_SET) != 0)
    {
        (void)fclose(temporary);
        return false;
    }
    if ((long)(size_t)file_length != file_length ||
        (size_t)file_length == (size_t)-1)
    {
        (void)fclose(temporary);
        return false;
    }
    buffer = (char *)malloc((size_t)file_length + 1);
    if (buffer == NULL)
    {
        (void)fclose(temporary);
        return false;
    }
    if (fread(buffer, 1, (size_t)file_length, temporary) !=
        (size_t)file_length)
    {
        free(buffer);
        (void)fclose(temporary);
        return false;
    }
    buffer[file_length] = '\0';
    if (fclose(temporary) != 0)
    {
        free(buffer);
        return false;
    }
    *data = buffer;
    *length = (size_t)file_length;
    return true;
}

static TrackerPublisherSendResult tracker_publisher_send_measurement(
    TrackerTelemetryPublisher *publisher,
    const RelativeAngleMeasurement *measurement)
{
    char *payload = NULL;
    size_t payload_length = 0;
    bool sent = false;

    if (!tracker_publisher_json_to_buffer(measurement, &payload,
                                          &payload_length))
        return TRACKER_PUBLISHER_SEND_SERIALIZATION_ERROR;
    if (publisher->port < 0 || publisher->port > 65535)
    {
        free(payload);
        return TRACKER_PUBLISHER_SEND_SOCKET_ERROR;
    }
    {
        ssize_t result = sendto(publisher->socket_handle, payload,
                                payload_length, 0,
                                (const struct sockaddr *)&publisher->destination,
                                (socklen_t)sizeof(publisher->destination));
        sent = result >= 0 && (size_t)result == payload_length;
    }
    free(payload);
    return sent ? TRACKER_PUBLISHER_SEND_OK :
                  TRACKER_PUBLISHER_SEND_SOCKET_ERROR;
}

static bool tracker_publisher_take_pending(
    TrackerTelemetryPublisher *publisher,
    RelativeAngleMeasurement *measurement,
    uint64_t *version)
{
    tracker_publisher_mutex_lock(&publisher->mutex);
    while (!publisher->stop_requested &&
           publisher->measurement_version <= publisher->published_version)
    {
        struct timespec deadline;
        if (clock_gettime(CLOCK_REALTIME, &deadline) != 0)
        {
            tracker_publisher_mutex_unlock(&publisher->mutex);
            tracker_publisher_sleep(500);
            tracker_publisher_mutex_lock(&publisher->mutex);
            continue;
        }
        deadline.tv_nsec += 500000000L;
        if (deadline.tv_nsec >= 1000000000L)
        {
            ++deadline.tv_sec;
            deadline.tv_nsec -= 1000000000L;
        }
        (void)pthread_cond_timedwait(&publisher->condition,
                                     &publisher->mutex, &deadline);
    }
    if (publisher->stop_requested)
    {
        tracker_publisher_mutex_unlock(&publisher->mutex);
        return false;
    }
    if (!publisher->has_measurement)
    {
        tracker_publisher_mutex_unlock(&publisher->mutex);
        return false;
    }
    *measurement = publisher->latest_measurement;
    *version = publisher->measurement_version;
    tracker_publisher_mutex_unlock(&publisher->mutex);
    return true;
}

static void tracker_publisher_mark_published(
    TrackerTelemetryPublisher *publisher,
    uint64_t version)
{
    tracker_publisher_mutex_lock(&publisher->mutex);
    if (version > publisher->published_version)
        publisher->published_version = version;
    tracker_publisher_mutex_unlock(&publisher->mutex);
}

static void *tracker_publisher_worker(void *context)
{
    TrackerTelemetryPublisher *publisher =
        (TrackerTelemetryPublisher *)context;
    for (;;)
    {
        RelativeAngleMeasurement measurement;
        uint64_t version;
        if (!tracker_publisher_take_pending(publisher, &measurement, &version))
        {
            tracker_publisher_mutex_lock(&publisher->mutex);
            bool stopping = publisher->stop_requested;
            tracker_publisher_mutex_unlock(&publisher->mutex);
            if (stopping)
                break;
            continue;
        }
        TrackerPublisherSendResult send_result =
            tracker_publisher_send_measurement(publisher, &measurement);
        if (send_result == TRACKER_PUBLISHER_SEND_OK)
            tracker_publisher_mark_published(publisher, version);
        else if (send_result == TRACKER_PUBLISHER_SEND_SERIALIZATION_ERROR)
        {
            tracker_publisher_mutex_lock(&publisher->mutex);
            publisher->worker_failed = true;
            publisher->stop_requested = true;
            tracker_publisher_set_error(publisher,
                                        "measurement payload serialization failed");
            tracker_publisher_mutex_unlock(&publisher->mutex);
            break;
        }
        else
            tracker_publisher_sleep(50);
    }
    return NULL;
}

static void tracker_publisher_socket_close(TrackerTelemetryPublisher *publisher)
{
    if (publisher->socket_handle == TRACKER_PUBLISHER_INVALID_SOCKET)
        return;
    (void)close(publisher->socket_handle);
    publisher->socket_handle = TRACKER_PUBLISHER_INVALID_SOCKET;
}

static bool tracker_publisher_cleanup_failed_init(
    TrackerTelemetryPublisher *publisher)
{
    tracker_publisher_socket_close(publisher);
    if (publisher->synchronization_initialized)
    {
        (void)pthread_cond_destroy(&publisher->condition);
        (void)pthread_mutex_destroy(&publisher->mutex);
        publisher->synchronization_initialized = false;
    }
    return false;
}

bool tracker_telemetry_publisher_init(
    TrackerTelemetryPublisher *publisher,
    const char *group_ip,
    int port,
    int ttl,
    const char *iface,
    bool loopback,
    bool enabled)
{
    int bounded_ttl = ttl < 0 ? 0 : (ttl > 255 ? 255 : ttl);
    const char *interface_text = iface != NULL ? iface : "";
    struct in_addr interface_address;

    if (publisher == NULL || group_ip == NULL)
        return false;
    memset(publisher, 0, sizeof(*publisher));
    publisher->socket_handle = TRACKER_PUBLISHER_INVALID_SOCKET;
    publisher->enabled = enabled;
    publisher->loopback = loopback;
    publisher->ttl = bounded_ttl;
    publisher->port = port;

    if (!tracker_publisher_copy_text(publisher->group_ip,
                                     sizeof(publisher->group_ip), group_ip))
    {
        tracker_publisher_set_error(publisher, "multicast group address is too long");
        return false;
    }
    while (*interface_text == ' ' || *interface_text == '\t' ||
           *interface_text == '\r' || *interface_text == '\n')
        ++interface_text;
    {
        size_t length = strlen(interface_text);
        while (length > 0 &&
               (interface_text[length - 1] == ' ' ||
                interface_text[length - 1] == '\t' ||
                interface_text[length - 1] == '\r' ||
                interface_text[length - 1] == '\n'))
            --length;
        if (length >= sizeof(publisher->iface))
        {
            tracker_publisher_set_error(publisher, "interface address is too long");
            return false;
        }
        memcpy(publisher->iface, interface_text, length);
        publisher->iface[length] = '\0';
    }

    if (pthread_mutex_init(&publisher->mutex, NULL) != 0)
    {
        tracker_publisher_set_error(publisher, "mutex initialization failed");
        return false;
    }
    if (pthread_cond_init(&publisher->condition, NULL) != 0)
    {
        (void)pthread_mutex_destroy(&publisher->mutex);
        tracker_publisher_set_error(publisher, "condition initialization failed");
        return false;
    }
    publisher->synchronization_initialized = true;

    publisher->socket_handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (publisher->socket_handle == TRACKER_PUBLISHER_INVALID_SOCKET)
    {
        tracker_publisher_set_error(publisher, "UDP socket creation failed");
        return tracker_publisher_cleanup_failed_init(publisher);
    }
    {
        int ttl_option = bounded_ttl;
        int loop_option = loopback ? 1 : 0;
        if (setsockopt(publisher->socket_handle, IPPROTO_IP,
                       IP_MULTICAST_TTL, &ttl_option,
                       (socklen_t)sizeof(ttl_option)) != 0 ||
            setsockopt(publisher->socket_handle, IPPROTO_IP,
                       IP_MULTICAST_LOOP, &loop_option,
                       (socklen_t)sizeof(loop_option)) != 0)
        {
            tracker_publisher_set_error(publisher,
                                        "multicast socket option setup failed");
            return tracker_publisher_cleanup_failed_init(publisher);
        }
    }

    if (publisher->iface[0] != '\0')
    {
        if (inet_pton(AF_INET, publisher->iface, &interface_address) != 1)
        {
            tracker_publisher_set_error(publisher,
                                        "invalid IPv4 multicast interface");
            return tracker_publisher_cleanup_failed_init(publisher);
        }
        if (setsockopt(publisher->socket_handle, IPPROTO_IP,
                       IP_MULTICAST_IF,
                       (const char *)&interface_address,
                       (int)sizeof(interface_address)) != 0)
        {
            tracker_publisher_set_error(publisher,
                                        "multicast interface setup failed");
            return tracker_publisher_cleanup_failed_init(publisher);
        }
    }

    memset(&publisher->destination, 0, sizeof(publisher->destination));
    publisher->destination.sin_family = AF_INET;
    publisher->destination.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, publisher->group_ip,
                  &publisher->destination.sin_addr) != 1)
        publisher->destination.sin_addr.s_addr = htonl(INADDR_NONE);

    if (pthread_create(&publisher->worker, NULL,
                       tracker_publisher_worker, publisher) != 0)
    {
        tracker_publisher_set_error(publisher, "worker thread creation failed");
        return tracker_publisher_cleanup_failed_init(publisher);
    }
    publisher->thread_started = true;
    return true;
}

bool tracker_telemetry_publisher_init_default(
    TrackerTelemetryPublisher *publisher,
    const char *group_ip,
    int port)
{
    return tracker_telemetry_publisher_init(
        publisher, group_ip, port, 1, "", true, true);
}

bool tracker_telemetry_publisher_submit_measurement(
    TrackerTelemetryPublisher *publisher,
    const RelativeAngleMeasurement *measurement)
{
    if (publisher == NULL || measurement == NULL || !publisher->enabled ||
        !publisher->synchronization_initialized)
        return false;
    tracker_publisher_mutex_lock(&publisher->mutex);
    if (publisher->stop_requested ||
        publisher->measurement_version == UINT64_MAX)
    {
        tracker_publisher_mutex_unlock(&publisher->mutex);
        return false;
    }
    publisher->latest_measurement = *measurement;
    publisher->has_measurement = true;
    ++publisher->measurement_version;
    tracker_publisher_wake(publisher);
    tracker_publisher_mutex_unlock(&publisher->mutex);
    return true;
}

bool tracker_telemetry_publisher_publish(
    TrackerTelemetryPublisher *publisher,
    const void *tracker_snapshot)
{
    (void)publisher;
    (void)tracker_snapshot;
    return false;
}

bool tracker_telemetry_publisher_close(TrackerTelemetryPublisher *publisher)
{
    if (publisher == NULL)
        return false;
    if (publisher->synchronization_initialized)
    {
        tracker_publisher_mutex_lock(&publisher->mutex);
        publisher->stop_requested = true;
        tracker_publisher_wake(publisher);
        tracker_publisher_mutex_unlock(&publisher->mutex);
    }

    if (publisher->thread_started)
    {
        (void)pthread_join(publisher->worker, NULL);
        publisher->thread_started = false;
    }
    tracker_publisher_socket_close(publisher);
    if (publisher->synchronization_initialized)
    {
        (void)pthread_cond_destroy(&publisher->condition);
        (void)pthread_mutex_destroy(&publisher->mutex);
        publisher->synchronization_initialized = false;
    }
    return true;
}

const char *tracker_telemetry_publisher_last_error(
    const TrackerTelemetryPublisher *publisher)
{
    return publisher != NULL ? publisher->error : "null publisher";
}

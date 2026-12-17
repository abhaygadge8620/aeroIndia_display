
#include "external_track_sender.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

    #include <arpa/inet.h>
    #include <netinet/in.h>
    #include <netdb.h>
    #include <sys/socket.h>
    #include <unistd.h>

    #define ETS_INVALID_SOCKET (-1)
    #define ets_close_socket close

static char *ets_copy_string(const char *source)
{
    size_t length;
    char *copy;

    if (source == NULL) {
        source = "";
    }
    length = strlen(source) + 1U;
    copy = (char *)malloc(length);
    if (copy != NULL) {
        memcpy(copy, source, length);
    }
    return copy;
}
/*
 * Initializes the sender. Returns true on success.
 * As in Python, socket creation or setting multicast TTL is a hard failure;
 * an invalid/unusable interface address is ignored.
 */
bool ExternalTrackCommandSender_init(
    ExternalTrackCommandSender *sender,
    const char *group_ip,
    int port,
    int ttl,
    const char *iface,
    bool enabled)
{
    unsigned char ttl_value;
    struct in_addr interface_address;

    if (sender == NULL) {
        return false;
    }

    memset(sender, 0, sizeof(*sender));
    sender->sock = ETS_INVALID_SOCKET;
    sender->group_ip = ets_copy_string(group_ip);
    sender->iface = ets_copy_string(iface);
    if (sender->group_ip == NULL || sender->iface == NULL) {
        free(sender->group_ip);
        free(sender->iface);
        sender->group_ip = NULL;
        sender->iface = NULL;
        return false;
    }

    /* Python: min(max(0, int(ttl)), 255). */
    if (ttl < 0) {
        ttl = 0;
    } else if (ttl > 255) {
        ttl = 255;
    }
    sender->ttl = ttl;
    sender->port = port;
    sender->enabled = enabled;

    sender->sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sender->sock == ETS_INVALID_SOCKET) {
        free(sender->group_ip);
        free(sender->iface);
        sender->group_ip = NULL;
        sender->iface = NULL;
        return false;
    }
    ttl_value = (unsigned char)sender->ttl;
    if (setsockopt(sender->sock, IPPROTO_IP, IP_MULTICAST_TTL,
                   (const char *)&ttl_value, (int)sizeof(ttl_value)) != 0) {
        ets_close_socket(sender->sock);
        sender->sock = ETS_INVALID_SOCKET;
        free(sender->group_ip);
        free(sender->iface);
        sender->group_ip = NULL;
        sender->iface = NULL;
        return false;
    }

    /* Python strips iface; inet_aton/set-IP failure is deliberately ignored. */
    {
        const char *trimmed = sender->iface;
        size_t length = strlen(trimmed);
        while (length > 0U && (trimmed[length - 1U] == ' ' ||
               trimmed[length - 1U] == '\t' || trimmed[length - 1U] == '\n' ||
               trimmed[length - 1U] == '\r' || trimmed[length - 1U] == '\v' ||
               trimmed[length - 1U] == '\f')) {
            sender->iface[--length] = '\0';
        }
         while (*trimmed == ' ' || *trimmed == '\t' || *trimmed == '\n' ||
               *trimmed == '\r' || *trimmed == '\v' || *trimmed == '\f') {
            ++trimmed;
        }
        if (*trimmed != '\0' && inet_pton(AF_INET, trimmed, &interface_address) == 1) {
            (void)setsockopt(sender->sock, IPPROTO_IP, IP_MULTICAST_IF,
                             (const char *)&interface_address,
                             (int)sizeof(interface_address));
        }
    }

    return true;
}
void ExternalTrackCommandSender_close(ExternalTrackCommandSender *sender)
{
    if (sender == NULL) {
        return;
    }
    if (sender->sock != ETS_INVALID_SOCKET) {
        (void)ets_close_socket(sender->sock);
        sender->sock = ETS_INVALID_SOCKET;
    }
    free(sender->group_ip);
    free(sender->iface);
    sender->group_ip = NULL;
    sender->iface = NULL;
}
static bool ets_send_payload(ExternalTrackCommandSender *sender,
                             const char *payload)
{
    struct sockaddr_in destination;
    size_t payload_length;
    int sent;

    if (sender == NULL || !sender->enabled ||
        sender->sock == ETS_INVALID_SOCKET || sender->group_ip == NULL) {
        return false;
    }

    memset(&destination, 0, sizeof(destination));
    destination.sin_family = AF_INET;
    destination.sin_port = htons((unsigned short)sender->port);

    /* inet_addr supports numeric IPv4 addresses; gethostbyname preserves the
       Python socket.sendto hostname convenience for ordinary IPv4 hostnames. */
    destination.sin_addr.s_addr = inet_addr(sender->group_ip);
    if (destination.sin_addr.s_addr == INADDR_NONE) {
        struct hostent *host = gethostbyname(sender->group_ip);
        if (host == NULL || host->h_addrtype != AF_INET ||
            host->h_length != (int)sizeof(destination.sin_addr) ||
            host->h_addr_list == NULL || host->h_addr_list[0] == NULL) {
            return false;
        }
        memcpy(&destination.sin_addr, host->h_addr_list[0],
               sizeof(destination.sin_addr));
    }

    payload_length = strlen(payload);
    if (payload_length > (size_t)0x7fffffff) {
        return false;
    }
    sent = sendto(sender->sock, payload, (int)payload_length, 0,
                  (struct sockaddr *)&destination, (int)sizeof(destination));
    return sent != -1;
}

bool ExternalTrackCommandSender_send_start(
    ExternalTrackCommandSender *sender,
    int cam_id,
    int x,
    int y,
    const ExternalTrackBox *box)
{
    char payload[512];
    int length;

    if (box != NULL) {
        length = snprintf(payload, sizeof(payload),
            "{\"type\":\"external_track\",\"cam_id\":%d,\"x\":%d,\"y\":%d,\"command\":\"start\",\"center_x\":%d,\"center_y\":%d,\"box_x1\":%d,\"box_y1\":%d,\"box_x2\":%d,\"box_y2\":%d,\"box_w\":%d,\"box_h\":%d}",
            cam_id, x, y, x, y, box->x1, box->y1, box->x2, box->y2,
            box->w, box->h);
    } else {
        length = snprintf(payload, sizeof(payload),
            "{\"type\":\"external_track\",\"cam_id\":%d,\"x\":%d,\"y\":%d,\"command\":\"start\"}",
            cam_id, x, y);
    }

    if (length < 0 || (size_t)length >= sizeof(payload)) {
        return false;
    }
    return ets_send_payload(sender, payload);
}

bool ExternalTrackCommandSender_send_drop(
    ExternalTrackCommandSender *sender,
    int cam_id)
{
    char payload[256];
    int length = snprintf(payload, sizeof(payload),
        "{\"type\":\"external_track\",\"cam_id\":%d,\"command\":\"drop\"}",
        cam_id);

    if (length < 0 || (size_t)length >= sizeof(payload)) {
        return false;
    }
    return ets_send_payload(sender, payload);
}

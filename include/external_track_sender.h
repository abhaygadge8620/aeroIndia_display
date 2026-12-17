#ifndef MAIN_DISPLAY_EXTERNAL_TRACK_SENDER_H
#define MAIN_DISPLAY_EXTERNAL_TRACK_SENDER_H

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

typedef int ets_socket_t;

typedef struct ExternalTrackBox {
    int x1;
    int y1;
    int x2;
    int y2;
    int w;
    int h;
} ExternalTrackBox;

typedef struct ExternalTrackCommandSender {
    char *group_ip;
    int port;
    int ttl;
    char *iface;
    bool enabled;
    ets_socket_t sock;
} ExternalTrackCommandSender;

#ifdef __cplusplus
extern "C"
#endif
bool ExternalTrackCommandSender_init(
    ExternalTrackCommandSender *sender,
    const char *group_ip,
    int port,
    int ttl,
    const char *iface,
    bool enabled);

#ifdef __cplusplus
extern "C"
#endif
void ExternalTrackCommandSender_close(ExternalTrackCommandSender *sender);

#ifdef __cplusplus
extern "C"
#endif
bool ExternalTrackCommandSender_send_start(
    ExternalTrackCommandSender *sender,
    int cam_id,
    int x,
    int y,
    const ExternalTrackBox *box);

#ifdef __cplusplus
extern "C"
#endif
bool ExternalTrackCommandSender_send_drop(
    ExternalTrackCommandSender *sender,
    int cam_id);

#endif

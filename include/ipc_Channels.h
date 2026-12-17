#ifndef MAIN_DISPLAY_IPC_CHANNELS_H
#define MAIN_DISPLAY_IPC_CHANNELS_H

#include <stdbool.h>

#include <stddef.h>

#include <stdint.h>

#include <stdatomic.h>

#include <stdio.h>

#include <stdlib.h>

#include <string.h>

#include <dlfcn.h>


#define IPC_JSON_MAX_DEPTH 512U

#define IPC_ZMQ_MSG_SIZE 64U

typedef void *IpcLibrary;

typedef void *IpcSymbol;

typedef enum
{
    IPC_JSON_NULL,
    IPC_JSON_BOOLEAN,
    IPC_JSON_NUMBER,
    IPC_JSON_STRING,
    IPC_JSON_ARRAY,
    IPC_JSON_OBJECT
} IpcJsonType;

typedef struct IpcJsonValue IpcJsonValue;

typedef struct
{
    IpcJsonValue **items;
    size_t count;
    size_t capacity;
} IpcJsonArray;

typedef struct
{
    char *key;
    size_t key_length;
    IpcJsonValue *value;
} IpcJsonMember;

typedef struct
{
    IpcJsonMember *members;
    size_t count;
    size_t capacity;
} IpcJsonObject;

struct IpcJsonValue
{
    IpcJsonType type;
    union
    {
        bool boolean;
        char *number;
        struct
        {
            char *data;
            size_t length;
        } string;
        IpcJsonArray array;
        IpcJsonObject object;
    } as;
};

typedef union
{
    unsigned char storage[IPC_ZMQ_MSG_SIZE];
    long double alignment;
    void *pointer_alignment;
    uint64_t integer_alignment;
} IpcZmqMessage;

typedef struct
{
    IpcLibrary library;
    void *(*ctx_new)(void);
    int (*ctx_term)(void *);
    void *(*socket)(void *, int);
    int (*close)(void *);
    int (*bind)(void *, const char *);
    int (*connect)(void *, const char *);
    int (*setsockopt)(void *, int, const void *, size_t);
    int (*send)(void *, const void *, size_t, int);
    int (*msg_init)(IpcZmqMessage *);
    int (*msg_recv)(IpcZmqMessage *, void *, int);
    size_t (*msg_size)(const IpcZmqMessage *);
    void *(*msg_data)(IpcZmqMessage *);
    int (*msg_close)(IpcZmqMessage *);
    int (*errno_fn)(void);
    const char *(*strerror_fn)(int);
} IpcZmqApi;

typedef struct
{
    IpcZmqApi *api;
    void *context;
    bool owns_context;
    char last_error[256];
} IPCChannel;

typedef struct
{
    IPCChannel *channel;
    void *socket;
} IPCSocket;

typedef enum
{
    IPC_RECEIVE_OK,
    IPC_RECEIVE_AGAIN,
    IPC_RECEIVE_ERROR
} IPCReceiveStatus;

typedef struct
{
    IPCReceiveStatus status;
    char *topic;
    size_t topic_length;
    IpcJsonValue *data;
} IPCReceiveResult;

typedef struct
{
    char *data;
    size_t length;
    size_t capacity;
    bool failed;
} IpcBuffer;

typedef struct
{
    const unsigned char *cursor;
    char error[128];
    unsigned int depth;
} IpcJsonParser;

#ifdef __cplusplus
extern "C"
#endif
IpcJsonValue *ipc_json_new_null(void);

#ifdef __cplusplus
extern "C"
#endif
IpcJsonValue *ipc_json_new_boolean(bool boolean);

#ifdef __cplusplus
extern "C"
#endif
IpcJsonValue *ipc_json_new_number(const char *number_literal);

#ifdef __cplusplus
extern "C"
#endif
IpcJsonValue *ipc_json_new_string_n(const char *string, size_t length);

#ifdef __cplusplus
extern "C"
#endif
IpcJsonValue *ipc_json_new_string(const char *string);

#ifdef __cplusplus
extern "C"
#endif
IpcJsonValue *ipc_json_new_array(void);

#ifdef __cplusplus
extern "C"
#endif
IpcJsonValue *ipc_json_new_object(void);

#ifdef __cplusplus
extern "C"
#endif
void ipc_json_free(IpcJsonValue *value);

#ifdef __cplusplus
extern "C"
#endif
bool ipc_json_array_append(IpcJsonValue *array, IpcJsonValue *value);

#ifdef __cplusplus
extern "C"
#endif
bool ipc_json_object_set(IpcJsonValue *object,
                         const char *key,
                         IpcJsonValue *value);

#ifdef __cplusplus
extern "C"
#endif
bool ipc_json_object_set_n(IpcJsonValue *object,
                           const char *key,
                           size_t key_length,
                           IpcJsonValue *value);

#ifdef __cplusplus
extern "C"
#endif
char *ipc_json_dumps(const IpcJsonValue *value);

#ifdef __cplusplus
extern "C"
#endif
void ipc_json_string_free(char *string);

#ifdef __cplusplus
extern "C"
#endif
IpcJsonValue *ipc_json_loads(const char *json, char *error, size_t error_size);

#ifdef __cplusplus
extern "C"
#endif
bool ipc_channel_init(IPCChannel *channel, void *context);

#ifdef __cplusplus
extern "C"
#endif
const char *ipc_channel_last_error(const IPCChannel *channel);

#ifdef __cplusplus
extern "C"
#endif
IPCSocket *ipc_channel_create_publisher(IPCChannel *channel, int port);

#ifdef __cplusplus
extern "C"
#endif
IPCSocket *ipc_channel_create_publisher_default(IPCChannel *channel);

#ifdef __cplusplus
extern "C"
#endif
IPCSocket *ipc_channel_create_subscriber(IPCChannel *channel,
                                         int port,
                                         const char *topic_filter);

#ifdef __cplusplus
extern "C"
#endif
IPCSocket *ipc_channel_create_subscriber_default(IPCChannel *channel);

#ifdef __cplusplus
extern "C"
#endif
IPCSocket *ipc_channel_create_push(IPCChannel *channel, int port);

#ifdef __cplusplus
extern "C"
#endif
IPCSocket *ipc_channel_create_push_default(IPCChannel *channel);

#ifdef __cplusplus
extern "C"
#endif
IPCSocket *ipc_channel_create_pull(IPCChannel *channel, int port);

#ifdef __cplusplus
extern "C"
#endif
IPCSocket *ipc_channel_create_pull_default(IPCChannel *channel);

#ifdef __cplusplus
extern "C"
#endif
bool ipc_socket_close(IPCSocket *socket);

#ifdef __cplusplus
extern "C"
#endif
bool ipc_channel_close(IPCChannel *channel);

#ifdef __cplusplus
extern "C"
#endif
bool ipc_channel_send_json(IPCSocket *socket,
                           const char *topic,
                           const IpcJsonValue *data);

#ifdef __cplusplus
extern "C"
#endif
IPCReceiveResult ipc_channel_receive_json(IPCSocket *socket, int flags);

#ifdef __cplusplus
extern "C"
#endif
void ipc_receive_result_clear(IPCReceiveResult *result);

#endif

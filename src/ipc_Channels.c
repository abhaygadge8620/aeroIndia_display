
#include "ipc_Channels.h"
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

_Static_assert(sizeof(IpcZmqMessage) == IPC_ZMQ_MSG_SIZE,
               "ZeroMQ message storage must match zmq_msg_t size");

enum
{
    IPC_ZMQ_PUB = 1,
    IPC_ZMQ_SUB = 2,
    IPC_ZMQ_PULL = 7,
    IPC_ZMQ_PUSH = 8,
    IPC_ZMQ_SUBSCRIBE = 6,
    IPC_ZMQ_DONTWAIT = 1,
    IPC_ZMQ_EAGAIN = 11
};

static IpcZmqApi zmq_api;
static bool zmq_api_attempted;
static bool zmq_api_ready;
static atomic_flag zmq_api_lock = ATOMIC_FLAG_INIT;
static char zmq_load_error[256];

static void set_error(char *destination, size_t capacity, const char *message)
{
    if (destination == NULL || capacity == 0)
        return;
    if (message == NULL)
        message = "unknown error";
    (void)snprintf(destination, capacity, "%s", message);
}

static IpcSymbol library_symbol(IpcLibrary library, const char *name)
{
    return dlsym(library, name);
}

static IpcLibrary open_zmq_library(void)
{
    static const char *const names[] = {
        "libzmq.so.5",
        "libzmq.so"
    };
    size_t index;
    for (index = 0; index < sizeof(names) / sizeof(names[0]); ++index)
    {
        IpcLibrary library = dlopen(names[index], RTLD_NOW | RTLD_LOCAL);
        if (library != NULL)
            return library;
    }
    set_error(zmq_load_error, sizeof(zmq_load_error),
              "unable to load libzmq shared library");
    return NULL;
}

#define IPC_LOAD_SYMBOL(api_pointer, member, symbol_name)                    \
    do                                                                       \
    {                                                                        \
        IpcSymbol symbol_ = library_symbol((api_pointer)->library,           \
                                            (symbol_name));                  \
        if (symbol_ == NULL || sizeof((api_pointer)->member) != sizeof(symbol_)) \
            goto missing_symbol;                                             \
        memcpy(&(api_pointer)->member, &symbol_, sizeof(symbol_));            \
    } while (0)

static bool load_zmq_api(void)
{
    IpcZmqApi *api = &zmq_api;
    while (atomic_flag_test_and_set_explicit(&zmq_api_lock,
                                             memory_order_acquire))
    {
    }
    if (zmq_api_attempted)
    {
        bool ready = zmq_api_ready;
        atomic_flag_clear_explicit(&zmq_api_lock, memory_order_release);
        return ready;
    }
    zmq_api_attempted = true;
    api->library = open_zmq_library();
    if (api->library == NULL)
    {
        atomic_flag_clear_explicit(&zmq_api_lock, memory_order_release);
        return false;
    }

    IPC_LOAD_SYMBOL(api, ctx_new, "zmq_ctx_new");
    IPC_LOAD_SYMBOL(api, ctx_term, "zmq_ctx_term");
    IPC_LOAD_SYMBOL(api, socket, "zmq_socket");
    IPC_LOAD_SYMBOL(api, close, "zmq_close");
    IPC_LOAD_SYMBOL(api, bind, "zmq_bind");
    IPC_LOAD_SYMBOL(api, connect, "zmq_connect");
    IPC_LOAD_SYMBOL(api, setsockopt, "zmq_setsockopt");
    IPC_LOAD_SYMBOL(api, send, "zmq_send");
    IPC_LOAD_SYMBOL(api, msg_init, "zmq_msg_init");
    IPC_LOAD_SYMBOL(api, msg_recv, "zmq_msg_recv");
    IPC_LOAD_SYMBOL(api, msg_size, "zmq_msg_size");
    IPC_LOAD_SYMBOL(api, msg_data, "zmq_msg_data");
    IPC_LOAD_SYMBOL(api, msg_close, "zmq_msg_close");
    IPC_LOAD_SYMBOL(api, errno_fn, "zmq_errno");
    IPC_LOAD_SYMBOL(api, strerror_fn, "zmq_strerror");
    zmq_api_ready = true;
    atomic_flag_clear_explicit(&zmq_api_lock, memory_order_release);
    return true;

missing_symbol:
    set_error(zmq_load_error, sizeof(zmq_load_error),
              "libzmq is missing a required ZeroMQ API function");
    atomic_flag_clear_explicit(&zmq_api_lock, memory_order_release);
    return false;
}

#undef IPC_LOAD_SYMBOL

static void channel_set_zmq_error(IPCChannel *channel, const char *operation)
{
    int error_code = channel->api->errno_fn();
    const char *description = channel->api->strerror_fn(error_code);
    (void)snprintf(channel->last_error, sizeof(channel->last_error),
                   "%s: %s", operation,
                   description == NULL ? "ZeroMQ error" : description);
}

static IpcJsonValue *json_new(IpcJsonType type)
{
    IpcJsonValue *value = (IpcJsonValue *)calloc(1, sizeof(*value));
    if (value != NULL)
        value->type = type;
    return value;
}

IpcJsonValue *ipc_json_new_null(void)
{
    return json_new(IPC_JSON_NULL);
}

IpcJsonValue *ipc_json_new_boolean(bool boolean)
{
    IpcJsonValue *value = json_new(IPC_JSON_BOOLEAN);
    if (value != NULL)
        value->as.boolean = boolean;
    return value;
}

IpcJsonValue *ipc_json_new_number(const char *number_literal)
{
    IpcJsonValue *value;
    if (number_literal == NULL)
        return NULL;
    value = json_new(IPC_JSON_NUMBER);
    if (value == NULL)
        return NULL;
    value->as.number = (char *)malloc(strlen(number_literal) + 1);
    if (value->as.number == NULL)
    {
        free(value);
        return NULL;
    }
    strcpy(value->as.number, number_literal);
    return value;
}

IpcJsonValue *ipc_json_new_string_n(const char *string, size_t length)
{
    IpcJsonValue *value;
    if (string == NULL && length != 0)
        return NULL;
    value = json_new(IPC_JSON_STRING);
    if (value == NULL)
        return NULL;
    value->as.string.length = length;
    value->as.string.data = (char *)malloc(value->as.string.length + 1);
    if (value->as.string.data == NULL)
    {
        free(value);
        return NULL;
    }
    if (length != 0)
        memcpy(value->as.string.data, string, length);
    value->as.string.data[length] = '\0';
    return value;
}

IpcJsonValue *ipc_json_new_string(const char *string)
{
    return string == NULL
               ? NULL
               : ipc_json_new_string_n(string, strlen(string));
}

IpcJsonValue *ipc_json_new_array(void)
{
    return json_new(IPC_JSON_ARRAY);
}

IpcJsonValue *ipc_json_new_object(void)
{
    return json_new(IPC_JSON_OBJECT);
}

void ipc_json_free(IpcJsonValue *value)
{
    size_t index;
    if (value == NULL)
        return;
    switch (value->type)
    {
    case IPC_JSON_NUMBER:
        free(value->as.number);
        break;
    case IPC_JSON_STRING:
        free(value->as.string.data);
        break;
    case IPC_JSON_ARRAY:
        for (index = 0; index < value->as.array.count; ++index)
            ipc_json_free(value->as.array.items[index]);
        free(value->as.array.items);
        break;
    case IPC_JSON_OBJECT:
        for (index = 0; index < value->as.object.count; ++index)
        {
            free(value->as.object.members[index].key);
            ipc_json_free(value->as.object.members[index].value);
        }
        free(value->as.object.members);
        break;
    case IPC_JSON_NULL:
    case IPC_JSON_BOOLEAN:
        break;
    }
    free(value);
}

static bool grow_array(void **items, size_t *capacity,
                       size_t count, size_t item_size)
{
    size_t new_capacity;
    void *grown;
    if (count < *capacity)
        return true;
    new_capacity = *capacity == 0 ? 4 : *capacity * 2;
    if (new_capacity < *capacity || new_capacity > SIZE_MAX / item_size)
        return false;
    grown = realloc(*items, new_capacity * item_size);
    if (grown == NULL)
        return false;
    *items = grown;
    *capacity = new_capacity;
    return true;
}

bool ipc_json_array_append(IpcJsonValue *array, IpcJsonValue *value)
{
    if (array == NULL || array->type != IPC_JSON_ARRAY || value == NULL)
        return false;
    if (!grow_array((void **)&array->as.array.items,
                    &array->as.array.capacity, array->as.array.count,
                    sizeof(*array->as.array.items)))
        return false;
    array->as.array.items[array->as.array.count++] = value;
    return true;
}

static bool object_set_bytes(IpcJsonValue *object,
                             const char *key,
                             size_t key_length,
                             IpcJsonValue *value)
{
    size_t index;
    IpcJsonMember *member;
    char *key_copy;
    if (object == NULL || object->type != IPC_JSON_OBJECT ||
        key == NULL || value == NULL)
        return false;
    for (index = 0; index < object->as.object.count; ++index)
        if (object->as.object.members[index].key_length == key_length &&
            memcmp(object->as.object.members[index].key, key, key_length) == 0)
        {
            ipc_json_free(object->as.object.members[index].value);
            object->as.object.members[index].value = value;
            return true;
        }
    key_copy = (char *)malloc(key_length + 1);
    if (key_copy == NULL)
        return false;
    memcpy(key_copy, key, key_length);
    key_copy[key_length] = '\0';
    if (!grow_array((void **)&object->as.object.members,
                    &object->as.object.capacity, object->as.object.count,
                    sizeof(*object->as.object.members)))
    {
        free(key_copy);
        return false;
    }
    member = &object->as.object.members[object->as.object.count++];
    member->key = key_copy;
    member->key_length = key_length;
    member->value = value;
    return true;
}

bool ipc_json_object_set(IpcJsonValue *object,
                         const char *key,
                         IpcJsonValue *value)
{
    if (key == NULL)
        return false;
    return object_set_bytes(object, key, strlen(key), value);
}

bool ipc_json_object_set_n(IpcJsonValue *object,
                           const char *key,
                           size_t key_length,
                           IpcJsonValue *value)
{
    if (key == NULL && key_length != 0)
        return false;
    return object_set_bytes(object, key == NULL ? "" : key,
                            key_length, value);
}

static bool buffer_reserve(IpcBuffer *buffer, size_t extra)
{
    size_t needed;
    size_t capacity;
    char *grown;
    if (extra > SIZE_MAX - buffer->length - 1)
        return false;
    needed = buffer->length + extra + 1;
    if (needed <= buffer->capacity)
        return true;
    capacity = buffer->capacity == 0 ? 64 : buffer->capacity;
    while (capacity < needed)
    {
        if (capacity > SIZE_MAX / 2)
        {
            capacity = needed;
            break;
        }
        capacity *= 2;
    }
    grown = (char *)realloc(buffer->data, capacity);
    if (grown == NULL)
        return false;
    buffer->data = grown;
    buffer->capacity = capacity;
    return true;
}

static bool buffer_append_bytes(IpcBuffer *buffer,
                                const char *bytes,
                                size_t length)
{
    if (!buffer_reserve(buffer, length))
    {
        buffer->failed = true;
        return false;
    }
    memcpy(buffer->data + buffer->length, bytes, length);
    buffer->length += length;
    buffer->data[buffer->length] = '\0';
    return true;
}

static bool buffer_append_char(IpcBuffer *buffer, char character)
{
    return buffer_append_bytes(buffer, &character, 1);
}

static bool buffer_append_codepoint(IpcBuffer *buffer, uint32_t codepoint)
{
    char encoded[4];
    size_t length;
    if (codepoint <= 0x7F)
    {
        encoded[0] = (char)codepoint;
        length = 1;
    }
    else if (codepoint <= 0x7FF)
    {
        encoded[0] = (char)(0xC0 | (codepoint >> 6));
        encoded[1] = (char)(0x80 | (codepoint & 0x3F));
        length = 2;
    }
    else if (codepoint <= 0xFFFF)
    {
        encoded[0] = (char)(0xE0 | (codepoint >> 12));
        encoded[1] = (char)(0x80 | ((codepoint >> 6) & 0x3F));
        encoded[2] = (char)(0x80 | (codepoint & 0x3F));
        length = 3;
    }
    else if (codepoint <= 0x10FFFF)
    {
        encoded[0] = (char)(0xF0 | (codepoint >> 18));
        encoded[1] = (char)(0x80 | ((codepoint >> 12) & 0x3F));
        encoded[2] = (char)(0x80 | ((codepoint >> 6) & 0x3F));
        encoded[3] = (char)(0x80 | (codepoint & 0x3F));
        length = 4;
    }
    else
        return false;
    return buffer_append_bytes(buffer, encoded, length);
}

static bool utf8_next(const unsigned char *text,
                      size_t remaining,
                      uint32_t *codepoint,
                      size_t *consumed)
{
    unsigned char first;
    uint32_t value;
    size_t count;
    size_t index;
    if (remaining == 0)
        return false;
    first = text[0];
    if (first < 0x80)
    {
        *codepoint = first;
        *consumed = 1;
        return true;
    }
    if (first >= 0xC2 && first <= 0xDF)
    {
        value = first & 0x1F;
        count = 2;
    }
    else if (first >= 0xE0 && first <= 0xEF)
    {
        value = first & 0x0F;
        count = 3;
    }
    else if (first >= 0xF0 && first <= 0xF4)
    {
        value = first & 0x07;
        count = 4;
    }
    else
        return false;
    if (remaining < count)
        return false;
    for (index = 1; index < count; ++index)
    {
        if ((text[index] & 0xC0) != 0x80)
            return false;
        value = (value << 6) | (text[index] & 0x3F);
    }
    if ((count == 3 && value < 0x800) ||
        (count == 4 && value < 0x10000) ||
        value > 0x10FFFF)
        return false;
    *codepoint = value;
    *consumed = count;
    return true;
}

static bool append_hex_escape(IpcBuffer *buffer, uint16_t value)
{
    static const char digits[] = "0123456789abcdef";
    char escaped[6] = {'\\', 'u', 0, 0, 0, 0};
    escaped[2] = digits[(value >> 12) & 0xF];
    escaped[3] = digits[(value >> 8) & 0xF];
    escaped[4] = digits[(value >> 4) & 0xF];
    escaped[5] = digits[value & 0xF];
    return buffer_append_bytes(buffer, escaped, sizeof(escaped));
}

static bool serialize_string(IpcBuffer *buffer,
                             const char *string,
                             size_t length)
{
    const unsigned char *text = (const unsigned char *)string;
    size_t offset = 0;
    if (!buffer_append_char(buffer, '"'))
        return false;
    while (offset < length)
    {
        uint32_t codepoint;
        size_t consumed;
        if (!utf8_next(text + offset, length - offset,
                       &codepoint, &consumed))
            return false;
        offset += consumed;
        switch (codepoint)
        {
        case '"':
            if (!buffer_append_bytes(buffer, "\\\"", 2))
                return false;
            break;
        case '\\':
            if (!buffer_append_bytes(buffer, "\\\\", 2))
                return false;
            break;
        case '\b':
            if (!buffer_append_bytes(buffer, "\\b", 2))
                return false;
            break;
        case '\f':
            if (!buffer_append_bytes(buffer, "\\f", 2))
                return false;
            break;
        case '\n':
            if (!buffer_append_bytes(buffer, "\\n", 2))
                return false;
            break;
        case '\r':
            if (!buffer_append_bytes(buffer, "\\r", 2))
                return false;
            break;
        case '\t':
            if (!buffer_append_bytes(buffer, "\\t", 2))
                return false;
            break;
        default:
            if (codepoint < 0x20)
            {
                if (!append_hex_escape(buffer, (uint16_t)codepoint))
                    return false;
            }
            else if (codepoint < 0x80)
            {
                if (!buffer_append_char(buffer, (char)codepoint))
                    return false;
            }
            else if (codepoint <= 0xFFFF)
            {
                if (!append_hex_escape(buffer, (uint16_t)codepoint))
                    return false;
            }
            else
            {
                uint32_t adjusted = codepoint - 0x10000;
                uint16_t high = (uint16_t)(0xD800 + (adjusted >> 10));
                uint16_t low = (uint16_t)(0xDC00 + (adjusted & 0x3FF));
                if (!append_hex_escape(buffer, high) ||
                    !append_hex_escape(buffer, low))
                    return false;
            }
            break;
        }
    }
    return buffer_append_char(buffer, '"');
}

static bool valid_number_literal(const char *text)
{
    const unsigned char *cursor = (const unsigned char *)text;
    if (strcmp(text, "NaN") == 0 || strcmp(text, "Infinity") == 0 ||
        strcmp(text, "-Infinity") == 0)
        return true;
    if (*cursor == '-')
        ++cursor;
    if (*cursor == '0')
        ++cursor;
    else
    {
        if (*cursor < '1' || *cursor > '9')
            return false;
        do
            ++cursor;
        while (*cursor >= '0' && *cursor <= '9');
    }
    if (*cursor == '.')
    {
        ++cursor;
        if (*cursor < '0' || *cursor > '9')
            return false;
        do
            ++cursor;
        while (*cursor >= '0' && *cursor <= '9');
    }
    if (*cursor == 'e' || *cursor == 'E')
    {
        ++cursor;
        if (*cursor == '+' || *cursor == '-')
            ++cursor;
        if (*cursor < '0' || *cursor > '9')
            return false;
        do
            ++cursor;
        while (*cursor >= '0' && *cursor <= '9');
    }
    return *cursor == '\0';
}

static bool serialize_value(IpcBuffer *buffer,
                            const IpcJsonValue *value,
                            unsigned int depth)
{
    size_t index;
    if (value == NULL || depth > IPC_JSON_MAX_DEPTH)
        return false;
    switch (value->type)
    {
    case IPC_JSON_NULL:
        return buffer_append_bytes(buffer, "null", 4);
    case IPC_JSON_BOOLEAN:
        return value->as.boolean
                   ? buffer_append_bytes(buffer, "true", 4)
                   : buffer_append_bytes(buffer, "false", 5);
    case IPC_JSON_NUMBER:
        return valid_number_literal(value->as.number) &&
               buffer_append_bytes(buffer, value->as.number,
                                   strlen(value->as.number));
    case IPC_JSON_STRING:
        return serialize_string(buffer, value->as.string.data,
                                value->as.string.length);
    case IPC_JSON_ARRAY:
        if (!buffer_append_char(buffer, '['))
            return false;
        for (index = 0; index < value->as.array.count; ++index)
        {
            if (index != 0 && !buffer_append_bytes(buffer, ", ", 2))
                return false;
            if (!serialize_value(buffer, value->as.array.items[index],
                                 depth + 1))
                return false;
        }
        return buffer_append_char(buffer, ']');
    case IPC_JSON_OBJECT:
        if (!buffer_append_char(buffer, '{'))
            return false;
        for (index = 0; index < value->as.object.count; ++index)
        {
            if (index != 0 && !buffer_append_bytes(buffer, ", ", 2))
                return false;
            if (!serialize_string(buffer,
                                  value->as.object.members[index].key,
                                  value->as.object.members[index].key_length) ||
                !buffer_append_bytes(buffer, ": ", 2) ||
                !serialize_value(buffer,
                                 value->as.object.members[index].value,
                                 depth + 1))
                return false;
        }
        return buffer_append_char(buffer, '}');
    }
    return false;
}

char *ipc_json_dumps(const IpcJsonValue *value)
{
    IpcBuffer buffer = {NULL, 0, 0, false};
    if (!serialize_value(&buffer, value, 0) || buffer.failed)
    {
        free(buffer.data);
        return NULL;
    }
    if (buffer.data == NULL)
    {
        buffer.data = (char *)malloc(1);
        if (buffer.data == NULL)
            return NULL;
        buffer.data[0] = '\0';
    }
    return buffer.data;
}

void ipc_json_string_free(char *string)
{
    free(string);
}

static void parser_error(IpcJsonParser *parser, const char *message)
{
    if (parser->error[0] == '\0')
        set_error(parser->error, sizeof(parser->error), message);
}

static void parser_skip_whitespace(IpcJsonParser *parser)
{
    while (*parser->cursor == ' ' || *parser->cursor == '\t' ||
           *parser->cursor == '\r' || *parser->cursor == '\n')
        ++parser->cursor;
}

static int hex_value(unsigned char character)
{
    if (character >= '0' && character <= '9')
        return character - '0';
    if (character >= 'a' && character <= 'f')
        return character - 'a' + 10;
    if (character >= 'A' && character <= 'F')
        return character - 'A' + 10;
    return -1;
}

static bool parse_hex_quad(IpcJsonParser *parser, uint16_t *value)
{
    unsigned int index;
    uint16_t result = 0;
    for (index = 0; index < 4; ++index)
    {
        if (parser->cursor[index] == '\0')
        {
            parser_error(parser, "incomplete Unicode escape");
            return false;
        }
        int digit = hex_value(parser->cursor[index]);
        if (digit < 0)
        {
            parser_error(parser, "invalid Unicode escape");
            return false;
        }
        result = (uint16_t)((result << 4) | (uint16_t)digit);
    }
    parser->cursor += 4;
    *value = result;
    return true;
}

static char *parse_json_string(IpcJsonParser *parser, size_t *string_length)
{
    IpcBuffer buffer = {NULL, 0, 0, false};
    if (*parser->cursor != '"')
    {
        parser_error(parser, "expected a JSON string");
        return NULL;
    }
    ++parser->cursor;
    while (*parser->cursor != '\0' && *parser->cursor != '"')
    {
        unsigned char character = *parser->cursor++;
        if (character == '\\')
        {
            uint32_t codepoint;
            unsigned char escaped = *parser->cursor++;
            switch (escaped)
            {
            case '"':
            case '\\':
            case '/':
                if (!buffer_append_char(&buffer, (char)escaped))
                    goto allocation_failure;
                continue;
            case 'b':
                character = '\b';
                break;
            case 'f':
                character = '\f';
                break;
            case 'n':
                character = '\n';
                break;
            case 'r':
                character = '\r';
                break;
            case 't':
                character = '\t';
                break;
            case 'u':
            {
                uint16_t high;
                if (!parse_hex_quad(parser, &high))
                    goto parse_failure;
                codepoint = high;
                if (high >= 0xD800 && high <= 0xDBFF &&
                    parser->cursor[0] == '\\' &&
                    parser->cursor[1] == 'u')
                {
                    IpcJsonParser lookahead = *parser;
                    uint16_t low;
                    lookahead.cursor += 2;
                    lookahead.error[0] = '\0';
                    if (parse_hex_quad(&lookahead, &low) &&
                        low >= 0xDC00 && low <= 0xDFFF)
                    {
                        *parser = lookahead;
                        codepoint = 0x10000 +
                                    (((uint32_t)high - 0xD800) << 10) +
                                    ((uint32_t)low - 0xDC00);
                    }
                }
                if (!buffer_append_codepoint(&buffer, codepoint))
                    goto allocation_failure;
                continue;
            }
            default:
                parser_error(parser, "invalid JSON string escape");
                goto parse_failure;
            }
        }
        else if (character < 0x20)
        {
            parser_error(parser, "unescaped control character in JSON string");
            goto parse_failure;
        }
        if (!buffer_append_char(&buffer, (char)character))
            goto allocation_failure;
    }
    if (*parser->cursor != '"')
    {
        parser_error(parser, "unterminated JSON string");
        goto parse_failure;
    }
    ++parser->cursor;
    if (string_length != NULL)
        *string_length = buffer.length;
    if (buffer.data == NULL)
    {
        buffer.data = (char *)malloc(1);
        if (buffer.data == NULL)
            goto allocation_failure;
        buffer.data[0] = '\0';
    }
    return buffer.data;

allocation_failure:
    parser_error(parser, "out of memory while parsing JSON string");
parse_failure:
    free(buffer.data);
    return NULL;
}

static IpcJsonValue *parse_json_value(IpcJsonParser *parser);
static bool valid_utf8_bytes(const unsigned char *text, size_t length);

static IpcJsonValue *parse_json_array(IpcJsonParser *parser)
{
    IpcJsonValue *array = ipc_json_new_array();
    if (array == NULL)
    {
        parser_error(parser, "out of memory while parsing JSON array");
        return NULL;
    }
    ++parser->cursor;
    parser_skip_whitespace(parser);
    if (*parser->cursor == ']')
    {
        ++parser->cursor;
        return array;
    }
    for (;;)
    {
        IpcJsonValue *item = parse_json_value(parser);
        if (item == NULL)
            goto failure;
        if (!ipc_json_array_append(array, item))
        {
            ipc_json_free(item);
            parser_error(parser, "out of memory while parsing JSON array");
            goto failure;
        }
        parser_skip_whitespace(parser);
        if (*parser->cursor == ']')
        {
            ++parser->cursor;
            return array;
        }
        if (*parser->cursor != ',')
        {
            parser_error(parser, "expected ',' or ']' in JSON array");
            goto failure;
        }
        ++parser->cursor;
        parser_skip_whitespace(parser);
    }
failure:
    ipc_json_free(array);
    return NULL;
}

static IpcJsonValue *parse_json_object(IpcJsonParser *parser)
{
    IpcJsonValue *object = ipc_json_new_object();
    if (object == NULL)
    {
        parser_error(parser, "out of memory while parsing JSON object");
        return NULL;
    }
    ++parser->cursor;
    parser_skip_whitespace(parser);
    if (*parser->cursor == '}')
    {
        ++parser->cursor;
        return object;
    }
    for (;;)
    {
        size_t key_length = 0;
        char *key = parse_json_string(parser, &key_length);
        IpcJsonValue *value;
        if (key == NULL)
            goto failure;
        parser_skip_whitespace(parser);
        if (*parser->cursor != ':')
        {
            free(key);
            parser_error(parser, "expected ':' after JSON object key");
            goto failure;
        }
        ++parser->cursor;
        parser_skip_whitespace(parser);
        value = parse_json_value(parser);
        if (value == NULL)
        {
            free(key);
            goto failure;
        }
        if (!object_set_bytes(object, key, key_length, value))
        {
            free(key);
            ipc_json_free(value);
            parser_error(parser, "out of memory while parsing JSON object");
            goto failure;
        }
        free(key);
        parser_skip_whitespace(parser);
        if (*parser->cursor == '}')
        {
            ++parser->cursor;
            return object;
        }
        if (*parser->cursor != ',')
        {
            parser_error(parser, "expected ',' or '}' in JSON object");
            goto failure;
        }
        ++parser->cursor;
        parser_skip_whitespace(parser);
    }
failure:
    ipc_json_free(object);
    return NULL;
}

static IpcJsonValue *parse_json_number(IpcJsonParser *parser)
{
    const unsigned char *start = parser->cursor;
    const unsigned char *cursor = start;
    char *number;
    IpcJsonValue *value;
    if (*cursor == '-')
        ++cursor;
    if (*cursor == '0')
        ++cursor;
    else if (*cursor >= '1' && *cursor <= '9')
    {
        do
            ++cursor;
        while (*cursor >= '0' && *cursor <= '9');
    }
    else
        goto invalid;
    if (*cursor == '.')
    {
        ++cursor;
        if (*cursor < '0' || *cursor > '9')
            goto invalid;
        do
            ++cursor;
        while (*cursor >= '0' && *cursor <= '9');
    }
    if (*cursor == 'e' || *cursor == 'E')
    {
        ++cursor;
        if (*cursor == '+' || *cursor == '-')
            ++cursor;
        if (*cursor < '0' || *cursor > '9')
            goto invalid;
        do
            ++cursor;
        while (*cursor >= '0' && *cursor <= '9');
    }
    number = (char *)malloc((size_t)(cursor - start) + 1);
    if (number == NULL)
    {
        parser_error(parser, "out of memory while parsing JSON number");
        return NULL;
    }
    memcpy(number, start, (size_t)(cursor - start));
    number[cursor - start] = '\0';
    value = json_new(IPC_JSON_NUMBER);
    if (value == NULL)
    {
        free(number);
        parser_error(parser, "out of memory while parsing JSON number");
        return NULL;
    }
    value->as.number = number;
    parser->cursor = cursor;
    return value;

invalid:
    parser_error(parser, "invalid JSON number");
    return NULL;
}

static bool parser_consume(IpcJsonParser *parser, const char *literal)
{
    size_t length = strlen(literal);
    if (strncmp((const char *)parser->cursor, literal, length) != 0)
        return false;
    parser->cursor += length;
    return true;
}

static IpcJsonValue *parse_json_value(IpcJsonParser *parser)
{
    IpcJsonValue *value;
    if (parser->depth >= IPC_JSON_MAX_DEPTH)
    {
        parser_error(parser, "maximum JSON nesting depth exceeded");
        return NULL;
    }
    parser_skip_whitespace(parser);
    ++parser->depth;
    switch (*parser->cursor)
    {
    case 'n':
        if (!parser_consume(parser, "null"))
            break;
        value = ipc_json_new_null();
        goto parsed;
    case 't':
        if (!parser_consume(parser, "true"))
            break;
        value = ipc_json_new_boolean(true);
        goto parsed;
    case 'f':
        if (!parser_consume(parser, "false"))
            break;
        value = ipc_json_new_boolean(false);
        goto parsed;
    case '"':
        value = json_new(IPC_JSON_STRING);
        if (value == NULL)
            break;
        value->as.string.data = parse_json_string(
            parser, &value->as.string.length);
        if (value->as.string.data == NULL)
        {
            ipc_json_free(value);
            value = NULL;
            goto parsed;
        }
        goto parsed;
    case '[':
        value = parse_json_array(parser);
        goto parsed;
    case '{':
        value = parse_json_object(parser);
        goto parsed;
    case '-':
        if (parser_consume(parser, "-Infinity"))
        {
            value = ipc_json_new_number("-Infinity");
            goto parsed;
        }
        value = parse_json_number(parser);
        goto parsed;
    case '0':
    case '1':
    case '2':
    case '3':
    case '4':
    case '5':
    case '6':
    case '7':
    case '8':
    case '9':
        value = parse_json_number(parser);
        goto parsed;
    case 'N':
        if (!parser_consume(parser, "NaN"))
            break;
        value = ipc_json_new_number("NaN");
        goto parsed;
    case 'I':
        if (!parser_consume(parser, "Infinity"))
            break;
        value = ipc_json_new_number("Infinity");
        goto parsed;
    default:
        break;
    }
    parser_error(parser, "invalid JSON value");
    value = NULL;
parsed:
    if (value == NULL && parser->error[0] == '\0')
        parser_error(parser, "out of memory while parsing JSON value");
    --parser->depth;
    return value;
}

IpcJsonValue *ipc_json_loads(const char *json, char *error, size_t error_size)
{
    IpcJsonParser parser;
    IpcJsonValue *value;
    if (error != NULL && error_size != 0)
        error[0] = '\0';
    if (json == NULL)
    {
        set_error(error, error_size, "JSON input is null");
        return NULL;
    }
    if (!valid_utf8_bytes((const unsigned char *)json, strlen(json)))
    {
        set_error(error, error_size, "JSON input is not valid UTF-8");
        return NULL;
    }
    parser.cursor = (const unsigned char *)json;
    parser.error[0] = '\0';
    parser.depth = 0;
    value = parse_json_value(&parser);
    if (value == NULL)
    {
        set_error(error, error_size,
                  parser.error[0] == '\0' ? "invalid JSON value" : parser.error);
        return NULL;
    }
    parser_skip_whitespace(&parser);
    if (*parser.cursor != '\0')
    {
        ipc_json_free(value);
        set_error(error, error_size, "extra data after JSON value");
        return NULL;
    }
    return value;
}

bool ipc_channel_init(IPCChannel *channel, void *context)
{
    if (channel == NULL)
        return false;
    memset(channel, 0, sizeof(*channel));
    if (!load_zmq_api())
    {
        set_error(channel->last_error, sizeof(channel->last_error),
                  zmq_load_error);
        return false;
    }
    channel->api = &zmq_api;
    if (context != NULL)
    {
        channel->context = context;
        channel->owns_context = false;
    }
    else
    {
        channel->context = channel->api->ctx_new();
        if (channel->context == NULL)
        {
            channel_set_zmq_error(channel, "zmq_ctx_new");
            return false;
        }
        channel->owns_context = true;
    }
    return true;
}

const char *ipc_channel_last_error(const IPCChannel *channel)
{
    if (channel == NULL)
        return "IPC channel is null";
    return channel->last_error;
}

static IPCSocket *create_socket(IPCChannel *channel,
                                int socket_type,
                                int port,
                                bool bind_socket,
                                const char *topic_filter)
{
    IPCSocket *result;
    char endpoint[64];
    void *socket;
    int status;
    if (channel == NULL || channel->api == NULL || channel->context == NULL)
    {
        if (channel != NULL)
            set_error(channel->last_error, sizeof(channel->last_error),
                      "IPC channel is not initialized");
        return NULL;
    }
    if (port < 0 || port > 65535)
    {
        set_error(channel->last_error, sizeof(channel->last_error),
                  "port must be between 0 and 65535");
        return NULL;
    }
    socket = channel->api->socket(channel->context, socket_type);
    if (socket == NULL)
    {
        channel_set_zmq_error(channel, "zmq_socket");
        return NULL;
    }
    (void)snprintf(endpoint, sizeof(endpoint), "tcp://%s:%d",
                   bind_socket ? "*" : "localhost", port);
    status = bind_socket
                 ? channel->api->bind(socket, endpoint)
                 : channel->api->connect(socket, endpoint);
    if (status != 0)
    {
        channel_set_zmq_error(channel, bind_socket ? "zmq_bind" : "zmq_connect");
        (void)channel->api->close(socket);
        return NULL;
    }
    if (socket_type == IPC_ZMQ_SUB)
    {
        size_t filter_length = strlen(topic_filter == NULL ? "" : topic_filter);
        status = channel->api->setsockopt(
            socket, IPC_ZMQ_SUBSCRIBE,
            topic_filter == NULL ? "" : topic_filter, filter_length);
        if (status != 0)
        {
            channel_set_zmq_error(channel, "zmq_setsockopt(ZMQ_SUBSCRIBE)");
            (void)channel->api->close(socket);
            return NULL;
        }
    }
    result = (IPCSocket *)malloc(sizeof(*result));
    if (result == NULL)
    {
        set_error(channel->last_error, sizeof(channel->last_error),
                  "out of memory while creating IPC socket");
        (void)channel->api->close(socket);
        return NULL;
    }
    result->channel = channel;
    result->socket = socket;
    channel->last_error[0] = '\0';
    return result;
}

IPCSocket *ipc_channel_create_publisher(IPCChannel *channel, int port)
{
    return create_socket(channel, IPC_ZMQ_PUB, port, true, NULL);
}

IPCSocket *ipc_channel_create_publisher_default(IPCChannel *channel)
{
    return ipc_channel_create_publisher(channel, 5555);
}

IPCSocket *ipc_channel_create_subscriber(IPCChannel *channel,
                                         int port,
                                         const char *topic_filter)
{
    return create_socket(channel, IPC_ZMQ_SUB, port, false,
                         topic_filter == NULL ? "" : topic_filter);
}

IPCSocket *ipc_channel_create_subscriber_default(IPCChannel *channel)
{
    return ipc_channel_create_subscriber(channel, 5555, "");
}

IPCSocket *ipc_channel_create_push(IPCChannel *channel, int port)
{
    return create_socket(channel, IPC_ZMQ_PUSH, port, true, NULL);
}

IPCSocket *ipc_channel_create_push_default(IPCChannel *channel)
{
    return ipc_channel_create_push(channel, 5560);
}

IPCSocket *ipc_channel_create_pull(IPCChannel *channel, int port)
{
    return create_socket(channel, IPC_ZMQ_PULL, port, false, NULL);
}

IPCSocket *ipc_channel_create_pull_default(IPCChannel *channel)
{
    return ipc_channel_create_pull(channel, 5560);
}

bool ipc_socket_close(IPCSocket *socket)
{
    int status;
    if (socket == NULL)
        return true;
    status = socket->channel->api->close(socket->socket);
    if (status != 0)
        channel_set_zmq_error(socket->channel, "zmq_close");
    else
        socket->channel->last_error[0] = '\0';
    free(socket);
    return status == 0;
}

bool ipc_channel_close(IPCChannel *channel)
{
    int status = 0;
    if (channel == NULL)
        return true;
    if (channel->owns_context && channel->context != NULL &&
        channel->api != NULL)
    {
        status = channel->api->ctx_term(channel->context);
        if (status != 0)
            channel_set_zmq_error(channel, "zmq_ctx_term");
        channel->context = NULL;
    }
    channel->owns_context = false;
    return status == 0;
}

bool ipc_channel_send_json(IPCSocket *socket,
                           const char *topic,
                           const IpcJsonValue *data)
{
    IpcBuffer message = {NULL, 0, 0, false};
    char *json;
    int status;
    if (socket == NULL || topic == NULL || data == NULL)
        return false;
    json = ipc_json_dumps(data);
    if (json == NULL)
    {
        set_error(socket->channel->last_error,
                  sizeof(socket->channel->last_error),
                  "unable to serialize JSON value");
        return false;
    }
    if (!buffer_append_bytes(&message, topic, strlen(topic)) ||
        !buffer_append_char(&message, ' ') ||
        !buffer_append_bytes(&message, json, strlen(json)))
    {
        free(json);
        free(message.data);
        set_error(socket->channel->last_error,
                  sizeof(socket->channel->last_error),
                  "out of memory while formatting IPC message");
        return false;
    }
    free(json);
    status = socket->channel->api->send(socket->socket,
                                        message.data, message.length, 0);
    free(message.data);
    if (status < 0)
    {
        channel_set_zmq_error(socket->channel, "zmq_send");
        return false;
    }
    socket->channel->last_error[0] = '\0';
    return true;
}

static bool valid_utf8_bytes(const unsigned char *text, size_t length)
{
    size_t offset = 0;
    while (offset < length)
    {
        uint32_t codepoint;
        size_t consumed;
        if (!utf8_next(text + offset, length - offset,
                       &codepoint, &consumed) ||
            (codepoint >= 0xD800 && codepoint <= 0xDFFF))
            return false;
        offset += consumed;
    }
    return true;
}

IPCReceiveResult ipc_channel_receive_json(IPCSocket *socket, int flags)
{
    IPCReceiveResult result = {IPC_RECEIVE_ERROR, NULL, 0, NULL};
    IpcZmqMessage message;
    int status;
    int error_code;
    size_t message_size;
    const unsigned char *message_data;
    const unsigned char *separator;
    size_t topic_length;
    size_t json_length;
    char *json_text;
    char parse_error[128];

    if (socket == NULL)
        return result;
    if (socket->channel->api->msg_init(&message) != 0)
    {
        channel_set_zmq_error(socket->channel, "zmq_msg_init");
        printf("[IPC ERROR] %s\n", socket->channel->last_error);
        return result;
    }
    status = socket->channel->api->msg_recv(&message, socket->socket, flags);
    if (status < 0)
    {
        error_code = socket->channel->api->errno_fn();
        (void)socket->channel->api->msg_close(&message);
        if (error_code == IPC_ZMQ_EAGAIN)
        {
            result.status = IPC_RECEIVE_AGAIN;
            return result;
        }
        channel_set_zmq_error(socket->channel, "zmq_msg_recv");
        printf("[IPC ERROR] %s\n", socket->channel->last_error);
        return result;
    }
    message_size = socket->channel->api->msg_size(&message);
    message_data =
        (const unsigned char *)socket->channel->api->msg_data(&message);
    if (!valid_utf8_bytes(message_data, message_size))
    {
        set_error(socket->channel->last_error,
                  sizeof(socket->channel->last_error),
                  "message is not valid UTF-8");
        printf("[IPC ERROR] %s\n", socket->channel->last_error);
        goto cleanup;
    }
    separator = (const unsigned char *)memchr(message_data, ' ', message_size);
    if (separator == NULL)
    {
        set_error(socket->channel->last_error,
                  sizeof(socket->channel->last_error),
                  "not enough values to unpack (expected 2, got 1)");
        printf("[IPC ERROR] %s\n", socket->channel->last_error);
        goto cleanup;
    }
    topic_length = (size_t)(separator - message_data);
    json_length = message_size - topic_length - 1;
    if (memchr(separator + 1, '\0', json_length) != NULL)
    {
        set_error(socket->channel->last_error,
                  sizeof(socket->channel->last_error),
                  "JSON text contains a null byte");
        printf("[IPC ERROR] %s\n", socket->channel->last_error);
        goto cleanup;
    }
    result.topic = (char *)malloc(topic_length + 1);
    json_text = (char *)malloc(json_length + 1);
    if (result.topic == NULL || json_text == NULL)
    {
        free(result.topic);
        result.topic = NULL;
        free(json_text);
        set_error(socket->channel->last_error,
                  sizeof(socket->channel->last_error),
                  "out of memory while receiving IPC message");
        printf("[IPC ERROR] %s\n", socket->channel->last_error);
        goto cleanup;
    }
    memcpy(result.topic, message_data, topic_length);
    result.topic[topic_length] = '\0';
    result.topic_length = topic_length;
    memcpy(json_text, separator + 1, json_length);
    json_text[json_length] = '\0';
    result.data = ipc_json_loads(json_text, parse_error, sizeof(parse_error));
    free(json_text);
    if (result.data == NULL)
    {
        free(result.topic);
        result.topic = NULL;
        result.topic_length = 0;
        set_error(socket->channel->last_error,
                  sizeof(socket->channel->last_error), parse_error);
        printf("[IPC ERROR] %s\n", socket->channel->last_error);
        goto cleanup;
    }
    socket->channel->last_error[0] = '\0';
    result.status = IPC_RECEIVE_OK;

cleanup:
    (void)socket->channel->api->msg_close(&message);
    return result;
}

void ipc_receive_result_clear(IPCReceiveResult *result)
{
    if (result == NULL)
        return;
    free(result->topic);
    ipc_json_free(result->data);
    result->topic = NULL;
    result->topic_length = 0;
    result->data = NULL;
    result->status = IPC_RECEIVE_ERROR;
}

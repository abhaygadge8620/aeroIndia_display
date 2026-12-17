#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "joystick_drop_listener.h"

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

void joystick_drop_listener_snapshot_free(JoystickDropSnapshot *snapshot);

static void jdl_set_error(char *error, size_t capacity, const char *message)
{
    if (error != NULL && capacity > 0U) {
        (void)snprintf(error, capacity, "%s", message != NULL ? message : "");
    }
}

static char *jdl_copy_string(const char *source)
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

static char *jdl_copy_trimmed_string(const char *source)
{
    const unsigned char *begin = (const unsigned char *)source;
    const unsigned char *end;
    size_t length;
    char *copy;
    if (source == NULL) {
        source = "";
        begin = (const unsigned char *)source;
    }
    while (*begin != '\0' && isspace(*begin)) {
        ++begin;
    }
    end = begin + strlen((const char *)begin);
    while (end > begin && isspace(end[-1])) {
        --end;
    }
    length = (size_t)(end - begin);
    copy = (char *)malloc(length + 1U);
    if (copy != NULL) {
        memcpy(copy, begin, length);
        copy[length] = '\0';
    }
    return copy;
}

static void jdl_lock(JdlMutex *lock)
{
    (void)pthread_mutex_lock(lock);
}

static void jdl_unlock(JdlMutex *lock)
{
    (void)pthread_mutex_unlock(lock);
}

static bool jdl_stop_is_set(const JoystickDropListener *listener)
{
    return atomic_load(&listener->stop_requested);
}

static void jdl_set_stop(JoystickDropListener *listener, bool value)
{
    atomic_store(&listener->stop_requested, value);
}

static int64_t jdl_wall_clock_ms(void)
{
    struct timeval now;
    if (gettimeofday(&now, NULL) != 0) {
        return (int64_t)time(NULL) * INT64_C(1000);
    }
    return (int64_t)now.tv_sec * INT64_C(1000) +
           (int64_t)(now.tv_usec / 1000);
}

static bool jdl_is_json_whitespace(unsigned char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static void jdl_skip_whitespace(JdlJsonParser *parser)
{
    while (parser->cursor < parser->end &&
           jdl_is_json_whitespace(*parser->cursor)) {
        ++parser->cursor;
    }
}

static bool jdl_utf8_valid(const unsigned char *text, size_t length)
{
    size_t i = 0U;
    while (i < length) {
        unsigned char first = text[i++];
        unsigned int continuation_count;
        uint32_t codepoint;
        if (first <= 0x7fU) {
            continue;
        } else if (first >= 0xc2U && first <= 0xdfU) {
            continuation_count = 1U;
            codepoint = (uint32_t)(first & 0x1fU);
        } else if (first >= 0xe0U && first <= 0xefU) {
            continuation_count = 2U;
            codepoint = (uint32_t)(first & 0x0fU);
        } else if (first >= 0xf0U && first <= 0xf4U) {
            continuation_count = 3U;
            codepoint = (uint32_t)(first & 0x07U);
        } else {
            return false;
        }
        if (length - i < continuation_count) {
            return false;
        }
        while (continuation_count-- > 0U) {
            unsigned char next = text[i++];
            if ((next & 0xc0U) != 0x80U) {
                return false;
            }
            codepoint = (codepoint << 6U) | (uint32_t)(next & 0x3fU);
        }
        if (codepoint > 0x10ffffU ||
            (codepoint >= 0xd800U && codepoint <= 0xdfffU) ||
            (codepoint < 0x80U && first >= 0xc0U) ||
            (codepoint < 0x800U && first >= 0xe0U) ||
            (codepoint < 0x10000U && first >= 0xf0U)) {
            return false;
        }
    }
    return true;
}

static bool jdl_builder_append(JdlStringBuilder *builder,
                               const char *data, size_t length)
{
    size_t needed;
    size_t capacity;
    char *resized;
    if (length > SIZE_MAX - builder->length - 1U) {
        return false;
    }
    needed = builder->length + length + 1U;
    if (needed > builder->capacity) {
        capacity = builder->capacity == 0U ? 32U : builder->capacity;
        while (capacity < needed) {
            if (capacity > SIZE_MAX / 2U) {
                capacity = needed;
                break;
            }
            capacity *= 2U;
        }
        resized = (char *)realloc(builder->data, capacity);
        if (resized == NULL) {
            return false;
        }
        builder->data = resized;
        builder->capacity = capacity;
    }
    memcpy(builder->data + builder->length, data, length);
    builder->length += length;
    builder->data[builder->length] = '\0';
    return true;
}

static bool jdl_builder_append_codepoint(JdlStringBuilder *builder,
                                         uint32_t codepoint)
{
    char encoded[4];
    size_t length;
    if (codepoint <= 0x7fU) {
        encoded[0] = (char)codepoint;
        length = 1U;
    } else if (codepoint <= 0x7ffU) {
        encoded[0] = (char)(0xc0U | (codepoint >> 6U));
        encoded[1] = (char)(0x80U | (codepoint & 0x3fU));
        length = 2U;
    } else if (codepoint <= 0xffffU &&
               !(codepoint >= 0xd800U && codepoint <= 0xdfffU)) {
        encoded[0] = (char)(0xe0U | (codepoint >> 12U));
        encoded[1] = (char)(0x80U | ((codepoint >> 6U) & 0x3fU));
        encoded[2] = (char)(0x80U | (codepoint & 0x3fU));
        length = 3U;
    } else if (codepoint <= 0x10ffffU) {
        encoded[0] = (char)(0xf0U | (codepoint >> 18U));
        encoded[1] = (char)(0x80U | ((codepoint >> 12U) & 0x3fU));
        encoded[2] = (char)(0x80U | ((codepoint >> 6U) & 0x3fU));
        encoded[3] = (char)(0x80U | (codepoint & 0x3fU));
        length = 4U;
    } else {
        return false;
    }
    return jdl_builder_append(builder, encoded, length);
}

static bool jdl_read_hex4(JdlJsonParser *parser, uint32_t *value)
{
    unsigned int i;
    uint32_t result = 0U;
    if ((size_t)(parser->end - parser->cursor) < 4U) {
        return false;
    }
    for (i = 0U; i < 4U; ++i) {
        unsigned char c = parser->cursor[i];
        unsigned int digit;
        if (c >= '0' && c <= '9') {
            digit = (unsigned int)(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            digit = (unsigned int)(c - 'a') + 10U;
        } else if (c >= 'A' && c <= 'F') {
            digit = (unsigned int)(c - 'A') + 10U;
        } else {
            return false;
        }
        result = (result << 4U) | digit;
    }
    parser->cursor += 4;
    *value = result;
    return true;
}

static char *jdl_parse_string(JdlJsonParser *parser)
{
    JdlStringBuilder builder = { NULL, 0U, 0U };
    if (parser->cursor >= parser->end || *parser->cursor != '"') {
        return NULL;
    }
    ++parser->cursor;
    while (parser->cursor < parser->end) {
        unsigned char c = *parser->cursor++;
        if (c == '"') {
            if (builder.data == NULL) {
                builder.data = (char *)calloc(1U, 1U);
                if (builder.data == NULL) {
                    return NULL;
                }
            }
            return builder.data;
        }
        if (c < 0x20U) {
            free(builder.data);
            return NULL;
        }
        if (c != '\\') {
            if (!jdl_builder_append(&builder, (const char *)&c, 1U)) {
                free(builder.data);
                return NULL;
            }
            continue;
        }
        if (parser->cursor >= parser->end) {
            free(builder.data);
            return NULL;
        }
        c = *parser->cursor++;
        switch (c) {
        case '"': case '\\': case '/':
            if (!jdl_builder_append(&builder, (const char *)&c, 1U)) {
                free(builder.data);
                return NULL;
            }
            break;
        case 'b': c = '\b'; goto append_escape;
        case 'f': c = '\f'; goto append_escape;
        case 'n': c = '\n'; goto append_escape;
        case 'r': c = '\r'; goto append_escape;
        case 't': c = '\t';
append_escape:
            if (!jdl_builder_append(&builder, (const char *)&c, 1U)) {
                free(builder.data);
                return NULL;
            }
            break;
        case 'u': {
            uint32_t codepoint;
            if (!jdl_read_hex4(parser, &codepoint)) {
                free(builder.data);
                return NULL;
            }
            if (codepoint >= 0xd800U && codepoint <= 0xdbffU &&
                (size_t)(parser->end - parser->cursor) >= 6U &&
                parser->cursor[0] == '\\' && parser->cursor[1] == 'u') {
                uint32_t low;
                const unsigned char *saved = parser->cursor;
                parser->cursor += 2;
                if (jdl_read_hex4(parser, &low) &&
                    low >= 0xdc00U && low <= 0xdfffU) {
                    codepoint = 0x10000U +
                                ((codepoint - 0xd800U) << 10U) +
                                (low - 0xdc00U);
                } else {
                    parser->cursor = saved;
                    codepoint = 0xfffdU;
                }
            } else if (codepoint >= 0xd800U && codepoint <= 0xdfffU) {
                codepoint = 0xfffdU;
            }
            if (!jdl_builder_append_codepoint(&builder, codepoint)) {
                free(builder.data);
                return NULL;
            }
            break;
        }
        default:
            free(builder.data);
            return NULL;
        }
    }
    free(builder.data);
    return NULL;
}

static bool jdl_parse_number_token(JdlJsonParser *parser, char **token)
{
    const unsigned char *start = parser->cursor;
    const unsigned char *p = start;
    if (p < parser->end && *p == '-') {
        ++p;
    }
    if (p >= parser->end) {
        return false;
    }
    if (*p == '0') {
        ++p;
        if (p < parser->end && *p >= '0' && *p <= '9') {
            return false;
        }
    } else if (*p >= '1' && *p <= '9') {
        do {
            ++p;
        } while (p < parser->end && *p >= '0' && *p <= '9');
    } else {
        return false;
    }
    if (p < parser->end && *p == '.') {
        ++p;
        if (p >= parser->end || *p < '0' || *p > '9') {
            return false;
        }
        do {
            ++p;
        } while (p < parser->end && *p >= '0' && *p <= '9');
    }
    if (p < parser->end && (*p == 'e' || *p == 'E')) {
        ++p;
        if (p < parser->end && (*p == '+' || *p == '-')) {
            ++p;
        }
        if (p >= parser->end || *p < '0' || *p > '9') {
            return false;
        }
        do {
            ++p;
        } while (p < parser->end && *p >= '0' && *p <= '9');
    }
    *token = (char *)malloc((size_t)(p - start) + 1U);
    if (*token == NULL) {
        return false;
    }
    memcpy(*token, start, (size_t)(p - start));
    (*token)[p - start] = '\0';
    parser->cursor = p;
    return true;
}

static bool jdl_consume_literal(JdlJsonParser *parser,
                                const char *literal)
{
    size_t length = strlen(literal);
    if ((size_t)(parser->end - parser->cursor) < length ||
        memcmp(parser->cursor, literal, length) != 0) {
        return false;
    }
    parser->cursor += length;
    return true;
}

static void jdl_json_value_free(JdlJsonValue *value)
{
    free(value->text);
    value->text = NULL;
    value->type = JDL_JSON_OTHER;
}

static bool jdl_parse_any(JdlJsonParser *parser,
                          JdlJsonValue *value,
                          unsigned int depth);

static bool jdl_parse_container(JdlJsonParser *parser,
                                unsigned char closing,
                                bool object,
                                unsigned int depth)
{
    unsigned char opening = object ? '{' : '[';
    if (parser->cursor >= parser->end || *parser->cursor != opening ||
        depth >= JDL_MAX_JSON_DEPTH) {
        return false;
    }
    ++parser->cursor;
    jdl_skip_whitespace(parser);
    if (parser->cursor < parser->end && *parser->cursor == closing) {
        ++parser->cursor;
        return true;
    }
    for (;;) {
        if (object) {
            char *key = jdl_parse_string(parser);
            if (key == NULL) {
                return false;
            }
            free(key);
            jdl_skip_whitespace(parser);
            if (parser->cursor >= parser->end || *parser->cursor != ':') {
                return false;
            }
            ++parser->cursor;
            jdl_skip_whitespace(parser);
        }
        {
            JdlJsonValue nested = { JDL_JSON_OTHER, NULL };
            if (!jdl_parse_any(parser, &nested, depth + 1U)) {
                jdl_json_value_free(&nested);
                return false;
            }
            jdl_json_value_free(&nested);
        }
        jdl_skip_whitespace(parser);
        if (parser->cursor >= parser->end) {
            return false;
        }
        if (*parser->cursor == closing) {
            ++parser->cursor;
            return true;
        }
        if (*parser->cursor != ',') {
            return false;
        }
        ++parser->cursor;
        jdl_skip_whitespace(parser);
    }
}

static bool jdl_parse_any(JdlJsonParser *parser,
                          JdlJsonValue *value,
                          unsigned int depth)
{
    char *number = NULL;
    value->type = JDL_JSON_OTHER;
    value->text = NULL;
    jdl_skip_whitespace(parser);
    if (parser->cursor >= parser->end || depth >= JDL_MAX_JSON_DEPTH) {
        return false;
    }
    switch (*parser->cursor) {
    case '"':
        value->text = jdl_parse_string(parser);
        if (value->text == NULL) {
            return false;
        }
        value->type = JDL_JSON_STRING;
        return true;
    case '{':
        return jdl_parse_container(parser, '}', true, depth);
    case '[':
        return jdl_parse_container(parser, ']', false, depth);
    case 't':
        if (!jdl_consume_literal(parser, "true")) {
            return false;
        }
        value->type = JDL_JSON_TRUE;
        return true;
    case 'f':
        if (!jdl_consume_literal(parser, "false")) {
            return false;
        }
        value->type = JDL_JSON_FALSE;
        return true;
    case 'n':
        if (!jdl_consume_literal(parser, "null")) {
            return false;
        }
        value->type = JDL_JSON_NULL;
        return true;
    case 'N':
        if (!jdl_consume_literal(parser, "NaN")) {
            return false;
        }
        value->type = JDL_JSON_NUMBER;
        value->text = jdl_copy_string("NaN");
        return value->text != NULL;
    case 'I':
        if (!jdl_consume_literal(parser, "Infinity")) {
            return false;
        }
        value->type = JDL_JSON_NUMBER;
        value->text = jdl_copy_string("Infinity");
        return value->text != NULL;
    case '-':
        if ((size_t)(parser->end - parser->cursor) >= 9U &&
            memcmp(parser->cursor, "-Infinity", 9U) == 0) {
            parser->cursor += 9;
            value->type = JDL_JSON_NUMBER;
            value->text = jdl_copy_string("-Infinity");
            return value->text != NULL;
        }
        /* Fall through to the ordinary JSON number parser. */
        break;
    default:
        break;
    }
    if (!jdl_parse_number_token(parser, &number)) {
        return false;
    }
    value->type = JDL_JSON_NUMBER;
    value->text = number;
    return true;
}

static void jdl_buttons_free(JoystickDropButton *buttons, size_t count)
{
    size_t i;
    for (i = 0U; i < count; ++i) {
        free(buttons[i].index);
    }
    free(buttons);
}

static bool jdl_integer_string(const char *text, char **canonical)
{
    const unsigned char *begin = (const unsigned char *)text;
    const unsigned char *end;
    const unsigned char *p;
    bool negative = false;
    bool saw_digit = false;
    bool previous_digit = false;
    const unsigned char *first_nonzero = NULL;
    size_t digit_count = 0U;
    size_t output_length;
    char *output;

    while (*begin != '\0' && isspace(*begin)) {
        ++begin;
    }
    end = begin + strlen((const char *)begin);
    while (end > begin && isspace(end[-1])) {
        --end;
    }
    p = begin;
    if (p < end && (*p == '+' || *p == '-')) {
        negative = *p == '-';
        ++p;
    }
    for (; p < end; ++p) {
        if (*p >= '0' && *p <= '9') {
            saw_digit = true;
            previous_digit = true;
            ++digit_count;
            if (first_nonzero == NULL && *p != '0') {
                first_nonzero = p;
            }
        } else if (*p == '_' && previous_digit && p + 1 < end &&
                   p[1] >= '0' && p[1] <= '9') {
            previous_digit = false;
        } else {
            return false;
        }
    }
    if (!saw_digit || !previous_digit) {
        return false;
    }
    if (first_nonzero == NULL) {
        output = jdl_copy_string("0");
        if (output == NULL) {
            return false;
        }
        *canonical = output;
        return true;
    }
    output_length = digit_count + (negative ? 1U : 0U);
    output = (char *)malloc(output_length + 1U);
    if (output == NULL) {
        return false;
    }
    {
        size_t out = 0U;
        if (negative) {
            output[out++] = '-';
        }
        for (p = first_nonzero; p < end; ++p) {
            if (*p != '_') {
                output[out++] = (char)*p;
            }
        }
        output[out] = '\0';
    }
    *canonical = output;
    return true;
}

static bool jdl_button_key_to_index(const char *key, char **index)
{
    const unsigned char *start = (const unsigned char *)key;
    const unsigned char *end;
    char *normalized;
    size_t length;
    size_t i;
    char *converted;

    while (*start != '\0' && isspace(*start)) {
        ++start;
    }
    end = start + strlen((const char *)start);
    while (end > start && isspace(end[-1])) {
        --end;
    }
    length = (size_t)(end - start);
    normalized = (char *)malloc(length + 1U);
    if (normalized == NULL) {
        return false;
    }
    for (i = 0U; i < length; ++i) {
        normalized[i] = (char)tolower(start[i]);
    }
    normalized[length] = '\0';
    if (length < 7U || memcmp(normalized, "button_", 7U) != 0 ||
        !jdl_integer_string(normalized + 7U, &converted)) {
        free(normalized);
        return false;
    }
    free(normalized);
    *index = converted;
    return true;
}

static bool jdl_value_to_button(const JdlJsonValue *value, int *button)
{
    if (value->type == JDL_JSON_TRUE) {
        *button = 1;
        return true;
    }
    if (value->type == JDL_JSON_FALSE) {
        *button = 0;
        return true;
    }
    if (value->type == JDL_JSON_NUMBER) {
        char *end = NULL;
        double numeric;
        const char *digit;
        if (value->text == NULL || strcmp(value->text, "NaN") == 0 ||
            strcmp(value->text, "Infinity") == 0 ||
            strcmp(value->text, "-Infinity") == 0) {
            return false;
        }
        if (strchr(value->text, '.') == NULL &&
            strchr(value->text, 'e') == NULL &&
            strchr(value->text, 'E') == NULL) {
            for (digit = value->text; *digit != '\0'; ++digit) {
                if (*digit >= '1' && *digit <= '9') {
                    *button = 1;
                    return true;
                }
            }
            *button = 0;
            return true;
        }
        numeric = strtod(value->text, &end);
        if (end == value->text || *end != '\0' || !isfinite(numeric)) {
            return false;
        }
        *button = trunc(numeric) != 0.0 ? 1 : 0;
        return true;
    }
    if (value->type == JDL_JSON_STRING) {
        char *integer;
        if (!jdl_integer_string(value->text, &integer)) {
            return false;
        }
        *button = strcmp(integer, "0") != 0 ? 1 : 0;
        free(integer);
        return true;
    }
    return false;
}

static bool jdl_button_set(JoystickDropButton **buttons,
                           size_t *count,
                           char *index,
                           int value)
{
    size_t i;
    JoystickDropButton *resized;
    for (i = 0U; i < *count; ++i) {
        if (strcmp((*buttons)[i].index, index) == 0) {
            (*buttons)[i].value = value;
            free(index);
            return true;
        }
    }
    if (*count == SIZE_MAX / sizeof(**buttons)) {
        free(index);
        return false;
    }
    resized = (JoystickDropButton *)realloc(
        *buttons, (*count + 1U) * sizeof(**buttons));
    if (resized == NULL) {
        free(index);
        return false;
    }
    *buttons = resized;
    (*buttons)[*count].index = index;
    (*buttons)[*count].value = value;
    ++(*count);
    return true;
}

static bool jdl_parse_buttons_object(JdlJsonParser *parser,
                                     JoystickDropButton **buttons,
                                     size_t *count)
{
    if (parser->cursor >= parser->end || *parser->cursor != '{' ||
        parser->depth >= JDL_MAX_JSON_DEPTH) {
        return false;
    }
    ++parser->cursor;
    ++parser->depth;
    jdl_skip_whitespace(parser);
    if (parser->cursor < parser->end && *parser->cursor == '}') {
        ++parser->cursor;
        --parser->depth;
        return true;
    }
    for (;;) {
        char *key = jdl_parse_string(parser);
        JdlJsonValue value = { JDL_JSON_OTHER, NULL };
        char *index = NULL;
        int button;
        if (key == NULL) {
            --parser->depth;
            return false;
        }
        jdl_skip_whitespace(parser);
        if (parser->cursor >= parser->end || *parser->cursor != ':') {
            free(key);
            --parser->depth;
            return false;
        }
        ++parser->cursor;
        if (!jdl_parse_any(parser, &value, parser->depth)) {
            free(key);
            jdl_json_value_free(&value);
            --parser->depth;
            return false;
        }
        if (jdl_button_key_to_index(key, &index) &&
            jdl_value_to_button(&value, &button)) {
            if (!jdl_button_set(buttons, count, index, button)) {
                free(key);
                jdl_json_value_free(&value);
                --parser->depth;
                return false;
            }
        } else {
            free(index);
        }
        free(key);
        jdl_json_value_free(&value);
        jdl_skip_whitespace(parser);
        if (parser->cursor >= parser->end) {
            --parser->depth;
            return false;
        }
        if (*parser->cursor == '}') {
            ++parser->cursor;
            --parser->depth;
            return true;
        }
        if (*parser->cursor != ',') {
            --parser->depth;
            return false;
        }
        ++parser->cursor;
        jdl_skip_whitespace(parser);
    }
}

static bool jdl_extract_buttons(const unsigned char *data,
                                size_t length,
                                JoystickDropButton **buttons,
                                size_t *button_count)
{
    JdlJsonParser parser;
    JoystickDropButton *current_buttons = NULL;
    size_t current_count = 0U;
    bool has_buttons_member = false;
    bool buttons_member_is_object = false;
    bool result = false;

    *buttons = NULL;
    *button_count = 0U;
    if (!jdl_utf8_valid(data, length)) {
        return false;
    }
    parser.cursor = data;
    parser.end = data + length;
    parser.depth = 0U;
    jdl_skip_whitespace(&parser);
    if (parser.cursor >= parser.end || *parser.cursor != '{') {
        return false;
    }
    ++parser.cursor;
    jdl_skip_whitespace(&parser);
    if (parser.cursor < parser.end && *parser.cursor == '}') {
        ++parser.cursor;
        jdl_skip_whitespace(&parser);
        return false;
    }
    for (;;) {
        char *key = jdl_parse_string(&parser);
        if (key == NULL) {
            goto done;
        }
        jdl_skip_whitespace(&parser);
        if (parser.cursor >= parser.end || *parser.cursor != ':') {
            free(key);
            goto done;
        }
        ++parser.cursor;
        jdl_skip_whitespace(&parser);
        if (strcmp(key, "buttons") == 0) {
            JoystickDropButton *new_buttons = NULL;
            size_t new_count = 0U;
            bool parsed_object = false;
            if (parser.cursor < parser.end && *parser.cursor == '{') {
                parsed_object = jdl_parse_buttons_object(
                    &parser, &new_buttons, &new_count);
                if (!parsed_object) {
                    free(key);
                    goto done;
                }
            } else {
                JdlJsonValue ignored = { JDL_JSON_OTHER, NULL };
                if (!jdl_parse_any(&parser, &ignored, 1U)) {
                    free(key);
                    jdl_json_value_free(&ignored);
                    goto done;
                }
                jdl_json_value_free(&ignored);
            }
            jdl_buttons_free(current_buttons, current_count);
            current_buttons = new_buttons;
            current_count = new_count;
            has_buttons_member = true;
            buttons_member_is_object = parsed_object;
        } else {
            JdlJsonValue ignored = { JDL_JSON_OTHER, NULL };
            if (!jdl_parse_any(&parser, &ignored, 1U)) {
                free(key);
                jdl_json_value_free(&ignored);
                goto done;
            }
            jdl_json_value_free(&ignored);
        }
        free(key);
        jdl_skip_whitespace(&parser);
        if (parser.cursor >= parser.end) {
            goto done;
        }
        if (*parser.cursor == '}') {
            ++parser.cursor;
            jdl_skip_whitespace(&parser);
            if (parser.cursor != parser.end) {
                goto done;
            }
            result = has_buttons_member && buttons_member_is_object;
            goto done;
        }
        if (*parser.cursor != ',') {
            goto done;
        }
        ++parser.cursor;
        jdl_skip_whitespace(&parser);
    }

done:
    if (result) {
        *buttons = current_buttons;
        *button_count = current_count;
    } else {
        jdl_buttons_free(current_buttons, current_count);
    }
    return result;
}

static void jdl_apply_received_buttons(JoystickDropListener *listener,
                                      JoystickDropButton *buttons,
                                      size_t button_count)
{
    jdl_lock(&listener->lock);
    jdl_buttons_free(listener->buttons, listener->button_count);
    listener->buttons = buttons;
    listener->button_count = button_count;
    listener->last_rx_time_ms = jdl_wall_clock_ms();
    listener->has_last_rx_time_ms = true;
    jdl_unlock(&listener->lock);
}

static void jdl_receive_loop(JoystickDropListener *listener)
{
    unsigned char buffer[JDL_RECEIVE_BUFFER_SIZE];
    while (!jdl_stop_is_set(listener)) {
        ssize_t received = recvfrom(listener->socket_fd, buffer,
                                    sizeof(buffer), 0, NULL, NULL);
        if (received < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
                continue;
            }
            if (!jdl_stop_is_set(listener)) {
                struct timespec delay = { 0, 50000000L };
                (void)nanosleep(&delay, NULL);
            }
            continue;
        }
        {
            JoystickDropButton *buttons = NULL;
            size_t button_count = 0U;
            bool parsed = jdl_extract_buttons(buffer, (size_t)received,
                                              &buttons, &button_count);
            jdl_lock(&listener->lock);
            ++listener->rx_count;
            if (!parsed) {
                ++listener->parse_errors;
            }
            jdl_unlock(&listener->lock);
            if (parsed) {
                jdl_apply_received_buttons(listener, buttons, button_count);
            }
        }
    }
}

static void *jdl_thread_main(void *argument)
{
    jdl_receive_loop((JoystickDropListener *)argument);
    return NULL;
}

static bool jdl_parse_ipv4(const char *address, struct in_addr *result)
{
    return inet_aton(address, result) != 0;
}

static bool jdl_setup_socket(JoystickDropListener *listener,
                             char *error,
                             size_t error_capacity)
{
    struct sockaddr_in address;
    struct ip_mreq membership;
    struct in_addr group_address;
    struct in_addr interface_address;
    int reuse = 1;
    struct timeval timeout;
    int result;

    if (listener->socket_fd != JDL_INVALID_SOCKET) {
        return true;
    }
    if (listener->port < 0 || listener->port > 65535) {
        jdl_set_error(error, error_capacity, "UDP port is outside the valid range");
        return false;
    }
    listener->socket_fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (listener->socket_fd == JDL_INVALID_SOCKET) {
        jdl_set_error(error, error_capacity, "UDP socket creation failed");
        return false;
    }
    if (setsockopt(listener->socket_fd, SOL_SOCKET, SO_REUSEADDR,
                   (const char *)&reuse, (int)sizeof(reuse)) != 0) {
        jdl_set_error(error, error_capacity, "SO_REUSEADDR failed");
        goto fail;
    }
#ifdef SO_REUSEPORT
    (void)setsockopt(listener->socket_fd, SOL_SOCKET, SO_REUSEPORT,
                     (const char *)&reuse, (int)sizeof(reuse));
#endif

    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons((uint16_t)listener->port);
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    result = bind(listener->socket_fd, (struct sockaddr *)&address,
                  (int)sizeof(address));
    if (result != 0) {
        if (!jdl_parse_ipv4(listener->group_addr, &address.sin_addr)) {
            jdl_set_error(error, error_capacity, "Invalid multicast group IPv4 address");
            goto fail;
        }
        result = bind(listener->socket_fd, (struct sockaddr *)&address,
                      (int)sizeof(address));
        if (result != 0) {
            jdl_set_error(error, error_capacity, "UDP socket bind failed");
            goto fail;
        }
    }
    if (!jdl_parse_ipv4(listener->group_addr, &group_address)) {
        jdl_set_error(error, error_capacity, "Invalid multicast group IPv4 address");
        goto fail;
    }
    if (listener->iface[0] == '\0') {
        interface_address.s_addr = htonl(INADDR_ANY);
    } else if (!jdl_parse_ipv4(listener->iface, &interface_address)) {
        jdl_set_error(error, error_capacity, "Invalid multicast interface IPv4 address");
        goto fail;
    }
    membership.imr_multiaddr = group_address;
    membership.imr_interface = interface_address;
    if (setsockopt(listener->socket_fd, IPPROTO_IP, IP_ADD_MEMBERSHIP,
                   (const char *)&membership, (int)sizeof(membership)) != 0) {
        jdl_set_error(error, error_capacity, "IP_ADD_MEMBERSHIP failed");
        goto fail;
    }
    timeout.tv_sec = 0;
    timeout.tv_usec = 250000;
    if (setsockopt(listener->socket_fd, SOL_SOCKET, SO_RCVTIMEO,
                   (const char *)&timeout, (int)sizeof(timeout)) != 0) {
        jdl_set_error(error, error_capacity, "SO_RCVTIMEO failed");
        goto fail;
    }
    return true;

fail:
    jdl_close_socket(listener->socket_fd);
    listener->socket_fd = JDL_INVALID_SOCKET;
    return false;
}

static void jdl_close_listener_socket(JoystickDropListener *listener)
{
    if (listener->socket_fd != JDL_INVALID_SOCKET) {
        jdl_close_socket(listener->socket_fd);
        listener->socket_fd = JDL_INVALID_SOCKET;
    }
}

JoystickDropListener *joystick_drop_listener_create(
    bool enabled,
    const char *group_addr,
    int port,
    const char *iface,
    int staleness_ms,
    char *error,
    size_t error_capacity)
{
    JoystickDropListener *listener =
        (JoystickDropListener *)calloc(1U, sizeof(*listener));
    if (listener == NULL) {
        jdl_set_error(error, error_capacity, "Listener allocation failed");
        return NULL;
    }
    listener->enabled = enabled;
    listener->group_addr = jdl_copy_string(
        group_addr != NULL ? group_addr : DEFAULT_JOYSTICK_GROUP_ADDR);
    listener->iface = jdl_copy_trimmed_string(iface);
    listener->port = port;
    listener->staleness_ms = staleness_ms;
    listener->socket_fd = JDL_INVALID_SOCKET;
    if (pthread_mutex_init(&listener->lock, NULL) != 0) {
        free(listener->group_addr);
        free(listener->iface);
        free(listener);
        jdl_set_error(error, error_capacity, "Mutex initialization failed");
        return NULL;
    }
    atomic_init(&listener->stop_requested, false);
    if (listener->group_addr == NULL || listener->iface == NULL) {
        (void)pthread_mutex_destroy(&listener->lock);
        free(listener->group_addr);
        free(listener->iface);
        free(listener);
        jdl_set_error(error, error_capacity, "Listener string allocation failed");
        return NULL;
    }
    return listener;
}

bool joystick_drop_listener_start(JoystickDropListener *listener,
                                  char *error,
                                  size_t error_capacity)
{
    if (listener == NULL) {
        jdl_set_error(error, error_capacity, "Listener is null");
        return false;
    }
    if (!listener->enabled) {
        return true;
    }
    jdl_lock(&listener->lock);
    if (listener->thread_valid) {
        jdl_unlock(&listener->lock);
        return true;
    }
    jdl_set_stop(listener, false);
    if (!jdl_setup_socket(listener, error, error_capacity)) {
        jdl_unlock(&listener->lock);
        return false;
    }
    if (pthread_create(&listener->thread, NULL, jdl_thread_main, listener) != 0) {
        jdl_set_error(error, error_capacity, "Receiver thread creation failed");
        jdl_close_listener_socket(listener);
        jdl_unlock(&listener->lock);
        return false;
    }
    listener->thread_valid = true;
    jdl_unlock(&listener->lock);
    return true;
}

void joystick_drop_listener_stop(JoystickDropListener *listener)
{
    JdlThread thread;
    bool join_thread;
    if (listener == NULL) {
        return;
    }
    jdl_set_stop(listener, true);
    jdl_lock(&listener->lock);
    join_thread = listener->thread_valid;
    thread = listener->thread;
    listener->thread_valid = false;
    jdl_unlock(&listener->lock);
    if (join_thread) {
        (void)pthread_join(thread, NULL);
        jdl_close_listener_socket(listener);
    } else {
        jdl_close_listener_socket(listener);
    }
}

static bool jdl_make_description(const JoystickDropListener *listener,
                                 bool connected,
                                 int64_t now_ms,
                                 char **description)
{
    int64_t age_ms = now_ms - listener->last_rx_time_ms;
    int length;
    size_t capacity = strlen(listener->group_addr) + 128U;
    char *text = (char *)malloc(capacity);
    if (text == NULL) {
        return false;
    }
    if (!listener->has_last_rx_time_ms) {
        length = snprintf(text, capacity, "WAITING %s:%d",
                          listener->group_addr, listener->port);
    } else if (!connected) {
        length = snprintf(text, capacity, "STALE %s:%d age=%" PRId64 "ms",
                          listener->group_addr, listener->port, age_ms);
    } else {
        length = snprintf(text, capacity, "CONNECTED %s:%d age=%" PRId64 "ms",
                          listener->group_addr, listener->port, age_ms);
    }
    if (length < 0 || (size_t)length >= capacity) {
        free(text);
        return false;
    }
    *description = text;
    return true;
}

bool joystick_drop_listener_snapshot(JoystickDropListener *listener,
                                     JoystickDropSnapshot *snapshot,
                                     char *error,
                                     size_t error_capacity)
{
    int64_t now_ms;
    int64_t age_ms;
    size_t i;
    if (listener == NULL || snapshot == NULL) {
        jdl_set_error(error, error_capacity, "Listener and snapshot are required");
        return false;
    }
    memset(snapshot, 0, sizeof(*snapshot));
    now_ms = jdl_wall_clock_ms();
    jdl_lock(&listener->lock);
    snapshot->has_last_rx_time_ms = listener->has_last_rx_time_ms;
    snapshot->last_rx_time_ms = listener->last_rx_time_ms;
    snapshot->rx_count = listener->rx_count;
    snapshot->parse_errors = listener->parse_errors;
    if (!listener->has_last_rx_time_ms) {
        snapshot->connected = false;
    } else {
        age_ms = now_ms - listener->last_rx_time_ms;
        snapshot->connected = age_ms <= (int64_t)listener->staleness_ms;
    }
    if (!jdl_make_description(listener, snapshot->connected, now_ms,
                              &snapshot->description)) {
        jdl_unlock(&listener->lock);
        jdl_set_error(error, error_capacity, "Snapshot description allocation failed");
        return false;
    }
    if (listener->button_count > 0U) {
        snapshot->buttons = (JoystickDropButton *)calloc(
            listener->button_count, sizeof(*snapshot->buttons));
        if (snapshot->buttons == NULL) {
            jdl_unlock(&listener->lock);
            joystick_drop_listener_snapshot_free(snapshot);
            jdl_set_error(error, error_capacity, "Snapshot button allocation failed");
            return false;
        }
        for (i = 0U; i < listener->button_count; ++i) {
            snapshot->buttons[i].index =
                jdl_copy_string(listener->buttons[i].index);
            if (snapshot->buttons[i].index == NULL) {
                snapshot->button_count = i;
                jdl_unlock(&listener->lock);
                joystick_drop_listener_snapshot_free(snapshot);
                jdl_set_error(error, error_capacity, "Snapshot button allocation failed");
                return false;
            }
            snapshot->buttons[i].value = listener->buttons[i].value;
            snapshot->button_count = i + 1U;
        }
    }
    jdl_unlock(&listener->lock);
    return true;
}

void joystick_drop_listener_snapshot_free(JoystickDropSnapshot *snapshot)
{
    if (snapshot == NULL) {
        return;
    }
    free(snapshot->description);
    jdl_buttons_free(snapshot->buttons, snapshot->button_count);
    memset(snapshot, 0, sizeof(*snapshot));
}

void joystick_drop_listener_destroy(JoystickDropListener *listener)
{
    if (listener == NULL) {
        return;
    }
    joystick_drop_listener_stop(listener);
    jdl_buttons_free(listener->buttons, listener->button_count);
    (void)pthread_mutex_destroy(&listener->lock);
    free(listener->group_addr);
    free(listener->iface);
    free(listener);
}

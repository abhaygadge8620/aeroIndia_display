/*
 * Native C11 implementation of modules/radar_tracker.py.
 *
 * This file has a self-contained API by design; it requires no project header.
 * Linux builds use pthreads and libm.
 */

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "radar_tracker.h"

#include <ctype.h>
#include <float.h>
#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <limits.h>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <strings.h>
#define radar_casecmp strcasecmp

#define RADAR_INVALID_SOCKET (-1)
#define radar_close_socket close

#define RADAR_HTTP_LIMIT (16U * 1024U * 1024U)
#define RADAR_MAX_PREDICTION_SEC 1.2
#define RADAR_POSITION_ALPHA 0.30
#define RADAR_VELOCITY_ALPHA 0.22
#define RADAR_SLOT_COUNT 10U
#define RADAR_PI 3.14159265358979323846

void RadarSnapshot_destroy(RadarSnapshot *snapshot);

static char *radar_copy(const char *text)
{
    size_t length;
    char *copy;
    if (text == NULL)
        text = "";
    length = strlen(text) + 1U;
    copy = (char *)malloc(length);
    if (copy != NULL)
        memcpy(copy, text, length);
    return copy;
}

static char *radar_copy_n(const char *text, size_t length)
{
    char *copy;
    if (length == SIZE_MAX)
        return NULL;
    copy = (char *)malloc(length + 1U);
    if (copy != NULL)
    {
        memcpy(copy, text, length);
        copy[length] = '\0';
    }
    return copy;
}

static char *radar_strip_copy(const char *text)
{
    size_t start = 0U;
    size_t end;
    if (text == NULL)
        return radar_copy("");
    end = strlen(text);
    while (start < end && isspace((unsigned char)text[start]))
        ++start;
    while (end > start && isspace((unsigned char)text[end - 1U]))
        --end;
    return radar_copy_n(text + start, end - start);
}

static double radar_now(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_REALTIME, &now) != 0)
        return 0.0;
    return (double)now.tv_sec + (double)now.tv_nsec / 1000000000.0;
}

static void radar_mutex_lock(RadarTrackerModule *tracker)
{
    (void)pthread_mutex_lock(&tracker->mutex);
}

static void radar_mutex_unlock(RadarTrackerModule *tracker)
{
    (void)pthread_mutex_unlock(&tracker->mutex);
}

static void radar_track_clear(RadarTrack *track)
{
    if (track == NULL)
        return;
    free(track->drone_id);
    free(track->target_name);
    free(track->target_type_json);
    memset(track, 0, sizeof(*track));
    track->slot = -1;
}

static bool radar_track_copy(RadarTrack *destination,
                            const RadarTrack *source)
{
    *destination = *source;
    destination->drone_id = radar_copy(source->drone_id);
    destination->target_name = radar_copy(source->target_name);
    destination->target_type_json = source->target_type_json == NULL
        ? NULL : radar_copy(source->target_type_json);
    if (destination->drone_id == NULL || destination->target_name == NULL ||
        (source->target_type_json != NULL &&
         destination->target_type_json == NULL))
    {
        radar_track_clear(destination);
        return false;
    }
    return true;
}

static void radar_tracks_clear(RadarTrack *tracks, size_t count)
{
    size_t index;
    for (index = 0U; index < count; ++index)
        radar_track_clear(&tracks[index]);
    free(tracks);
}

static bool radar_string_append(RadarString *string, const char *text,
                                size_t length)
{
    size_t required;
    size_t capacity;
    char *grown;
    if (length > SIZE_MAX - string->length - 1U)
        return false;
    required = string->length + length + 1U;
    if (required > string->capacity)
    {
        capacity = string->capacity == 0U ? 128U : string->capacity;
        while (capacity < required)
        {
            if (capacity > SIZE_MAX / 2U)
            {
                capacity = required;
                break;
            }
            capacity *= 2U;
        }
        grown = (char *)realloc(string->data, capacity);
        if (grown == NULL)
            return false;
        string->data = grown;
        string->capacity = capacity;
    }
    memcpy(string->data + string->length, text, length);
    string->length += length;
    string->data[string->length] = '\0';
    return true;
}

#define RADAR_APPEND_LITERAL(out, literal) \
    radar_string_append((out), (literal), sizeof(literal) - 1U)

static bool radar_json_string(RadarString *out, const char *text)
{
    const unsigned char *cursor = (const unsigned char *)(text == NULL ? "" : text);
    if (!radar_string_append(out, "\"", 1U))
        return false;
    while (*cursor != '\0')
    {
        char escaped[7];
        size_t length = 0U;
        switch (*cursor)
        {
        case '"': memcpy(escaped, "\\\"", 2U); length = 2U; break;
        case '\\': memcpy(escaped, "\\\\", 2U); length = 2U; break;
        case '\b': memcpy(escaped, "\\b", 2U); length = 2U; break;
        case '\f': memcpy(escaped, "\\f", 2U); length = 2U; break;
        case '\n': memcpy(escaped, "\\n", 2U); length = 2U; break;
        case '\r': memcpy(escaped, "\\r", 2U); length = 2U; break;
        case '\t': memcpy(escaped, "\\t", 2U); length = 2U; break;
        default:
            if (*cursor < 0x20U)
            {
                (void)snprintf(escaped, sizeof(escaped), "\\u%04x", *cursor);
                length = 6U;
            }
            else
            {
                escaped[0] = (char)*cursor;
                length = 1U;
            }
            break;
        }
        if (!radar_string_append(out, escaped, length))
            return false;
        ++cursor;
    }
    return radar_string_append(out, "\"", 1U);
}

static bool radar_json_number(RadarString *out, double value)
{
    char buffer[64];
    int length;
    if (!isfinite(value))
    {
        if (isnan(value))
            return RADAR_APPEND_LITERAL(out, "NaN");
        return value < 0.0 ? RADAR_APPEND_LITERAL(out, "-Infinity") :
                             RADAR_APPEND_LITERAL(out, "Infinity");
    }
    length = snprintf(buffer, sizeof(buffer), "%.*g", DBL_DECIMAL_DIG, value);
    return length >= 0 &&
           radar_string_append(out, buffer, (size_t)length);
}

static bool radar_json_reserve(RadarJson *json)
{
    size_t capacity;
    RadarJsonToken *grown;
    if (json->count < json->capacity)
        return true;
    capacity = json->capacity == 0U ? 128U : json->capacity * 2U;
    if (capacity < json->capacity ||
        capacity > SIZE_MAX / sizeof(*json->tokens))
        return false;
    grown = (RadarJsonToken *)realloc(json->tokens,
                                      capacity * sizeof(*json->tokens));
    if (grown == NULL)
        return false;
    json->tokens = grown;
    json->capacity = capacity;
    return true;
}

static size_t radar_json_add(RadarJson *json, RadarJsonType type,
                             size_t start, size_t end)
{
    size_t index;
    if (!radar_json_reserve(json))
        return SIZE_MAX;
    index = json->count++;
    json->tokens[index].type = type;
    json->tokens[index].start = start;
    json->tokens[index].end = end;
    json->tokens[index].first_child = SIZE_MAX;
    json->tokens[index].next_sibling = SIZE_MAX;
    return index;
}

static void radar_json_space(RadarJson *json)
{
    while (json->cursor < json->length &&
           (json->text[json->cursor] == ' ' ||
            json->text[json->cursor] == '\t' ||
            json->text[json->cursor] == '\r' ||
            json->text[json->cursor] == '\n'))
        ++json->cursor;
}

static bool radar_json_read_string(RadarJson *json, size_t *start,
                                   size_t *end)
{
    if (json->cursor >= json->length ||
        json->text[json->cursor] != '"')
        return false;
    ++json->cursor;
    *start = json->cursor;
    while (json->cursor < json->length)
    {
        unsigned char c = json->text[json->cursor++];
        if (c == '"')
        {
            *end = json->cursor - 1U;
            return true;
        }
        if (c < 0x20U)
            return false;
        if (c == '\\')
        {
            unsigned int i;
            if (json->cursor >= json->length)
                return false;
            c = json->text[json->cursor++];
            if (c == 'u')
            {
                for (i = 0U; i < 4U; ++i)
                {
                    if (json->cursor >= json->length ||
                        !isxdigit(json->text[json->cursor++]))
                        return false;
                }
            }
            else if (c != '"' && c != '\\' && c != '/' && c != 'b' &&
                     c != 'f' && c != 'n' && c != 'r' && c != 't')
                return false;
        }
    }
    return false;
}

static size_t radar_json_value(RadarJson *json, unsigned int depth);

static bool radar_json_add_child(RadarJson *json, size_t parent,
                                 size_t child, size_t *last)
{
    if (child == SIZE_MAX)
        return false;
    if (json->tokens[parent].first_child == SIZE_MAX)
        json->tokens[parent].first_child = child;
    else
        json->tokens[*last].next_sibling = child;
    *last = child;
    return true;
}

static size_t radar_json_value(RadarJson *json, unsigned int depth)
{
    size_t start;
    size_t end;
    size_t token;
    size_t last = SIZE_MAX;
    unsigned char c;
    if (depth > 128U)
        return SIZE_MAX;
    radar_json_space(json);
    if (json->cursor >= json->length)
        return SIZE_MAX;
    c = json->text[json->cursor];
    if (c == '{' || c == '[')
    {
        RadarJsonType type = c == '{' ? RADAR_JSON_OBJECT : RADAR_JSON_ARRAY;
        unsigned char close = c == '{' ? '}' : ']';
        ++json->cursor;
        token = radar_json_add(json, type, json->cursor - 1U, 0U);
        if (token == SIZE_MAX)
            return SIZE_MAX;
        radar_json_space(json);
        if (json->cursor < json->length &&
            json->text[json->cursor] == close)
        {
            json->tokens[token].end = ++json->cursor;
            return token;
        }
        for (;;)
        {
            size_t value;
            if (type == RADAR_JSON_OBJECT)
            {
                size_t key;
                if (!radar_json_read_string(json, &start, &end))
                    return SIZE_MAX;
                key = radar_json_add(json, RADAR_JSON_STRING, start, end);
                if (!radar_json_add_child(json, token, key, &last))
                    return SIZE_MAX;
                radar_json_space(json);
                if (json->cursor >= json->length ||
                    json->text[json->cursor++] != ':')
                    return SIZE_MAX;
            }
            value = radar_json_value(json, depth + 1U);
            if (!radar_json_add_child(json, token, value, &last))
                return SIZE_MAX;
            radar_json_space(json);
            if (json->cursor >= json->length)
                return SIZE_MAX;
            if (json->text[json->cursor] == close)
            {
                json->tokens[token].end = ++json->cursor;
                return token;
            }
            if (json->text[json->cursor++] != ',')
                return SIZE_MAX;
            radar_json_space(json);
        }
    }
    if (c == '"')
    {
        if (!radar_json_read_string(json, &start, &end))
            return SIZE_MAX;
        return radar_json_add(json, RADAR_JSON_STRING, start, end);
    }
    if (c == 't' && json->length - json->cursor >= 4U &&
        memcmp(json->text + json->cursor, "true", 4U) == 0)
    {
        start = json->cursor;
        json->cursor += 4U;
        return radar_json_add(json, RADAR_JSON_TRUE, start, json->cursor);
    }
    if (c == 'f' && json->length - json->cursor >= 5U &&
        memcmp(json->text + json->cursor, "false", 5U) == 0)
    {
        start = json->cursor;
        json->cursor += 5U;
        return radar_json_add(json, RADAR_JSON_FALSE, start, json->cursor);
    }
    if (c == 'n' && json->length - json->cursor >= 4U &&
        memcmp(json->text + json->cursor, "null", 4U) == 0)
    {
        start = json->cursor;
        json->cursor += 4U;
        return radar_json_add(json, RADAR_JSON_NULL, start, json->cursor);
    }
    if (c == 'N' && json->length - json->cursor >= 3U &&
        memcmp(json->text + json->cursor, "NaN", 3U) == 0)
    {
        start = json->cursor;
        json->cursor += 3U;
        return radar_json_add(json, RADAR_JSON_NUMBER, start, json->cursor);
    }
    if (c == 'I' && json->length - json->cursor >= 8U &&
        memcmp(json->text + json->cursor, "Infinity", 8U) == 0)
    {
        start = json->cursor;
        json->cursor += 8U;
        return radar_json_add(json, RADAR_JSON_NUMBER, start, json->cursor);
    }
    if (c == '-' && json->length - json->cursor >= 9U &&
        memcmp(json->text + json->cursor, "-Infinity", 9U) == 0)
    {
        start = json->cursor;
        json->cursor += 9U;
        return radar_json_add(json, RADAR_JSON_NUMBER, start, json->cursor);
    }
    start = json->cursor;
    if (c == '-')
        ++json->cursor;
    if (json->cursor >= json->length)
        return SIZE_MAX;
    if (json->text[json->cursor] == '0')
        ++json->cursor;
    else if (json->text[json->cursor] >= '1' &&
             json->text[json->cursor] <= '9')
    {
        do
        {
            ++json->cursor;
        } while (json->cursor < json->length &&
                 isdigit(json->text[json->cursor]));
    }
    else
        return SIZE_MAX;
    if (json->cursor < json->length && json->text[json->cursor] == '.')
    {
        ++json->cursor;
        if (json->cursor >= json->length ||
            !isdigit(json->text[json->cursor]))
            return SIZE_MAX;
        while (json->cursor < json->length &&
               isdigit(json->text[json->cursor]))
            ++json->cursor;
    }
    if (json->cursor < json->length &&
        (json->text[json->cursor] == 'e' ||
         json->text[json->cursor] == 'E'))
    {
        ++json->cursor;
        if (json->cursor < json->length &&
            (json->text[json->cursor] == '+' ||
             json->text[json->cursor] == '-'))
            ++json->cursor;
        if (json->cursor >= json->length ||
            !isdigit(json->text[json->cursor]))
            return SIZE_MAX;
        while (json->cursor < json->length &&
               isdigit(json->text[json->cursor]))
            ++json->cursor;
    }
    return radar_json_add(json, RADAR_JSON_NUMBER, start, json->cursor);
}

static bool radar_json_parse(RadarJson *json, const unsigned char *text,
                             size_t length, size_t *root)
{
    memset(json, 0, sizeof(*json));
    json->text = text;
    json->length = length;
    *root = radar_json_value(json, 0U);
    radar_json_space(json);
    /* Any JSON value is accepted at the root, like Python's json.loads. */
    return *root != SIZE_MAX && json->cursor == json->length;
}

static unsigned char *radar_utf8_decode_ignore(const unsigned char *source,
                                               size_t length,
                                               size_t *decoded_length)
{
    unsigned char *decoded = (unsigned char *)malloc(length + 1U);
    size_t input = 0U;
    size_t output = 0U;
    if (decoded == NULL)
        return NULL;
    while (input < length)
    {
        unsigned char lead = source[input];
        size_t count = 0U;
        if (lead <= 0x7fU)
            count = 1U;
        else if (lead >= 0xc2U && lead <= 0xdfU && input + 1U < length &&
                 source[input + 1U] >= 0x80U &&
                 source[input + 1U] <= 0xbfU)
            count = 2U;
        else if (lead >= 0xe0U && lead <= 0xefU && input + 2U < length &&
                 source[input + 1U] >= 0x80U &&
                 source[input + 1U] <= 0xbfU &&
                 source[input + 2U] >= 0x80U &&
                 source[input + 2U] <= 0xbfU &&
                 !(lead == 0xe0U && source[input + 1U] < 0xa0U) &&
                 !(lead == 0xedU && source[input + 1U] >= 0xa0U))
            count = 3U;
        else if (lead >= 0xf0U && lead <= 0xf4U && input + 3U < length &&
                 source[input + 1U] >= 0x80U &&
                 source[input + 1U] <= 0xbfU &&
                 source[input + 2U] >= 0x80U &&
                 source[input + 2U] <= 0xbfU &&
                 source[input + 3U] >= 0x80U &&
                 source[input + 3U] <= 0xbfU &&
                 !(lead == 0xf0U && source[input + 1U] < 0x90U) &&
                 !(lead == 0xf4U && source[input + 1U] > 0x8fU))
            count = 4U;
        if (count == 0U)
            ++input;
        else
        {
            memcpy(decoded + output, source + input, count);
            input += count;
            output += count;
        }
    }
    decoded[output] = '\0';
    *decoded_length = output;
    return decoded;
}

static unsigned int radar_json_hex4(const unsigned char *text, size_t start)
{
    unsigned int value = 0U;
    size_t digit;
    for (digit = 0U; digit < 4U; ++digit)
    {
        unsigned char h = text[start + digit];
        value <<= 4U;
        if (h >= '0' && h <= '9')
            value |= (unsigned int)(h - '0');
        else if (h >= 'a' && h <= 'f')
            value |= (unsigned int)(h - 'a' + 10);
        else
            value |= (unsigned int)(h - 'A' + 10);
    }
    return value;
}

static char *radar_json_decode(const RadarJson *json, size_t token)
{
    size_t start;
    size_t end;
    size_t input;
    size_t output = 0U;
    char *decoded;
    if (token >= json->count ||
        json->tokens[token].type != RADAR_JSON_STRING)
        return NULL;
    start = json->tokens[token].start;
    end = json->tokens[token].end;
    decoded = (char *)malloc(end - start + 1U);
    if (decoded == NULL)
        return NULL;
    for (input = start; input < end; ++input)
    {
        unsigned char c = json->text[input];
        if (c == '\\' && input + 1U < end)
        {
            c = json->text[++input];
            switch (c)
            {
            case '"': case '\\': case '/': decoded[output++] = (char)c; break;
            case 'b': decoded[output++] = '\b'; break;
            case 'f': decoded[output++] = '\f'; break;
            case 'n': decoded[output++] = '\n'; break;
            case 'r': decoded[output++] = '\r'; break;
            case 't': decoded[output++] = '\t'; break;
            case 'u':
                if (input + 4U < end)
                {
                    unsigned int codepoint =
                        radar_json_hex4(json->text, input + 1U);
                    input += 4U;
                    if (codepoint >= 0xd800U && codepoint <= 0xdbffU &&
                        input + 6U < end &&
                        json->text[input + 1U] == '\\' &&
                        json->text[input + 2U] == 'u')
                    {
                        unsigned int low =
                            radar_json_hex4(json->text, input + 3U);
                        if (low >= 0xdc00U && low <= 0xdfffU)
                        {
                            codepoint = 0x10000U +
                                ((codepoint - 0xd800U) << 10U) +
                                (low - 0xdc00U);
                            input += 6U;
                        }
                    }
                    if (codepoint <= 0x7fU)
                        decoded[output++] = (char)codepoint;
                    else if (codepoint <= 0x7ffU)
                    {
                        decoded[output++] = (char)(0xc0U | (codepoint >> 6U));
                        decoded[output++] = (char)(0x80U | (codepoint & 0x3fU));
                    }
                    else if (codepoint <= 0xffffU)
                    {
                        decoded[output++] = (char)(0xe0U |
                                                   (codepoint >> 12U));
                        decoded[output++] = (char)(0x80U |
                              ((codepoint >> 6U) & 0x3fU));
                        decoded[output++] = (char)(0x80U |
                                                   (codepoint & 0x3fU));
                    }
                    else
                    {
                        decoded[output++] = (char)(0xf0U |
                                                   (codepoint >> 18U));
                        decoded[output++] = (char)(0x80U |
                              ((codepoint >> 12U) & 0x3fU));
                        decoded[output++] = (char)(0x80U |
                              ((codepoint >> 6U) & 0x3fU));
                        decoded[output++] = (char)(0x80U |
                                                   (codepoint & 0x3fU));
                    }
                }
                break;
            default: decoded[output++] = (char)c; break;
            }
        }
        else
            decoded[output++] = (char)c;
    }
    decoded[output] = '\0';
    return decoded;
}

static size_t radar_json_get(const RadarJson *json, size_t object,
                            const char *key)
{
    size_t member;
    size_t found = SIZE_MAX;
    if (object >= json->count ||
        json->tokens[object].type != RADAR_JSON_OBJECT)
        return SIZE_MAX;
    member = json->tokens[object].first_child;
    while (member != SIZE_MAX)
    {
        size_t value = json->tokens[member].next_sibling;
        char *decoded;
        if (value == SIZE_MAX)
            break;
        decoded = radar_json_decode(json, member);
        if (decoded == NULL)
            return SIZE_MAX;
        if (strcmp(decoded, key) == 0)
            found = value;
        free(decoded);
        member = json->tokens[value].next_sibling;
    }
    return found;
}

static char *radar_json_python_string(const RadarJson *json, size_t token,
                                     bool none_as_empty)
{
    char buffer[64];
    size_t length;
    if (token >= json->count || json->tokens[token].type == RADAR_JSON_NULL)
        return radar_copy(none_as_empty ? "" : "None");
    if (json->tokens[token].type == RADAR_JSON_STRING)
        return radar_json_decode(json, token);
    if (json->tokens[token].type == RADAR_JSON_TRUE)
        return radar_copy("True");
    if (json->tokens[token].type == RADAR_JSON_FALSE)
        return radar_copy("False");
    if (json->tokens[token].type == RADAR_JSON_NUMBER)
    {
        length = json->tokens[token].end - json->tokens[token].start;
        return radar_copy_n((const char *)json->text +
                            json->tokens[token].start, length);
    }
    (void)snprintf(buffer, sizeof(buffer), "%s",
        json->tokens[token].type == RADAR_JSON_ARRAY ? "[]" : "{}");
    return radar_copy(buffer);
}

static RadarOptionalDouble radar_json_float(const RadarJson *json,
                                            size_t token)
{
    RadarOptionalDouble result = {false, 0.0};
    char *text;
    char *end;
    if (token >= json->count || json->tokens[token].type == RADAR_JSON_NULL)
        return result;
    if (json->tokens[token].type == RADAR_JSON_TRUE)
    {
        result.present = true;
        result.value = 1.0;
        return result;
    }
    if (json->tokens[token].type == RADAR_JSON_FALSE)
    {
        result.present = true;
        result.value = 0.0;
        return result;
    }
    if (json->tokens[token].type != RADAR_JSON_STRING &&
        json->tokens[token].type != RADAR_JSON_NUMBER)
        return result;
    if (json->tokens[token].type == RADAR_JSON_STRING)
        text = radar_json_decode(json, token);
    else
        text = radar_copy_n((const char *)json->text +
                            json->tokens[token].start,
                            json->tokens[token].end -
                                json->tokens[token].start);
    if (text == NULL)
        return result;
    if (text[0] == '\0')
    {
        free(text);
        return result;
    }
    if (json->tokens[token].type == RADAR_JSON_STRING)
    {
        char *read = text;
        char *write = text;
        while (*read != '\0')
        {
            if (*read == '_')
            {
                if (write == text ||
                    !isdigit((unsigned char)write[-1]) ||
                    !isdigit((unsigned char)read[1]))
                {
                    free(text);
                    return result;
                }
            }
            else
                *write++ = *read;
            ++read;
        }
        *write = '\0';
    }
    errno = 0;
    result.value = strtod(text, &end);
    if (end != text)
    {
        while (*end != '\0' && isspace((unsigned char)*end))
            ++end;
        if (*end == '\0')
            result.present = true;
    }
    free(text);
    return result;
}

static double radar_radians(double degrees)
{
    return degrees * RADAR_PI / 180.0;
}

static void radar_geodetic_to_ecef(double lat_deg, double lon_deg, double h_m,
                                   double *x, double *y, double *z)
{
    const double a = 6378137.0;
    const double f = 1.0 / 298.257223563;
    const double e2 = f * (2.0 - f);
    double lat = radar_radians(lat_deg);
    double lon = radar_radians(lon_deg);
    double sin_lat = sin(lat);
    double cos_lat = cos(lat);
    double n = a / sqrt(1.0 - e2 * sin_lat * sin_lat);
    *x = (n + h_m) * cos_lat * cos(lon);
    *y = (n + h_m) * cos_lat * sin(lon);
    *z = (n * (1.0 - e2) + h_m) * sin_lat;
}

static void radar_ecef_to_enu(double dx, double dy, double dz,
                              double lat0_deg, double lon0_deg,
                              double *east, double *north, double *up)
{
    double lat = radar_radians(lat0_deg);
    double lon = radar_radians(lon0_deg);
    double slat = sin(lat);
    double clat = cos(lat);
    double slon = sin(lon);
    double clon = cos(lon);
    *east = -slon * dx + clon * dy;
    *north = -slat * clon * dx - slat * slon * dy + clat * dz;
    *up = clat * clon * dx + clat * slon * dy + slat * dz;
}

static void radar_az_el_range(double east, double north, double up,
                              double *azimuth, double *elevation,
                              double *range)
{
    *azimuth = fmod(atan2(east, north) * 180.0 / RADAR_PI + 360.0, 360.0);
    *elevation = atan2(up, hypot(east, north)) * 180.0 / RADAR_PI;
    *range = sqrt(east * east + north * north + up * up);
}

static RadarTrack *radar_find_track(RadarTrackerModule *tracker,
                                    const char *id)
{
    size_t index;
    for (index = 0U; index < tracker->track_count; ++index)
        if (strcmp(tracker->tracks[index].drone_id, id) == 0)
            return &tracker->tracks[index];
    return NULL;
}

static void radar_update_motion(RadarTrack *track, double now,
                                double east, double north, double up)
{
    bool had_position = track->has_geometry;
    double previous_east = track->east_smooth_m;
    double previous_north = track->north_smooth_m;
    double previous_up = track->up_smooth_m;
    double previous_time = track->geometry_time;
    double derived_east = 0.0;
    double derived_north = 0.0;
    double derived_up = 0.0;
    bool has_derived = false;
    double previous_velocity_east = track->vel_east_mps;
    double previous_velocity_north = track->vel_north_mps;
    double previous_velocity_up = track->vel_up_mps;
    if (had_position)
    {
        east = RADAR_POSITION_ALPHA * east +
               (1.0 - RADAR_POSITION_ALPHA) * previous_east;
        north = RADAR_POSITION_ALPHA * north +
                (1.0 - RADAR_POSITION_ALPHA) * previous_north;
        up = RADAR_POSITION_ALPHA * up +
             (1.0 - RADAR_POSITION_ALPHA) * previous_up;
        {
            double dt = now - previous_time;
            if (dt >= 0.05 && dt <= 60.0)
            {
                derived_east = (east - previous_east) / dt;
                derived_north = (north - previous_north) / dt;
                derived_up = (up - previous_up) / dt;
                has_derived = true;
            }
        }
    }
    track->east_m = east;
    track->north_m = north;
    track->up_m = up;
    track->east_smooth_m = east;
    track->north_smooth_m = north;
    track->up_smooth_m = up;
    track->geometry_time = now;
    track->has_geometry = true;
    if (has_derived && had_position)
    {
        track->vel_east_mps =
            RADAR_VELOCITY_ALPHA * derived_east +
            (1.0 - RADAR_VELOCITY_ALPHA) * previous_velocity_east;
        track->vel_north_mps =
            RADAR_VELOCITY_ALPHA * derived_north +
            (1.0 - RADAR_VELOCITY_ALPHA) * previous_velocity_north;
        track->vel_up_mps =
            RADAR_VELOCITY_ALPHA * derived_up +
            (1.0 - RADAR_VELOCITY_ALPHA) * previous_velocity_up;
    }
}

static void radar_update_slots(RadarTrackerModule *tracker)
{
    size_t *candidates = NULL;
    size_t candidate_count = 0U;
    size_t index;
    bool *keepers = NULL;
    if (tracker->track_count != 0U)
    {
        candidates = (size_t *)malloc(tracker->track_count * sizeof(*candidates));
        keepers = (bool *)calloc(tracker->track_count, sizeof(*keepers));
        if (candidates == NULL || keepers == NULL)
        {
            free(candidates);
            free(keepers);
            return;
        }
    }
    for (index = 0U; index < tracker->track_count; ++index)
        tracker->tracks[index].slot = -1;
    for (index = 0U; index < tracker->track_count; ++index)
        if (tracker->tracks[index].in_range)
            candidates[candidate_count++] = index;
    for (index = 1U; index < candidate_count; ++index)
    {
        size_t value = candidates[index];
        size_t at = index;
        while (at > 0U &&
               tracker->tracks[candidates[at - 1U]].range_km >
               tracker->tracks[value].range_km)
        {
            candidates[at] = candidates[at - 1U];
            --at;
        }
        candidates[at] = value;
    }
    for (index = 0U; index < candidate_count && index < RADAR_SLOT_COUNT;
         ++index)
        keepers[candidates[index]] = true;
    for (index = 0U; index < RADAR_SLOT_COUNT; ++index)
    {
        size_t track_index;
        bool keep = false;
        if (tracker->slot_ids[index] == NULL)
            continue;
        for (track_index = 0U; track_index < tracker->track_count;
             ++track_index)
            if (keepers[track_index] &&
                strcmp(tracker->tracks[track_index].drone_id,
                       tracker->slot_ids[index]) == 0)
            {
                tracker->tracks[track_index].slot = (int)index;
                keep = true;
                break;
            }
        if (!keep)
        {
            free(tracker->slot_ids[index]);
            tracker->slot_ids[index] = NULL;
        }
    }
    for (index = 0U; index < candidate_count && index < RADAR_SLOT_COUNT;
         ++index)
    {
        RadarTrack *track = &tracker->tracks[candidates[index]];
        size_t slot;
        if (track->slot >= 0)
            continue;
        for (slot = 0U; slot < RADAR_SLOT_COUNT; ++slot)
            if (tracker->slot_ids[slot] == NULL)
            {
                char *id = radar_copy(track->drone_id);
                if (id != NULL)
                {
                    tracker->slot_ids[slot] = id;
                    track->slot = (int)slot;
                }
                break;
            }
    }
    free(candidates);
    free(keepers);
}

static bool radar_ingest_track_locked(RadarTrackerModule *tracker,
                                      const RadarJson *json,
                                      size_t track_token, double now,
                                      bool *applied)
{
    size_t id_token = radar_json_get(json, track_token, "drone_id");
    size_t pos_token = radar_json_get(json, track_token, "position");
    size_t name_token = radar_json_get(json, track_token, "target_name");
    size_t type_token = radar_json_get(json, track_token, "target_type");
    size_t time_token = radar_json_get(json, track_token,
                                       "received_data_timestamp");
    size_t lat_token;
    size_t lon_token;
    size_t alt_token;
    RadarOptionalDouble radar_time;
    RadarOptionalDouble lat;
    RadarOptionalDouble lon;
    RadarOptionalDouble altitude;
    char *id;
    char *name;
    char *type_json = NULL;
    RadarTrack *track;
    if (id_token == SIZE_MAX || json->tokens[id_token].type == RADAR_JSON_NULL)
        id = radar_copy("");
    else
        id = radar_json_python_string(json, id_token, true);
    if (id == NULL)
        return false;
    {
        char *trimmed = radar_strip_copy(id);
        free(id);
        id = trimmed;
    }
    if (id == NULL || id[0] == '\0')
    {
        free(id);
        return true;
    }
    if (pos_token == SIZE_MAX ||
        json->tokens[pos_token].type != RADAR_JSON_OBJECT)
    {
        free(id);
        return true;
    }
    lat_token = radar_json_get(json, pos_token, "latitude");
    lon_token = radar_json_get(json, pos_token, "longitude");
    lat = radar_json_float(json, lat_token);
    lon = radar_json_float(json, lon_token);
    if (!lat.present || !lon.present)
    {
        free(id);
        return true;
    }
    radar_time = radar_json_float(json, time_token);
    track = radar_find_track(tracker, id);
    if (track != NULL && radar_time.present && track->radar_time_ms.present &&
        track->radar_time_ms.value == radar_time.value)
    {
        free(id);
        return true;
    }
    if (name_token != SIZE_MAX &&
        json->tokens[name_token].type != RADAR_JSON_NULL &&
        json->tokens[name_token].type != RADAR_JSON_FALSE &&
    json->tokens[name_token].type != RADAR_JSON_NUMBER &&
    !((json->tokens[name_token].type == RADAR_JSON_ARRAY ||
       json->tokens[name_token].type == RADAR_JSON_OBJECT) &&
      json->tokens[name_token].first_child == SIZE_MAX))
    name = radar_json_python_string(json, name_token, true);
    else if (name_token != SIZE_MAX &&
             json->tokens[name_token].type == RADAR_JSON_NUMBER)
    {
        RadarOptionalDouble name_number = radar_json_float(json, name_token);
        name = name_number.value == 0.0 ? radar_copy("") :
               radar_json_python_string(json, name_token, true);
    }
    else
        name = radar_copy("");
    if (name == NULL)
    {
        free(id);
        return false;
    }
    {
        char *trimmed = radar_strip_copy(name);
        free(name);
        name = trimmed;
    }
    if (type_token != SIZE_MAX)
    {
        size_t length = json->tokens[type_token].end -
                        json->tokens[type_token].start;
        size_t start = json->tokens[type_token].start;
        if (json->tokens[type_token].type == RADAR_JSON_STRING)
        {
            start -= 1U;
            length += 2U;
        }
        type_json = radar_copy_n((const char *)json->text + start, length);
        if (type_json == NULL)
        {
            free(id);
            free(name);
            return false;
        }
    }
    alt_token = radar_json_get(json, pos_token, "altitude");
    altitude = radar_json_float(json, alt_token);
    if (track == NULL)
    {
        RadarTrack *grown;
        if (tracker->track_count == SIZE_MAX / sizeof(*tracker->tracks))
        {
            free(id);
            free(name);
            free(type_json);
            return false;
        }
        grown = (RadarTrack *)realloc(tracker->tracks,
            (tracker->track_count + 1U) * sizeof(*tracker->tracks));
        if (grown == NULL)
        {
            free(id);
            free(name);
            free(type_json);
            return false;
        }
        tracker->tracks = grown;
        track = &tracker->tracks[tracker->track_count++];
        memset(track, 0, sizeof(*track));
        track->drone_id = id;
        id = NULL;
        track->slot = -1;
    }
    free(id);
    free(track->target_name);
    free(track->target_type_json);
    track->target_name = name;
    track->target_type_json = type_json;
    track->radar_time_ms = radar_time;
    track->lat = lat;
    track->lon = lon;
    track->alt_m = altitude;
    track->alt_ft.present = altitude.present;
    if (altitude.present)
        track->alt_ft.value = altitude.value / 0.3048;
    track->last_update = now;
    if (tracker->has_own_lat && tracker->has_own_lon)
    {
        double own_h = tracker->has_own_alt_m ? tracker->own_alt_m : 0.0;
        double target_h = own_h;
        double own_x, own_y, own_z;
        double target_x, target_y, target_z;
        double east, north, up, azimuth, elevation, range;
        if (altitude.present)
            target_h = tracker->altitude_reference_msl ? altitude.value :
                       own_h + altitude.value;
        radar_geodetic_to_ecef(tracker->own_lat, tracker->own_lon, own_h,
                               &own_x, &own_y, &own_z);
        radar_geodetic_to_ecef(lat.value, lon.value, target_h,
                               &target_x, &target_y, &target_z);
        radar_ecef_to_enu(target_x - own_x, target_y - own_y,
                          target_z - own_z, tracker->own_lat,
                          tracker->own_lon, &east, &north, &up);
        radar_az_el_range(east, north, up, &azimuth, &elevation, &range);
        radar_update_motion(track, now, east, north, up);
        track->range_km = range / 1000.0;
        track->bearing_deg = azimuth;
        track->pan_deg = azimuth;
        track->tilt_deg = altitude.present ? elevation : 0.0;
        track->in_range = track->range_km <= tracker->max_radius_km;
    }
    *applied = true;
    return true;
}

/*
 * Returns false only for malformed JSON or allocation failure.  A valid JSON
 * value without a "tracks" list is accepted and ignored (Python parity).
 */
static bool radar_ingest_json_locked(RadarTrackerModule *tracker,
                                     const unsigned char *data, size_t length,
                                     double now, size_t *records,
                                     size_t *accepted)
{
    RadarJson json;
    size_t root;
    size_t tracks;
    size_t item;
    bool success = true;
    *records = 0U;
    *accepted = 0U;
    if (!radar_json_parse(&json, data, length, &root))
    {
        free(json.tokens);
        return false;
    }
    tracks = radar_json_get(&json, root, "tracks");
    if (tracks == SIZE_MAX ||
        json.tokens[tracks].type != RADAR_JSON_ARRAY)
    {
        free(json.tokens);
        return true;
    }
    item = json.tokens[tracks].first_child;
    while (item != SIZE_MAX)
    {
        bool applied = false;
        ++*records;
        if (json.tokens[item].type == RADAR_JSON_OBJECT &&
            !radar_ingest_track_locked(tracker, &json, item, now, &applied))
        {
            success = false;
            break;
        }
        if (applied)
            ++*accepted;
        item = json.tokens[item].next_sibling;
    }
    radar_update_slots(tracker);
    free(json.tokens);
    return success;
}

static size_t radar_purge_stale_locked(RadarTrackerModule *tracker,
                                       double now)
{
    size_t index = 0U;
    size_t removed = 0U;
    while (index < tracker->track_count)
    {
        if (now - tracker->tracks[index].last_update >
            tracker->max_track_age_sec)
        {
            ++removed;
            radar_track_clear(&tracker->tracks[index]);
            if (index + 1U < tracker->track_count)
                memmove(&tracker->tracks[index],
                        &tracker->tracks[index + 1U],
                        (tracker->track_count - index - 1U) *
                            sizeof(*tracker->tracks));
            --tracker->track_count;
        }
        else
            ++index;
    }
    radar_update_slots(tracker);
    return removed;
}

/*
 * HTTP/1.1 GET client.
 *
 * Every request chain (including redirects) shares one deadline of
 * request_timeout_sec measured on CLOCK_MONOTONIC.  Sockets are
 * non-blocking and every wait is sliced into <= 50 ms poll() calls that also
 * check the module's running flag, so stop() never waits for a stalled
 * server.  (Name resolution via getaddrinfo is the one blocking step; it is
 * instantaneous for numeric hosts such as the default 127.0.0.1.)
 */
typedef enum
{
    RADAR_HTTP_OK,
    RADAR_HTTP_ERROR,
    RADAR_HTTP_TIMEOUT,
    RADAR_HTTP_STOPPED
} RadarHttpResult;

#define RADAR_WAIT_SLICE_MS 50

static double radar_monotonic(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0.0;
    return (double)now.tv_sec + (double)now.tv_nsec / 1000000000.0;
}

/* 1 = ready, 0 = deadline passed, -1 = poll error, -2 = stop requested */
static int radar_wait_socket(RadarSocket socket_handle, short events,
                             const atomic_bool *running, double deadline)
{
    for (;;)
    {
        struct pollfd descriptor;
        double remaining;
        int slice_ms;
        int ready;
        if (running != NULL && !atomic_load(running))
            return -2;
        remaining = deadline - radar_monotonic();
        if (remaining <= 0.0)
            return 0;
        slice_ms = (int)ceil(remaining * 1000.0);
        if (slice_ms > RADAR_WAIT_SLICE_MS)
            slice_ms = RADAR_WAIT_SLICE_MS;
        if (slice_ms < 1)
            slice_ms = 1;
        descriptor.fd = socket_handle;
        descriptor.events = events;
        descriptor.revents = 0;
        ready = poll(&descriptor, 1U, slice_ms);
        if (ready > 0)
            return 1;
        if (ready < 0 && errno != EINTR)
            return -1;
    }
}

static RadarHttpResult radar_wait_result(int wait)
{
    if (wait == 0)
        return RADAR_HTTP_TIMEOUT;
    if (wait == -2)
        return RADAR_HTTP_STOPPED;
    return RADAR_HTTP_ERROR;
}

static bool radar_ascii_equal_n(const char *left, const char *right,
                                size_t length)
{
    size_t index;
    for (index = 0U; index < length; ++index)
    {
        unsigned char a = (unsigned char)left[index];
        unsigned char b = (unsigned char)right[index];
        if (a >= 'A' && a <= 'Z')
            a = (unsigned char)(a + ('a' - 'A'));
        if (b >= 'A' && b <= 'Z')
            b = (unsigned char)(b + ('a' - 'A'));
        if (a != b)
            return false;
    }
    return true;
}

static size_t radar_find_crlf(const char *text, size_t from, size_t length)
{
    size_t index;
    for (index = from; index + 1U < length; ++index)
        if (text[index] == '\r' && text[index + 1U] == '\n')
            return index;
    return SIZE_MAX;
}

/*
 * Find header `name` in headers[0, length) (status line included, no final
 * blank line).  Returns the value start and its length up to the end of the
 * line (or of the header block), with surrounding blanks trimmed.
 */
static const char *radar_http_header(const char *headers, size_t length,
                                     const char *name, size_t *value_length)
{
    size_t name_length = strlen(name);
    size_t offset = radar_find_crlf(headers, 0U, length);
    if (offset == SIZE_MAX)
        return NULL;
    offset += 2U; /* skip status line */
    while (offset < length)
    {
        size_t line_end = radar_find_crlf(headers, offset, length);
        if (line_end == SIZE_MAX)
            line_end = length;
        if (line_end - offset > name_length &&
            radar_ascii_equal_n(headers + offset, name, name_length) &&
            headers[offset + name_length] == ':')
        {
            size_t start = offset + name_length + 1U;
            size_t end = line_end;
            while (start < end &&
                   (headers[start] == ' ' || headers[start] == '\t'))
                ++start;
            while (end > start &&
                   (headers[end - 1U] == ' ' || headers[end - 1U] == '\t'))
                --end;
            *value_length = end - start;
            return headers + start;
        }
        offset = line_end + 2U;
    }
    return NULL;
}

static bool radar_value_contains(const char *value, size_t length,
                                 const char *token)
{
    size_t token_length = strlen(token);
    size_t index;
    for (index = 0U; index + token_length <= length; ++index)
        if (radar_ascii_equal_n(value + index, token, token_length))
            return true;
    return false;
}

static bool radar_parse_decimal(const char *value, size_t length,
                                unsigned long long *out)
{
    unsigned long long result = 0U;
    size_t index;
    if (length == 0U)
        return false;
    for (index = 0U; index < length; ++index)
    {
        unsigned digit;
        if (value[index] < '0' || value[index] > '9')
            return false;
        digit = (unsigned)(value[index] - '0');
        if (result > (ULLONG_MAX - digit) / 10U)
            return false;
        result = result * 10U + digit;
    }
    *out = result;
    return true;
}

/*
 * Walk a chunked body.  Returns 1 when the terminating chunk and trailer
 * section are complete, 0 when more data is needed, -1 when malformed.
 * Decoded data is appended to `out` when it is not NULL.
 */
static int radar_chunked_scan(const char *content, size_t length,
                              RadarString *out)
{
    size_t offset = 0U;
    for (;;)
    {
        size_t line_end = radar_find_crlf(content, offset, length);
        size_t index;
        unsigned long long chunk_length = 0U;
        size_t digits = 0U;
        if (line_end == SIZE_MAX)
            return length - offset > 1024U ? -1 : 0;
        for (index = offset; index < line_end; ++index)
        {
            char c = content[index];
            unsigned value;
            if (c >= '0' && c <= '9')
                value = (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f')
                value = (unsigned)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                value = (unsigned)(c - 'A' + 10);
            else
                break;
            chunk_length = chunk_length * 16U + value;
            if (chunk_length > RADAR_HTTP_LIMIT)
                return -1;
            ++digits;
        }
        if (digits == 0U)
            return -1;
        while (index < line_end &&
               (content[index] == ' ' || content[index] == '\t'))
            ++index;
        if (index < line_end && content[index] != ';')
            return -1;
        offset = line_end + 2U;
        if (chunk_length == 0U)
        {
            /* optional trailers, then an empty line */
            for (;;)
            {
                line_end = radar_find_crlf(content, offset, length);
                if (line_end == SIZE_MAX)
                    return length - offset > 8192U ? -1 : 0;
                if (line_end == offset)
                    return 1;
                offset = line_end + 2U;
            }
        }
        if (length - offset < (size_t)chunk_length + 2U)
            return 0;
        if (content[offset + (size_t)chunk_length] != '\r' ||
            content[offset + (size_t)chunk_length + 1U] != '\n')
            return -1;
        if (out != NULL &&
            !radar_string_append(out, content + offset, (size_t)chunk_length))
            return -1;
        offset += (size_t)chunk_length + 2U;
    }
}

static bool radar_parse_http_url(const char *url, char **host, char **port,
                                 char **path)
{
    const char *authority;
    const char *path_start;
    const char *host_end;
    const char *port_start = NULL;
    *host = NULL;
    *port = NULL;
    *path = NULL;
    if (strncmp(url, "http://", 7U) != 0)
        return false;
    authority = url + 7U;
    path_start = strchr(authority, '/');
    if (path_start == NULL)
        path_start = url + strlen(url);
    host_end = path_start;
    {
        const char *colon = memchr(authority, ':',
                                   (size_t)(host_end - authority));
        if (colon != NULL)
        {
            host_end = colon;
            port_start = colon + 1U;
        }
    }
    if (host_end == authority)
        return false;
    *host = radar_copy_n(authority, (size_t)(host_end - authority));
    *port = port_start == NULL || port_start == path_start ? radar_copy("80") :
        radar_copy_n(port_start, (size_t)(path_start - port_start));
    *path = *path_start == '\0' ? radar_copy("/") : radar_copy(path_start);
    if (*host == NULL || *port == NULL || *path == NULL)
    {
        free(*host);
        free(*port);
        free(*path);
        *host = NULL;
        *port = NULL;
        *path = NULL;
        return false;
    }
    return true;
}

static RadarHttpResult radar_connect(const struct addrinfo *address,
                                     const atomic_bool *running,
                                     double deadline, RadarSocket *out)
{
    RadarSocket socket_handle;
    int flags;
    int wait;
    int socket_error = 0;
    socklen_t error_length = (socklen_t)sizeof(socket_error);
    *out = RADAR_INVALID_SOCKET;
    socket_handle = socket(address->ai_family, address->ai_socktype,
                           address->ai_protocol);
    if (socket_handle == RADAR_INVALID_SOCKET)
        return RADAR_HTTP_ERROR;
    flags = fcntl(socket_handle, F_GETFL, 0);
    if (flags < 0 ||
        fcntl(socket_handle, F_SETFL, flags | O_NONBLOCK) != 0 ||
        fcntl(socket_handle, F_SETFD, FD_CLOEXEC) != 0)
    {
        (void)radar_close_socket(socket_handle);
        return RADAR_HTTP_ERROR;
    }
    if (connect(socket_handle, address->ai_addr, address->ai_addrlen) == 0)
    {
        *out = socket_handle;
        return RADAR_HTTP_OK;
    }
    if (errno != EINPROGRESS && errno != EINTR)
    {
        (void)radar_close_socket(socket_handle);
        return RADAR_HTTP_ERROR;
    }
    wait = radar_wait_socket(socket_handle, POLLOUT, running, deadline);
    if (wait != 1)
    {
        (void)radar_close_socket(socket_handle);
        return radar_wait_result(wait);
    }
    if (getsockopt(socket_handle, SOL_SOCKET, SO_ERROR, &socket_error,
                   &error_length) != 0 || socket_error != 0)
    {
        (void)radar_close_socket(socket_handle);
        return RADAR_HTTP_ERROR;
    }
    *out = socket_handle;
    return RADAR_HTTP_OK;
}

static RadarHttpResult radar_http_get_once(const char *url,
                                           const atomic_bool *running,
                                           double deadline,
                                           unsigned char **body,
                                           size_t *body_length,
                                           char **redirect, int *status_out,
                                           char *error, size_t error_capacity)
{
    char *host = NULL;
    char *port = NULL;
    char *path = NULL;
    struct addrinfo hints;
    struct addrinfo *addresses = NULL;
    struct addrinfo *address;
    RadarSocket socket_handle = RADAR_INVALID_SOCKET;
    RadarString response = {NULL, 0U, 0U};
    char request[4096];
    int request_length;
    int lookup;
    int status = 0;
    size_t header_length = 0U;   /* up to (excluding) the blank line */
    size_t body_offset = 0U;
    bool have_headers = false;
    bool chunked = false;
    bool has_content_length = false;
    unsigned long long content_length = 0U;
    bool eof = false;
    RadarHttpResult result = RADAR_HTTP_ERROR;
    *redirect = NULL;
    *body = NULL;
    *body_length = 0U;
    if (!radar_parse_http_url(url, &host, &port, &path))
    {
        (void)snprintf(error, error_capacity, "Invalid radar HTTP URL");
        goto done;
    }
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    lookup = getaddrinfo(host, port, &hints, &addresses);
    if (lookup != 0)
    {
        (void)snprintf(error, error_capacity, "%s", gai_strerror(lookup));
        goto done;
    }
    for (address = addresses; address != NULL; address = address->ai_next)
    {
        result = radar_connect(address, running, deadline, &socket_handle);
        if (result == RADAR_HTTP_OK || result == RADAR_HTTP_STOPPED ||
            result == RADAR_HTTP_TIMEOUT)
            break;
    }
    if (result != RADAR_HTTP_OK)
    {
        if (result == RADAR_HTTP_TIMEOUT)
            (void)snprintf(error, error_capacity,
                           "Connection to radar timed out");
        else
        {
            result = result == RADAR_HTTP_STOPPED ? result : RADAR_HTTP_ERROR;
            (void)snprintf(error, error_capacity, "Unable to connect to radar");
        }
        goto done;
    }
    result = RADAR_HTTP_ERROR;
    request_length = snprintf(request, sizeof(request),
        "GET %s HTTP/1.1\r\nHost: %s:%s\r\nAccept: */*\r\n"
        "Connection: close\r\nUser-Agent: Python-urllib/3\r\n\r\n",
        path, host, port);
    if (request_length < 0 || (size_t)request_length >= sizeof(request))
    {
        (void)snprintf(error, error_capacity, "Radar request URL is too long");
        goto done;
    }
    {
        size_t sent = 0U;
        while (sent < (size_t)request_length)
        {
            ssize_t count = send(socket_handle, request + sent,
                                 (size_t)request_length - sent, MSG_NOSIGNAL);
            if (count > 0)
            {
                sent += (size_t)count;
                continue;
            }
            if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK ||
                              errno == EINTR))
            {
                int wait = radar_wait_socket(socket_handle, POLLOUT, running,
                                             deadline);
                if (wait == 1)
                    continue;
                result = radar_wait_result(wait);
            }
            (void)snprintf(error, error_capacity,
                           result == RADAR_HTTP_TIMEOUT ?
                           "Radar HTTP request timed out" :
                           "Failed to send radar HTTP request");
            goto done;
        }
    }
    for (;;)
    {
        unsigned char buffer[8192];
        ssize_t count;
        /* Is what we have already a complete response? */
        if (!have_headers)
        {
            const char *separator = response.data == NULL ? NULL :
                strstr(response.data, "\r\n\r\n");
            if (separator != NULL)
            {
                const char *value;
                size_t value_length = 0U;
                have_headers = true;
                header_length = (size_t)(separator - response.data);
                body_offset = header_length + 4U;
                if (response.length < 12U ||
                    strncmp(response.data, "HTTP/", 5U) != 0)
                {
                    (void)snprintf(error, error_capacity,
                                   "Invalid radar HTTP response");
                    goto done;
                }
                {
                    const char *space = memchr(response.data, ' ',
                                               header_length);
                    status = space == NULL ? 0 : atoi(space + 1);
                    *status_out = status;
                }
                value = radar_http_header(response.data, header_length,
                                          "Transfer-Encoding", &value_length);
                chunked = value != NULL &&
                          radar_value_contains(value, value_length, "chunked");
                value = radar_http_header(response.data, header_length,
                                          "Content-Length", &value_length);
                if (!chunked && value != NULL)
                {
                    if (!radar_parse_decimal(value, value_length,
                                             &content_length) ||
                        content_length > RADAR_HTTP_LIMIT)
                    {
                        (void)snprintf(error, error_capacity,
                                       "Invalid radar Content-Length");
                        goto done;
                    }
                    has_content_length = true;
                }
                /* Non-2xx: the status line is all we need. */
                if (status < 200 || status >= 300)
                    break;
            }
        }
        if (have_headers)
        {
            size_t available = response.length - body_offset;
            if (chunked)
            {
                int scan = radar_chunked_scan(response.data + body_offset,
                                              available, NULL);
                if (scan < 0)
                {
                    (void)snprintf(error, error_capacity,
                                   "Malformed chunked radar HTTP response");
                    goto done;
                }
                if (scan == 1)
                    break;
            }
            else if (has_content_length &&
                     available >= (size_t)content_length)
                break;
        }
        if (eof)
            break;
        count = recv(socket_handle, buffer, sizeof(buffer), 0);
        if (count == 0)
        {
            eof = true;
            continue;
        }
        if (count < 0)
        {
            int wait;
            if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
            {
                (void)snprintf(error, error_capacity,
                               "Radar HTTP receive failed: %s",
                               strerror(errno));
                goto done;
            }
            wait = radar_wait_socket(socket_handle, POLLIN, running, deadline);
            if (wait == 1)
                continue;
            result = radar_wait_result(wait);
            (void)snprintf(error, error_capacity,
                           result == RADAR_HTTP_TIMEOUT ?
                           "Radar HTTP response timed out" :
                           "Radar HTTP receive failed");
            goto done;
        }
        if (response.length + (size_t)count > RADAR_HTTP_LIMIT)
        {
            (void)snprintf(error, error_capacity,
                           "Radar HTTP response exceeds size limit");
            goto done;
        }
        if (!radar_string_append(&response, (const char *)buffer,
                                 (size_t)count))
        {
            (void)snprintf(error, error_capacity,
                           "Unable to allocate radar HTTP response");
            goto done;
        }
    }
    if (!have_headers)
    {
        (void)snprintf(error, error_capacity, "Invalid radar HTTP response");
        goto done;
    }
    if (status >= 300 && status < 400)
    {
        size_t location_length = 0U;
        const char *location = radar_http_header(response.data, header_length,
                                                 "Location", &location_length);
        if (location != NULL && location_length != 0U)
        {
            *redirect = radar_copy_n(location, location_length);
            if (*redirect == NULL)
                (void)snprintf(error, error_capacity,
                               "Unable to allocate redirect URL");
            else
                result = RADAR_HTTP_OK;
            goto done;
        }
    }
    if (status < 200 || status >= 300)
    {
        (void)snprintf(error, error_capacity,
                       "Radar HTTP server returned status %d", status);
        goto done;
    }
    {
        const char *content = response.data + body_offset;
        size_t available = response.length - body_offset;
        if (chunked)
        {
            RadarString decoded = {NULL, 0U, 0U};
            if (radar_chunked_scan(content, available, &decoded) != 1)
            {
                free(decoded.data);
                (void)snprintf(error, error_capacity,
                               "Incomplete chunked radar HTTP response");
                goto done;
            }
            if (decoded.data == NULL)
                decoded.data = (char *)calloc(1U, 1U);
            if (decoded.data == NULL)
            {
                (void)snprintf(error, error_capacity,
                               "Unable to allocate radar HTTP body");
                goto done;
            }
            *body = (unsigned char *)decoded.data;
            *body_length = decoded.length;
        }
        else
        {
            if (has_content_length)
            {
                if (available < (size_t)content_length)
                {
                    (void)snprintf(error, error_capacity,
                                   "Truncated radar HTTP response "
                                   "(%zu of %llu bytes)", available,
                                   content_length);
                    goto done;
                }
                available = (size_t)content_length;
            }
            *body = (unsigned char *)radar_copy_n(content, available);
            if (*body == NULL)
            {
                (void)snprintf(error, error_capacity,
                               "Unable to allocate radar HTTP body");
                goto done;
            }
            *body_length = available;
        }
    }
    result = RADAR_HTTP_OK;
done:
    if (socket_handle != RADAR_INVALID_SOCKET)
        (void)radar_close_socket(socket_handle);
    if (addresses != NULL)
        freeaddrinfo(addresses);
    free(host);
    free(port);
    free(path);
    free(response.data);
    return result;
}

static char *radar_resolve_redirect(const char *base, const char *location)
{
    const char *scheme_end;
    const char *authority_end;
    size_t prefix_length;
    int needed;
    char *resolved;
    if (strncmp(location, "http://", 7U) == 0)
        return radar_copy(location);
    if (strncmp(location, "https://", 8U) == 0)
        return NULL;
    if (strncmp(location, "//", 2U) == 0)
    {
        needed = snprintf(NULL, 0, "http:%s", location);
        if (needed < 0)
            return NULL;
        resolved = (char *)malloc((size_t)needed + 1U);
        if (resolved != NULL)
            (void)snprintf(resolved, (size_t)needed + 1U, "http:%s",
                           location);
        return resolved;
    }
    scheme_end = strstr(base, "://");
    if (scheme_end == NULL)
        return NULL;
    authority_end = strchr(scheme_end + 3, '/');
    if (location[0] == '/')
        prefix_length = authority_end == NULL
            ? strlen(base) : (size_t)(authority_end - base);
    else
    {
        const char *last_slash = strrchr(base, '/');
        if (last_slash == NULL || last_slash < scheme_end + 3)
            last_slash = base + strlen(base);
        prefix_length = (size_t)(last_slash - base) + 1U;
        if (prefix_length > strlen(base))
        {
            needed = snprintf(NULL, 0, "%s/%s", base, location);
            if (needed < 0)
                return NULL;
            resolved = (char *)malloc((size_t)needed + 1U);
            if (resolved != NULL)
                (void)snprintf(resolved, (size_t)needed + 1U, "%s/%s", base,
                               location);
            return resolved;
        }
    }
    needed = snprintf(NULL, 0, "%.*s%s", (int)prefix_length, base, location);
    if (needed < 0)
        return NULL;
    resolved = (char *)malloc((size_t)needed + 1U);
    if (resolved != NULL)
        (void)snprintf(resolved, (size_t)needed + 1U, "%.*s%s",
                       (int)prefix_length, base, location);
    return resolved;
}

static RadarHttpResult radar_http_get(const char *url, double timeout,
                                      const atomic_bool *running,
                                      unsigned char **body,
                                      size_t *body_length, int *status,
                                      char *error, size_t error_capacity)
{
    char *current = radar_copy(url);
    unsigned int redirects;
    double deadline = radar_monotonic() + timeout;
    *status = 0;
    if (current == NULL)
    {
        (void)snprintf(error, error_capacity,
                       "Unable to allocate radar request URL");
        return RADAR_HTTP_ERROR;
    }
    for (redirects = 0U; redirects <= 10U; ++redirects)
    {
        char *location = NULL;
        RadarHttpResult result = radar_http_get_once(
            current, running, deadline, body, body_length, &location, status,
            error, error_capacity);
        if (result != RADAR_HTTP_OK)
        {
            free(current);
            return result;
        }
        if (location == NULL)
        {
            free(current);
            return RADAR_HTTP_OK;
        }
        if (redirects == 10U)
        {
            free(location);
            free(current);
            (void)snprintf(error, error_capacity,
                           "Too many radar HTTP redirects");
            return RADAR_HTTP_ERROR;
        }
        {
            char *next = radar_resolve_redirect(current, location);
            free(location);
            free(current);
            if (next == NULL)
            {
                (void)snprintf(error, error_capacity,
                               "Unsupported or invalid radar redirect");
                return RADAR_HTTP_ERROR;
            }
            current = next;
        }
    }
    free(current);
    return RADAR_HTTP_ERROR;
}

static void radar_init_clear(RadarTrackerModule *tracker)
{
    free(tracker->host);
    free(tracker->path);
    free(tracker->url);
    free(tracker->last_error);
    tracker->host = NULL;
    tracker->path = NULL;
    tracker->url = NULL;
    tracker->last_error = NULL;
}

/* Caller holds the mutex.  On allocation failure the old text is kept. */
static void radar_set_last_error_locked(RadarTrackerModule *tracker,
                                        const char *error)
{
    char *copy = radar_copy(error);
    if (copy == NULL)
        return;
    free(tracker->last_error);
    tracker->last_error = copy;
}

/* Wait on the stop condition (CLOCK_MONOTONIC) until `seconds` elapsed or
 * stop() is requested; spurious wake-ups resume the wait. */
static void radar_sleep(RadarTrackerModule *tracker, double seconds)
{
    struct timespec deadline;
    double whole = floor(seconds);
    (void)clock_gettime(CLOCK_MONOTONIC, &deadline);
    deadline.tv_sec += (time_t)whole;
    deadline.tv_nsec += (long)((seconds - whole) * 1000000000.0);
    if (deadline.tv_nsec >= 1000000000L)
    {
        ++deadline.tv_sec;
        deadline.tv_nsec -= 1000000000L;
    }
    radar_mutex_lock(tracker);
    while (!tracker->stop_requested)
    {
        int rc = pthread_cond_timedwait(&tracker->stop_condition,
                                        &tracker->mutex, &deadline);
        if (rc == ETIMEDOUT || (rc != 0 && rc != EINTR))
            break;
    }
    radar_mutex_unlock(tracker);
}

static void *radar_poll_thread(void *context)
{
    RadarTrackerModule *tracker = (RadarTrackerModule *)context;
    while (atomic_load(&tracker->running))
    {
        unsigned char *body = NULL;
        size_t body_length = 0U;
        char error[256] = "";
        int status = 0;
        RadarHttpResult result = radar_http_get(
            tracker->url, tracker->request_timeout_sec, &tracker->running,
            &body, &body_length, &status, error, sizeof(error));
        if (result == RADAR_HTTP_STOPPED)
        {
            free(body);
            break;
        }
        if (result == RADAR_HTTP_OK)
        {
            double now = radar_now();
            double mono = radar_monotonic();
            size_t decoded_length = 0U;
            size_t records = 0U;
            size_t accepted = 0U;
            unsigned char *decoded =
                radar_utf8_decode_ignore(body, body_length, &decoded_length);
            radar_mutex_lock(tracker);
            ++tracker->stats.poll_count;
            tracker->stats.last_http_status = status;
            if (decoded != NULL &&
                radar_ingest_json_locked(tracker, decoded, decoded_length, now,
                                         &records, &accepted))
            {
                ++tracker->rx_count;
                tracker->last_rx_time = now;
                tracker->has_last_rx_time = true;
                tracker->link_ok = true;
                radar_set_last_error_locked(tracker, "");
                ++tracker->stats.success_count;
                tracker->stats.last_payload_records = records;
                tracker->stats.last_payload_accepted = accepted;
                tracker->stats.last_payload_bytes = decoded_length;
                tracker->stats.has_last_rx = true;
                tracker->stats.last_rx_wall = now;
                tracker->stats.last_rx_monotonic = mono;
            }
            else
            {
                tracker->link_ok = false;
                ++tracker->stats.parse_error_count;
                radar_set_last_error_locked(tracker,
                                            "Invalid JSON from radar server");
            }
            tracker->stats.link_ok = tracker->link_ok;
            (void)radar_purge_stale_locked(tracker, radar_now());
            radar_mutex_unlock(tracker);
            free(decoded);
            free(body);
        }
        else
        {
            radar_mutex_lock(tracker);
            ++tracker->stats.poll_count;
            ++tracker->stats.http_error_count;
            if (result == RADAR_HTTP_TIMEOUT)
                ++tracker->stats.timeout_count;
            tracker->stats.last_http_status = status;
            radar_set_last_error_locked(tracker, error);
            tracker->link_ok = false;
            tracker->stats.link_ok = false;
            (void)radar_purge_stale_locked(tracker, radar_now());
            radar_mutex_unlock(tracker);
        }
        radar_sleep(tracker, tracker->poll_interval_sec);
    }
    return NULL;
}

bool RadarTrackerModule_init(RadarTrackerModule *tracker, const char *host,
                             int port, const char *path,
                             double poll_interval_sec,
                             double request_timeout_sec,
                             double max_track_age_sec,
                             double max_radius_km,
                             const char *altitude_reference)
{
    char *trimmed_host;
    char *trimmed_path;
    size_t path_start = 0U;
    if (tracker == NULL)
        return false;
    memset(tracker, 0, sizeof(*tracker));
    trimmed_host = radar_strip_copy(host == NULL ? "None" : host);
    trimmed_path = radar_strip_copy(path == NULL ? "" : path);
    if (trimmed_host == NULL || trimmed_path == NULL)
    {
        free(trimmed_host);
        free(trimmed_path);
        return false;
    }
    while (trimmed_path[path_start] == '/')
        ++path_start;
    if (path_start != 0U)
        memmove(trimmed_path, trimmed_path + path_start,
                strlen(trimmed_path + path_start) + 1U);
    tracker->host = trimmed_host;
    tracker->port = port;
    tracker->path = trimmed_path;
    {
        int needed = snprintf(NULL, 0, "http://%s:%d/%s", trimmed_host, port,
                              trimmed_path);
        if (needed < 0)
            goto init_fail;
        tracker->url = (char *)malloc((size_t)needed + 1U);
        if (tracker->url == NULL)
            goto init_fail;
        (void)snprintf(tracker->url, (size_t)needed + 1U,
                       "http://%s:%d/%s", trimmed_host, port, trimmed_path);
    }
    tracker->poll_interval_sec = poll_interval_sec < 0.05
        ? 0.05 : poll_interval_sec;
    tracker->request_timeout_sec = request_timeout_sec < 0.1
        ? 0.1 : request_timeout_sec;
    tracker->max_track_age_sec = max_track_age_sec < 1.0
        ? 1.0 : max_track_age_sec;
    tracker->max_radius_km = max_radius_km < 0.1 ? 0.1 : max_radius_km;
    {
        char *reference = radar_strip_copy(altitude_reference == NULL
                                           ? "" : altitude_reference);
        if (reference == NULL)
            goto init_fail;
        tracker->altitude_reference_msl =
            radar_casecmp(reference, "msl") == 0;
        free(reference);
    }
    tracker->smoothing_sec = 0.35;
    tracker->prediction_hold_sec = 1.0;
    tracker->drop_after_sec = 2.0;
    tracker->last_error = radar_copy("");
    if (tracker->last_error == NULL)
        goto init_fail;
    if (pthread_mutex_init(&tracker->mutex, NULL) != 0)
        goto init_fail;
    tracker->mutex_initialized = true;
    {
        /* The poll-interval wait uses CLOCK_MONOTONIC so wall-clock steps
         * (NTP, GPS time set) cannot stretch or skip the sleep. */
        pthread_condattr_t attributes;
        bool cond_ok = false;
        if (pthread_condattr_init(&attributes) == 0)
        {
            cond_ok = pthread_condattr_setclock(&attributes,
                                                CLOCK_MONOTONIC) == 0 &&
                      pthread_cond_init(&tracker->stop_condition,
                                        &attributes) == 0;
            (void)pthread_condattr_destroy(&attributes);
        }
        if (!cond_ok)
        {
            (void)pthread_mutex_destroy(&tracker->mutex);
            tracker->mutex_initialized = false;
            goto init_fail;
        }
    }
    atomic_init(&tracker->running, false);
    return true;
init_fail:
    radar_init_clear(tracker);
    return false;
}

bool RadarTrackerModule_init_default(RadarTrackerModule *tracker)
{
    return RadarTrackerModule_init(tracker, "127.0.0.1", 8080, "/tracks",
                                   0.5, 1.0, 5.0, 100.0, "agl");
}

bool RadarTrackerModule_start(RadarTrackerModule *tracker)
{
    if (tracker == NULL || !tracker->mutex_initialized)
        return false;
    if (atomic_load(&tracker->running) || tracker->rx_thread_started)
        return true;
    radar_mutex_lock(tracker);
    tracker->stop_requested = false;
    radar_mutex_unlock(tracker);
    atomic_store(&tracker->running, true);
    if (pthread_create(&tracker->rx_thread, NULL, radar_poll_thread,
                       tracker) != 0)
    {
        /* No thread exists; leave the module exactly as stopped. */
        atomic_store(&tracker->running, false);
        return false;
    }
    tracker->rx_thread_started = true;
    return true;
}

void RadarTrackerModule_stop(RadarTrackerModule *tracker)
{
    if (tracker == NULL)
        return;
    if (!tracker->mutex_initialized)
        return;
    atomic_store(&tracker->running, false);
    if (tracker->mutex_initialized)
    {
        radar_mutex_lock(tracker);
        tracker->stop_requested = true;
        (void)pthread_cond_broadcast(&tracker->stop_condition);
        radar_mutex_unlock(tracker);
    }
    if (tracker->rx_thread_started)
    {
        (void)pthread_join(tracker->rx_thread, NULL);
        tracker->rx_thread_started = false;
    }
}

void RadarTrackerModule_destroy(RadarTrackerModule *tracker)
{
    size_t slot;
    if (tracker == NULL)
        return;
    RadarTrackerModule_stop(tracker);
    radar_tracks_clear(tracker->tracks, tracker->track_count);
    tracker->tracks = NULL;
    tracker->track_count = 0U;
    for (slot = 0U; slot < RADAR_SLOT_COUNT; ++slot)
    {
        free(tracker->slot_ids[slot]);
        tracker->slot_ids[slot] = NULL;
    }
    free(tracker->host);
    free(tracker->path);
    free(tracker->url);
    free(tracker->last_error);
    tracker->host = NULL;
    tracker->path = NULL;
    tracker->url = NULL;
    tracker->last_error = NULL;
    if (tracker->mutex_initialized)
    {
        (void)pthread_cond_destroy(&tracker->stop_condition);
        (void)pthread_mutex_destroy(&tracker->mutex);
        tracker->mutex_initialized = false;
    }
}

void RadarTrackerModule_set_own_gps(RadarTrackerModule *tracker,
                                   bool has_lat, double lat,
                                   bool has_lon, double lon,
                                   bool has_alt_m, double alt_m,
                                   bool has_course_deg, double course_deg)
{
    if (tracker == NULL || !tracker->mutex_initialized)
        return;
    radar_mutex_lock(tracker);
    tracker->has_own_lat = has_lat;
    tracker->own_lat = lat;
    tracker->has_own_lon = has_lon;
    tracker->own_lon = lon;
    tracker->has_own_alt_m = has_alt_m;
    tracker->own_alt_m = alt_m;
    tracker->has_own_course_deg = has_course_deg;
    tracker->own_course_deg = course_deg;
    radar_mutex_unlock(tracker);
}

void RadarTrackerModule_configure_display_smoothing(
    RadarTrackerModule *tracker, bool set_smoothing_sec,
    double smoothing_sec, bool set_prediction_hold_sec,
    double prediction_hold_sec, bool set_drop_after_sec,
    double drop_after_sec)
{
    if (tracker == NULL || !tracker->mutex_initialized)
        return;
    radar_mutex_lock(tracker);
    if (set_smoothing_sec)
        tracker->smoothing_sec = smoothing_sec < 0.0 ? 0.0 : smoothing_sec;
    if (set_prediction_hold_sec)
        tracker->prediction_hold_sec =
            prediction_hold_sec < 0.0 ? 0.0 : prediction_hold_sec;
    if (set_drop_after_sec)
        tracker->drop_after_sec = drop_after_sec < 0.0 ? 0.0 : drop_after_sec;
    radar_mutex_unlock(tracker);
}

bool RadarTrackerModule_ingest_payload(RadarTrackerModule *tracker,
                                       const unsigned char *payload,
                                       size_t payload_length,
                                       bool has_now, double now)
{
    bool result;
    size_t records = 0U;
    size_t accepted = 0U;
    if (tracker == NULL || !tracker->mutex_initialized ||
        (payload == NULL && payload_length != 0U))
        return false;
    if (payload == NULL)
        payload = (const unsigned char *)"";
    if (!has_now)
        now = radar_now();
    radar_mutex_lock(tracker);
    result = radar_ingest_json_locked(tracker, payload, payload_length, now,
                                      &records, &accepted);
    radar_mutex_unlock(tracker);
    return result;
}

size_t RadarTrackerModule_purge_stale(RadarTrackerModule *tracker,
                                      bool has_now, double now)
{
    size_t removed;
    if (tracker == NULL || !tracker->mutex_initialized)
        return 0U;
    if (!has_now)
        now = radar_now();
    radar_mutex_lock(tracker);
    removed = radar_purge_stale_locked(tracker, now);
    radar_mutex_unlock(tracker);
    return removed;
}

/* Caller holds the mutex. */
static void radar_copy_stats_locked(const RadarTrackerModule *tracker,
                                    double mono, RadarRxStats *stats)
{
    *stats = tracker->stats;
    stats->last_rx_age_sec = 0.0;
    if (stats->has_last_rx)
    {
        stats->last_rx_age_sec = mono - stats->last_rx_monotonic;
        if (stats->last_rx_age_sec < 0.0)
            stats->last_rx_age_sec = 0.0;
    }
}

bool RadarTrackerModule_get_rx_stats(RadarTrackerModule *tracker,
                                     RadarRxStats *stats)
{
    double mono;
    if (tracker == NULL || stats == NULL || !tracker->mutex_initialized)
        return false;
    mono = radar_monotonic();
    radar_mutex_lock(tracker);
    radar_copy_stats_locked(tracker, mono, stats);
    radar_mutex_unlock(tracker);
    return true;
}

bool RadarTrackerModule_is_fresh(RadarTrackerModule *tracker,
                                 double max_age_sec)
{
    RadarRxStats stats;
    if (!(max_age_sec >= 0.0) ||
        !RadarTrackerModule_get_rx_stats(tracker, &stats))
        return false;
    return stats.link_ok && stats.has_last_rx &&
           stats.last_rx_age_sec <= max_age_sec;
}

static void radar_predict_display(RadarTrackerModule *tracker,
                                 RadarTrack *row, double now,
                                 RadarTrack *output, bool *visible)
{
    double dt;
    double east;
    double north;
    double up;
    double azimuth;
    double elevation;
    double range;
    double age;
    double frame_dt;
    double blend;
    *visible = true;
    if (!radar_track_copy(output, row))
    {
        *visible = false;
        return;
    }
    if (!row->has_geometry)
        return;
    dt = now - row->geometry_time;
    if (dt < 0.0)
        dt = 0.0;
    if (dt > RADAR_MAX_PREDICTION_SEC)
        dt = RADAR_MAX_PREDICTION_SEC;
    if (dt > tracker->prediction_hold_sec)
        dt = tracker->prediction_hold_sec;
    east = row->east_smooth_m + row->vel_east_mps * dt;
    north = row->north_smooth_m + row->vel_north_mps * dt;
    up = row->up_smooth_m + row->vel_up_mps * dt;
    radar_az_el_range(east, north, up, &azimuth, &elevation, &range);
    output->east_m = east;
    output->north_m = north;
    output->up_m = up;
    output->range_km = range / 1000.0;
    output->bearing_deg = azimuth;
    output->pan_deg = azimuth;
    output->tilt_deg = row->alt_ft.present ? elevation : 0.0;
    output->prediction_age_sec = dt;

    age = now - row->last_update;
    if (age < 0.0)
        age = 0.0;
    output->last_update_age_sec = age;
    output->stale = age > tracker->prediction_hold_sec;
    if (tracker->drop_after_sec > 0.0 && age > tracker->drop_after_sec)
    {
        *visible = false;
        return;
    }
    if (!row->has_display)
    {
        row->display_east_m = east;
        row->display_north_m = north;
        row->display_up_m = up;
    }
    else
    {
        frame_dt = now - row->display_time;
        if (frame_dt < 0.0)
            frame_dt = 0.0;
        if (frame_dt > 1.0)
            frame_dt = 1.0;
        blend = tracker->smoothing_sec <= 1e-6 ? 1.0 :
                1.0 - exp(-frame_dt / tracker->smoothing_sec);
        row->display_east_m += (east - row->display_east_m) * blend;
        row->display_north_m += (north - row->display_north_m) * blend;
        row->display_up_m += (up - row->display_up_m) * blend;
    }
    row->display_time = now;
    row->has_display = true;
    radar_az_el_range(row->display_east_m, row->display_north_m,
                      row->display_up_m, &azimuth, &elevation, &range);
    output->east_m = row->display_east_m;
    output->north_m = row->display_north_m;
    output->up_m = row->display_up_m;
    output->range_km = range / 1000.0;
    output->bearing_deg = azimuth;
    output->pan_deg = azimuth;
    output->tilt_deg = row->alt_ft.present ? elevation : 0.0;
    output->in_range = output->range_km <= tracker->max_radius_km;
}

static int radar_compare_targets(const void *left, const void *right)
{
    const RadarTrack *a = (const RadarTrack *)left;
    const RadarTrack *b = (const RadarTrack *)right;
    if (a->range_km < b->range_km)
        return -1;
    if (a->range_km > b->range_km)
        return 1;
    return strcmp(a->drone_id, b->drone_id);
}

bool RadarTrackerModule_get_snapshot(RadarTrackerModule *tracker,
                                     RadarSnapshot *snapshot)
{
    return RadarTrackerModule_get_snapshot_at(tracker, radar_now(), snapshot);
}

bool RadarTrackerModule_get_snapshot_at(RadarTrackerModule *tracker,
                                        double now,
                                        RadarSnapshot *snapshot)
{
    size_t index;
    double mono;
    if (snapshot != NULL)
        memset(snapshot, 0, sizeof(*snapshot));
    if (tracker == NULL || snapshot == NULL ||
        !tracker->mutex_initialized)
        return false;
    mono = radar_monotonic();
    radar_mutex_lock(tracker);
    snapshot->timestamp = now;
    snapshot->timestamp_monotonic = mono;
    radar_copy_stats_locked(tracker, mono, &snapshot->rx_stats);
    snapshot->connected = tracker->link_ok;
    snapshot->url = radar_copy(tracker->url);
    snapshot->last_error = radar_copy(tracker->last_error);
    snapshot->has_last_rx_age_sec = tracker->has_last_rx_time;
    if (tracker->has_last_rx_time)
    {
        snapshot->last_rx_age_sec = now - tracker->last_rx_time;
        if (snapshot->last_rx_age_sec < 0.0)
            snapshot->last_rx_age_sec = 0.0;
    }
    snapshot->has_own_lat = tracker->has_own_lat;
    snapshot->own_lat = tracker->own_lat;
    snapshot->has_own_lon = tracker->has_own_lon;
    snapshot->own_lon = tracker->own_lon;
    snapshot->has_own_alt_m = tracker->has_own_alt_m;
    snapshot->own_alt_m = tracker->own_alt_m;
    snapshot->has_own_course_deg = tracker->has_own_course_deg;
    snapshot->own_course_deg = tracker->own_course_deg;
    snapshot->targets = (RadarTrack *)calloc(tracker->track_count,
                                             sizeof(*snapshot->targets));
    if (tracker->track_count != 0U && snapshot->targets == NULL)
    {
        radar_mutex_unlock(tracker);
        RadarSnapshot_destroy(snapshot);
        return false;
    }
    for (index = 0U; index < tracker->track_count; ++index)
    {
        RadarTrack predicted;
        bool visible;
        if (!tracker->tracks[index].in_range)
            continue;
        memset(&predicted, 0, sizeof(predicted));
        radar_predict_display(tracker, &tracker->tracks[index], now,
                              &predicted, &visible);
        if (!visible)
        {
            radar_track_clear(&predicted);
            continue;
        }
        predicted.slot = tracker->tracks[index].slot;
        snapshot->targets[snapshot->target_count++] = predicted;
    }
    if (snapshot->target_count > 1U)
        qsort(snapshot->targets, snapshot->target_count,
              sizeof(*snapshot->targets), radar_compare_targets);
    radar_mutex_unlock(tracker);
    if (snapshot->url == NULL || snapshot->last_error == NULL)
    {
        RadarSnapshot_destroy(snapshot);
        return false;
    }
    return true;
}

void RadarSnapshot_destroy(RadarSnapshot *snapshot)
{
    if (snapshot == NULL)
        return;
    radar_tracks_clear(snapshot->targets, snapshot->target_count);
    free(snapshot->url);
    free(snapshot->last_error);
    memset(snapshot, 0, sizeof(*snapshot));
}

static bool radar_json_optional_number(RadarString *json,
                                       RadarOptionalDouble value)
{
    return value.present ? radar_json_number(json, value.value) :
                           radar_string_append(json, "null", 4U);
}

char *RadarSnapshot_to_json(const RadarSnapshot *snapshot)
{
    RadarString json = {NULL, 0U, 0U};
    size_t index;
    if (snapshot == NULL)
        return NULL;
    if (!RADAR_APPEND_LITERAL(&json, "{\"timestamp\":") ||
        !radar_json_number(&json, snapshot->timestamp) ||
        !RADAR_APPEND_LITERAL(&json, ",\"connection\":{\"connected\":") ||
        !radar_string_append(&json, snapshot->connected ? "true" : "false",
                             snapshot->connected ? 4U : 5U) ||
        !RADAR_APPEND_LITERAL(&json, ",\"url\":") ||
        !radar_json_string(&json, snapshot->url) ||
        !RADAR_APPEND_LITERAL(&json, ",\"last_rx_age_sec\":") ||
        !radar_json_optional_number(&json, (RadarOptionalDouble){
            snapshot->has_last_rx_age_sec, snapshot->last_rx_age_sec}) ||
        !RADAR_APPEND_LITERAL(&json, ",\"last_error\":") ||
        !radar_json_string(&json, snapshot->last_error) ||
        !RADAR_APPEND_LITERAL(&json, "},\"ownship\":{\"lat\":") ||
        !radar_json_optional_number(&json, (RadarOptionalDouble){
            snapshot->has_own_lat, snapshot->own_lat}) ||
        !RADAR_APPEND_LITERAL(&json, ",\"lon\":") ||
        !radar_json_optional_number(&json, (RadarOptionalDouble){
            snapshot->has_own_lon, snapshot->own_lon}) ||
        !RADAR_APPEND_LITERAL(&json, ",\"alt_m\":") ||
        !radar_json_optional_number(&json, (RadarOptionalDouble){
            snapshot->has_own_alt_m, snapshot->own_alt_m}) ||
        !RADAR_APPEND_LITERAL(&json, ",\"course_deg\":") ||
        !radar_json_optional_number(&json, (RadarOptionalDouble){
            snapshot->has_own_course_deg, snapshot->own_course_deg}) ||
        !RADAR_APPEND_LITERAL(&json, "},\"targets\":["))
        goto fail;
    for (index = 0U; index < snapshot->target_count; ++index)
    {
        const RadarTrack *target = &snapshot->targets[index];
        if (index != 0U && !RADAR_APPEND_LITERAL(&json, ","))
            goto fail;
        if (!RADAR_APPEND_LITERAL(&json, "{\"drone_id\":") ||
            !radar_json_string(&json, target->drone_id) ||
            !RADAR_APPEND_LITERAL(&json, ",\"target_name\":") ||
            !radar_json_string(&json, target->target_name) ||
            !RADAR_APPEND_LITERAL(&json, ",\"target_type\":") ||
            !radar_string_append(&json,
                target->target_type_json == NULL ? "null" :
                target->target_type_json,
                target->target_type_json == NULL ? 4U :
                strlen(target->target_type_json)) ||
            !RADAR_APPEND_LITERAL(&json, ",\"radar_time_ms\":") ||
            !radar_json_optional_number(&json, target->radar_time_ms) ||
            !RADAR_APPEND_LITERAL(&json, ",\"lat\":") ||
            !radar_json_optional_number(&json, target->lat) ||
            !RADAR_APPEND_LITERAL(&json, ",\"lon\":") ||
            !radar_json_optional_number(&json, target->lon) ||
            !RADAR_APPEND_LITERAL(&json, ",\"alt_m\":") ||
            !radar_json_optional_number(&json, target->alt_m) ||
            !RADAR_APPEND_LITERAL(&json, ",\"alt_ft\":") ||
            !radar_json_optional_number(&json, target->alt_ft) ||
            !RADAR_APPEND_LITERAL(&json, ",\"last_update\":") ||
            !radar_json_number(&json, target->last_update) ||
            !RADAR_APPEND_LITERAL(&json, ",\"range_km\":") ||
            !radar_json_number(&json, target->range_km) ||
            !RADAR_APPEND_LITERAL(&json, ",\"bearing_deg\":") ||
            !radar_json_number(&json, target->bearing_deg) ||
            !RADAR_APPEND_LITERAL(&json, ",\"pan_deg\":") ||
            !radar_json_number(&json, target->pan_deg) ||
            !RADAR_APPEND_LITERAL(&json, ",\"tilt_deg\":") ||
            !radar_json_number(&json, target->tilt_deg) ||
            !RADAR_APPEND_LITERAL(&json, ",\"east_m\":") ||
            !radar_json_number(&json, target->east_m) ||
            !RADAR_APPEND_LITERAL(&json, ",\"north_m\":") ||
            !radar_json_number(&json, target->north_m) ||
            !RADAR_APPEND_LITERAL(&json, ",\"up_m\":") ||
            !radar_json_number(&json, target->up_m) ||
            !RADAR_APPEND_LITERAL(&json, ",\"east_smooth_m\":") ||
            !radar_json_number(&json, target->east_smooth_m) ||
            !RADAR_APPEND_LITERAL(&json, ",\"north_smooth_m\":") ||
            !radar_json_number(&json, target->north_smooth_m) ||
            !RADAR_APPEND_LITERAL(&json, ",\"up_smooth_m\":") ||
            !radar_json_number(&json, target->up_smooth_m) ||
            !RADAR_APPEND_LITERAL(&json, ",\"geometry_time\":") ||
            !radar_json_number(&json, target->geometry_time) ||
            !RADAR_APPEND_LITERAL(&json, ",\"vel_east_mps\":") ||
            !radar_json_number(&json, target->vel_east_mps) ||
            !RADAR_APPEND_LITERAL(&json, ",\"vel_north_mps\":") ||
            !radar_json_number(&json, target->vel_north_mps) ||
            !RADAR_APPEND_LITERAL(&json, ",\"vel_up_mps\":") ||
            !radar_json_number(&json, target->vel_up_mps) ||
            !RADAR_APPEND_LITERAL(&json, ",\"prediction_age_sec\":") ||
            !radar_json_number(&json, target->prediction_age_sec) ||
            !RADAR_APPEND_LITERAL(&json, ",\"last_update_age_sec\":") ||
            !radar_json_number(&json, target->last_update_age_sec) ||
            !RADAR_APPEND_LITERAL(&json, ",\"stale\":") ||
            !radar_string_append(&json, target->stale ? "true" : "false",
                                 target->stale ? 4U : 5U) ||
            !RADAR_APPEND_LITERAL(&json, ",\"_in_range\":") ||
            !radar_string_append(&json, target->in_range ? "true" : "false",
                                 target->in_range ? 4U : 5U) ||
            !RADAR_APPEND_LITERAL(&json, ",\"hex\":") ||
            !radar_json_string(&json, target->drone_id) ||
            !RADAR_APPEND_LITERAL(&json, ",\"list_no\":"))
            goto fail;
        if (target->slot < 0)
        {
            if (!RADAR_APPEND_LITERAL(&json, "null"))
                goto fail;
        }
        else
        {
            char number[24];
            int length = snprintf(number, sizeof(number), "%d", target->slot);
            if (length < 0 || !radar_string_append(&json, number,
                                                   (size_t)length))
                goto fail;
        }
        if (!RADAR_APPEND_LITERAL(&json, "}"))
            goto fail;
    }
    {
        const RadarRxStats *s = &snapshot->rx_stats;
        char text[512];
        int length = snprintf(text, sizeof(text),
            "],\"diagnostics\":{\"poll_count\":%llu,\"success_count\":%llu,"
            "\"http_error_count\":%llu,\"timeout_count\":%llu,"
            "\"parse_error_count\":%llu,\"last_http_status\":%d,"
            "\"last_payload_records\":%zu,\"last_payload_accepted\":%zu,"
            "\"last_payload_bytes\":%zu,\"link_ok\":%s,\"last_rx_age_sec\":",
            (unsigned long long)s->poll_count,
            (unsigned long long)s->success_count,
            (unsigned long long)s->http_error_count,
            (unsigned long long)s->timeout_count,
            (unsigned long long)s->parse_error_count, s->last_http_status,
            s->last_payload_records, s->last_payload_accepted,
            s->last_payload_bytes, s->link_ok ? "true" : "false");
        if (length < 0 || (size_t)length >= sizeof(text) ||
            !radar_string_append(&json, text, (size_t)length) ||
            !radar_json_optional_number(&json, (RadarOptionalDouble){
                s->has_last_rx, s->last_rx_age_sec}) ||
            !RADAR_APPEND_LITERAL(&json, "}}"))
            goto fail;
    }
    return json.data;
fail:
    free(json.data);
    return NULL;
}

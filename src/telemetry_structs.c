
#include "telemetry_structs.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* =====================================================================
 * Output sink: either a FILE* or a caller buffer with snprintf semantics.
 * ===================================================================== */

typedef struct
{
    FILE *file;
    char *buffer;
    size_t capacity;
    size_t length;  /* bytes the full output needs */
    bool failed;
} JsonSink;

static void sink_write(JsonSink *sink, const char *data, size_t size)
{
    if (sink->failed || size == 0U)
        return;
    if (sink->file != NULL)
    {
        if (fwrite(data, 1U, size, sink->file) != size)
            sink->failed = true;
    }
    else if (sink->buffer != NULL && sink->capacity != 0U &&
             sink->length < sink->capacity - 1U)
    {
        size_t room = sink->capacity - 1U - sink->length;
        memcpy(sink->buffer + sink->length, data, size < room ? size : room);
    }
    if (size > SIZE_MAX - sink->length)
        sink->failed = true;
    else
        sink->length += size;
}

static void sink_text(JsonSink *sink, const char *text)
{
    sink_write(sink, text, strlen(text));
}

static void sink_printf(JsonSink *sink, const char *format, ...)
{
    char small[64];
    va_list arguments;
    int needed;
    va_start(arguments, format);
    needed = vsnprintf(small, sizeof(small), format, arguments);
    va_end(arguments);
    if (needed < 0)
    {
        sink->failed = true;
        return;
    }
    if ((size_t)needed < sizeof(small))
    {
        sink_write(sink, small, (size_t)needed);
        return;
    }
    {
        char *large = (char *)malloc((size_t)needed + 1U);
        if (large == NULL)
        {
            sink->failed = true;
            return;
        }
        va_start(arguments, format);
        (void)vsnprintf(large, (size_t)needed + 1U, format, arguments);
        va_end(arguments);
        sink_write(sink, large, (size_t)needed);
        free(large);
    }
}

static void sink_string(JsonSink *sink, const char *value)
{
    static const char hex[] = "0123456789abcdef";
    const unsigned char *cursor;

    if (value == NULL)
    {
        sink_text(sink, "null");
        return;
    }
    sink_write(sink, "\"", 1U);
    for (cursor = (const unsigned char *)value; *cursor != '\0'; ++cursor)
    {
        unsigned char character = *cursor;
        if (character == '"' || character == '\\')
        {
            char escaped[2] = {'\\', (char)character};
            sink_write(sink, escaped, 2U);
        }
        else if (character < 0x20)
        {
            char escaped[6] = {'\\', 'u', '0', '0', hex[character >> 4],
                               hex[character & 0x0f]};
            sink_write(sink, escaped, 6U);
        }
        else
            sink_write(sink, (const char *)cursor, 1U);
    }
    sink_write(sink, "\"", 1U);
}

/* Non-finite values are not representable in JSON: write null. */
static void sink_double(JsonSink *sink, double value)
{
    if (!isfinite(value))
        sink_text(sink, "null");
    else
        sink_printf(sink, "%.17g", value);
}

static size_t sink_finish(JsonSink *sink)
{
    if (sink->buffer != NULL && sink->capacity != 0U)
        sink->buffer[sink->length < sink->capacity ? sink->length
                                                   : sink->capacity - 1U] =
            '\0';
    return sink->length;
}

static JsonSink buffer_sink(char *buffer, size_t capacity)
{
    JsonSink sink = {NULL, buffer, capacity, 0U, false};
    if (buffer == NULL)
        sink.capacity = 0U;
    return sink;
}

/* =====================================================================
 * Field tables shared by the writers and readers.
 * ===================================================================== */

typedef enum
{
    JF_INT,
    JF_DOUBLE,
    JF_BOOL,
    JF_U16,
    JF_U32,
    JF_U64,
    JF_TEXT,   /* char[] of text_capacity, omitted when empty */
    JF_CSTR    /* const char * (TelemetryData), written as string/null */
} JsonFieldType;

#define NO_FLAG ((size_t)-1)

typedef struct
{
    const char *name;
    JsonFieldType type;
    size_t offset;
    size_t present_offset; /* bool in the struct, or NO_FLAG */
    size_t text_capacity;
} JsonField;

#define FIELD(type, member, kind) \
    {#member, kind, offsetof(type, member), NO_FLAG, 0U}
#define NAMED(type, name, member, kind) \
    {name, kind, offsetof(type, member), NO_FLAG, 0U}
#define OPTIONAL(type, name, member, kind, flag) \
    {name, kind, offsetof(type, member), offsetof(type, flag), 0U}

static void sink_field_value(JsonSink *sink, const void *object,
                             const JsonField *field)
{
    const char *base = (const char *)object + field->offset;
    switch (field->type)
    {
    case JF_INT:
        sink_printf(sink, "%d", *(const int *)(const void *)base);
        break;
    case JF_DOUBLE:
        sink_double(sink, *(const double *)(const void *)base);
        break;
    case JF_BOOL:
        sink_text(sink, *(const bool *)(const void *)base ? "true" : "false");
        break;
    case JF_U16:
        sink_printf(sink, "%u",
                    (unsigned int)*(const uint16_t *)(const void *)base);
        break;
    case JF_U32:
        sink_printf(sink, "%lu",
                    (unsigned long)*(const uint32_t *)(const void *)base);
        break;
    case JF_U64:
        sink_printf(sink, "%llu",
                    (unsigned long long)*(const uint64_t *)(const void *)base);
        break;
    case JF_TEXT:
        sink_string(sink, base);
        break;
    case JF_CSTR:
        sink_string(sink, *(const char *const *)(const void *)base);
        break;
    }
}

static bool field_present(const void *object, const JsonField *field)
{
    if (field->present_offset != NO_FLAG &&
        !*(const bool *)(const void *)((const char *)object +
                                       field->present_offset))
        return false;
    if (field->type == JF_TEXT &&
        ((const char *)object + field->offset)[0] == '\0')
        return false;
    return true;
}

/* Writes "k":v pairs (no braces).  *first tracks comma placement. */
static void sink_fields(JsonSink *sink, const void *object,
                        const JsonField *fields, size_t count, bool pretty,
                        bool *first)
{
    size_t index;
    for (index = 0U; index < count; ++index)
    {
        if (!field_present(object, &fields[index]))
            continue;
        if (!*first)
            sink_text(sink, pretty ? ",\n" : ",");
        *first = false;
        if (pretty)
            sink_text(sink, "  ");
        sink_string(sink, fields[index].name);
        sink_text(sink, pretty ? ": " : ":");
        sink_field_value(sink, object, &fields[index]);
    }
}

static size_t compact_object(const void *object, const JsonField *fields,
                             size_t count, char *buffer, size_t capacity)
{
    JsonSink sink = buffer_sink(buffer, capacity);
    bool first = true;
    if (object == NULL)
    {
        if (buffer != NULL && capacity != 0U)
            buffer[0] = '\0';
        return 0U;
    }
    sink_text(&sink, "{");
    sink_fields(&sink, object, fields, count, false, &first);
    sink_text(&sink, "}");
    return sink_finish(&sink);
}

/* =====================================================================
 * Minimal strict JSON reader (objects with scalar / nested values).
 * ===================================================================== */

typedef struct
{
    const char *text;
    size_t length;
} JsonSpan;

typedef struct
{
    const char *cursor;
    const char *end;
} JsonCursor;

static void jr_space(JsonCursor *c)
{
    while (c->cursor < c->end &&
           (*c->cursor == ' ' || *c->cursor == '\t' || *c->cursor == '\n' ||
            *c->cursor == '\r'))
        ++c->cursor;
}

static bool jr_string(JsonCursor *c)
{
    if (c->cursor >= c->end || *c->cursor != '"')
        return false;
    ++c->cursor;
    while (c->cursor < c->end)
    {
        unsigned char character = (unsigned char)*c->cursor++;
        if (character == '"')
            return true;
        if (character < 0x20)
            return false;
        if (character == '\\')
        {
            if (c->cursor >= c->end)
                return false;
            character = (unsigned char)*c->cursor++;
            if (character == 'u')
            {
                int digit;
                for (digit = 0; digit < 4; ++digit)
                {
                    if (c->cursor >= c->end ||
                        !isxdigit((unsigned char)*c->cursor))
                        return false;
                    ++c->cursor;
                }
            }
            else if (strchr("\"\\/bfnrt", (int)character) == NULL ||
                     character == '\0')
                return false;
        }
    }
    return false;
}

static bool jr_number(JsonCursor *c)
{
    const char *start = c->cursor;
    if (c->cursor < c->end && *c->cursor == '-')
        ++c->cursor;
    if (c->cursor >= c->end)
        return false;
    if (*c->cursor == '0')
        ++c->cursor;
    else if (*c->cursor >= '1' && *c->cursor <= '9')
        while (c->cursor < c->end && isdigit((unsigned char)*c->cursor))
            ++c->cursor;
    else
        return false;
    if (c->cursor < c->end && *c->cursor == '.')
    {
        ++c->cursor;
        if (c->cursor >= c->end || !isdigit((unsigned char)*c->cursor))
            return false;
        while (c->cursor < c->end && isdigit((unsigned char)*c->cursor))
            ++c->cursor;
    }
    if (c->cursor < c->end && (*c->cursor == 'e' || *c->cursor == 'E'))
    {
        ++c->cursor;
        if (c->cursor < c->end && (*c->cursor == '+' || *c->cursor == '-'))
            ++c->cursor;
        if (c->cursor >= c->end || !isdigit((unsigned char)*c->cursor))
            return false;
        while (c->cursor < c->end && isdigit((unsigned char)*c->cursor))
            ++c->cursor;
    }
    return c->cursor > start;
}

static bool jr_literal(JsonCursor *c, const char *word)
{
    size_t length = strlen(word);
    if ((size_t)(c->end - c->cursor) < length ||
        memcmp(c->cursor, word, length) != 0)
        return false;
    c->cursor += length;
    return true;
}

static bool jr_value(JsonCursor *c, int depth)
{
    jr_space(c);
    if (c->cursor >= c->end || depth > 32)
        return false;
    if (*c->cursor == '{' || *c->cursor == '[')
    {
        char close = *c->cursor == '{' ? '}' : ']';
        bool object = close == '}';
        ++c->cursor;
        jr_space(c);
        if (c->cursor < c->end && *c->cursor == close)
        {
            ++c->cursor;
            return true;
        }
        for (;;)
        {
            if (object)
            {
                jr_space(c);
                if (!jr_string(c))
                    return false;
                jr_space(c);
                if (c->cursor >= c->end || *c->cursor++ != ':')
                    return false;
            }
            if (!jr_value(c, depth + 1))
                return false;
            jr_space(c);
            if (c->cursor >= c->end)
                return false;
            if (*c->cursor == close)
            {
                ++c->cursor;
                return true;
            }
            if (*c->cursor++ != ',')
                return false;
        }
    }
    if (*c->cursor == '"')
        return jr_string(c);
    if (*c->cursor == 't')
        return jr_literal(c, "true");
    if (*c->cursor == 'f')
        return jr_literal(c, "false");
    if (*c->cursor == 'n')
        return jr_literal(c, "null");
    return jr_number(c);
}

/* Whole text must be exactly one JSON object. */
static bool jr_document(const char *json, size_t length, JsonSpan *object)
{
    JsonCursor c;
    const char *start;
    if (json == NULL)
        return false;
    c.cursor = json;
    c.end = json + length;
    jr_space(&c);
    start = c.cursor;
    if (c.cursor >= c.end || *c.cursor != '{' || !jr_value(&c, 0))
        return false;
    object->text = start;
    object->length = (size_t)(c.cursor - start);
    jr_space(&c);
    return c.cursor == c.end;
}

/* Compare a raw JSON string token (without quotes, no escapes) to key. */
static bool jr_key_equals(const char *start, const char *end, const char *key)
{
    size_t length = (size_t)(end - start);
    return strlen(key) == length && memcmp(start, key, length) == 0;
}

/* Find a member of an already validated object; last duplicate wins. */
static bool jr_member(JsonSpan object, const char *key, JsonSpan *value)
{
    JsonCursor c = {object.text + 1, object.text + object.length};
    bool found = false;
    jr_space(&c);
    if (c.cursor < c.end && *c.cursor == '}')
        return false;
    while (c.cursor < c.end)
    {
        const char *key_start;
        const char *value_start;
        jr_space(&c);
        key_start = c.cursor + 1;
        if (!jr_string(&c))
            return false;
        {
            const char *key_end = c.cursor - 1;
            jr_space(&c);
            ++c.cursor; /* ':' */
            jr_space(&c);
            value_start = c.cursor;
            if (!jr_value(&c, 1))
                return false;
            if (jr_key_equals(key_start, key_end, key))
            {
                value->text = value_start;
                value->length = (size_t)(c.cursor - value_start);
                found = true;
            }
        }
        jr_space(&c);
        if (c.cursor >= c.end || *c.cursor == '}')
            break;
        ++c.cursor; /* ',' */
    }
    return found;
}

static bool span_is(JsonSpan value, const char *literal)
{
    return value.length == strlen(literal) &&
           memcmp(value.text, literal, value.length) == 0;
}

static bool span_number(JsonSpan value, double *number)
{
    char text[64];
    char *end;
    if (value.length == 0U || value.length >= sizeof(text) ||
        !(value.text[0] == '-' || isdigit((unsigned char)value.text[0])))
        return false;
    memcpy(text, value.text, value.length);
    text[value.length] = '\0';
    errno = 0;
    *number = strtod(text, &end);
    return *end == '\0' && errno != ERANGE;
}

static bool span_unsigned(JsonSpan value, unsigned long long maximum,
                          unsigned long long *number)
{
    char text[32];
    char *end;
    size_t index;
    if (value.length == 0U || value.length >= sizeof(text))
        return false;
    for (index = 0U; index < value.length; ++index)
        if (!isdigit((unsigned char)value.text[index]))
            return false;
    memcpy(text, value.text, value.length);
    text[value.length] = '\0';
    errno = 0;
    *number = strtoull(text, &end, 10);
    return *end == '\0' && errno != ERANGE && *number <= maximum;
}

static unsigned int hex_value(char digit)
{
    if (digit >= '0' && digit <= '9')
        return (unsigned int)(digit - '0');
    if (digit >= 'a' && digit <= 'f')
        return (unsigned int)(digit - 'a' + 10);
    return (unsigned int)(digit - 'A' + 10);
}

/* Decode a JSON string span (with quotes) into output; false if too long. */
static bool span_text(JsonSpan value, char *output, size_t capacity)
{
    size_t used = 0U;
    size_t index;
    if (value.length < 2U || value.text[0] != '"' || capacity == 0U)
        return false;
    for (index = 1U; index + 1U < value.length; ++index)
    {
        char encoded[4];
        size_t count = 1U;
        char character = value.text[index];
        encoded[0] = character;
        if (character == '\\')
        {
            character = value.text[++index];
            switch (character)
            {
            case 'b': encoded[0] = '\b'; break;
            case 'f': encoded[0] = '\f'; break;
            case 'n': encoded[0] = '\n'; break;
            case 'r': encoded[0] = '\r'; break;
            case 't': encoded[0] = '\t'; break;
            case 'u':
            {
                unsigned int code = (hex_value(value.text[index + 1U]) << 12) |
                                    (hex_value(value.text[index + 2U]) << 8) |
                                    (hex_value(value.text[index + 3U]) << 4) |
                                    hex_value(value.text[index + 4U]);
                index += 4U;
                if (code >= 0xd800U && code <= 0xdfffU)
                    code = 0xfffdU; /* surrogates are not expected here */
                if (code < 0x80U)
                    encoded[0] = (char)code;
                else if (code < 0x800U)
                {
                    encoded[0] = (char)(0xc0U | (code >> 6));
                    encoded[1] = (char)(0x80U | (code & 0x3fU));
                    count = 2U;
                }
                else
                {
                    encoded[0] = (char)(0xe0U | (code >> 12));
                    encoded[1] = (char)(0x80U | ((code >> 6) & 0x3fU));
                    encoded[2] = (char)(0x80U | (code & 0x3fU));
                    count = 3U;
                }
                if (code == 0U)
                    return false; /* embedded NUL */
                break;
            }
            default: encoded[0] = character; break;
            }
        }
        if (used + count >= capacity)
            return false;
        memcpy(output + used, encoded, count);
        used += count;
    }
    output[used] = '\0';
    return true;
}

/* Read the table fields present in object into out. */
static bool read_fields(JsonSpan object, void *out, const JsonField *fields,
                        size_t count)
{
    size_t index;
    for (index = 0U; index < count; ++index)
    {
        const JsonField *field = &fields[index];
        char *base = (char *)out + field->offset;
        JsonSpan value;
        double number;
        unsigned long long whole;
        if (field->type == JF_CSTR || !jr_member(object, field->name, &value))
            continue;
        switch (field->type)
        {
        case JF_INT:
            if (!span_number(value, &number) || number != floor(number) ||
                number < (double)INT_MIN || number > (double)INT_MAX)
                return false;
            *(int *)(void *)base = (int)number;
            break;
        case JF_DOUBLE:
            if (span_is(value, "null"))
                number = NAN; /* written for non-finite values */
            else if (!span_number(value, &number))
                return false;
            *(double *)(void *)base = number;
            break;
        case JF_BOOL:
            if (span_is(value, "true"))
                *(bool *)(void *)base = true;
            else if (span_is(value, "false"))
                *(bool *)(void *)base = false;
            else
                return false;
            break;
        case JF_U16:
            if (!span_unsigned(value, UINT16_MAX, &whole))
                return false;
            *(uint16_t *)(void *)base = (uint16_t)whole;
            break;
        case JF_U32:
            if (!span_unsigned(value, UINT32_MAX, &whole))
                return false;
            *(uint32_t *)(void *)base = (uint32_t)whole;
            break;
        case JF_U64:
            if (!span_unsigned(value, UINT64_MAX, &whole))
                return false;
            *(uint64_t *)(void *)base = (uint64_t)whole;
            break;
        case JF_TEXT:
            if (!span_text(value, base, field->text_capacity))
                return false;
            break;
        case JF_CSTR:
            break;
        }
        if (field->present_offset != NO_FLAG)
            *(bool *)(void *)((char *)out + field->present_offset) = true;
    }
    return true;
}

/* =====================================================================
 * Validation helpers
 * ===================================================================== */

static bool invalid(char *error, size_t capacity, const char *field,
                    const char *reason)
{
    if (error != NULL && capacity != 0U)
        (void)snprintf(error, capacity, "%s: %s", field, reason);
    return false;
}

static bool in_range(char *error, size_t capacity, const char *field,
                     double value, double low, double high)
{
    char reason[96];
    if (!isfinite(value))
        return invalid(error, capacity, field, "not finite");
    if (value < low || value > high)
    {
        (void)snprintf(reason, sizeof(reason), "%g outside [%g, %g]", value,
                       low, high);
        return invalid(error, capacity, field, reason);
    }
    return true;
}

static bool int_in_range(char *error, size_t capacity, const char *field,
                         long value, long low, long high)
{
    char reason[96];
    if (value < low || value > high)
    {
        (void)snprintf(reason, sizeof(reason), "%ld outside [%ld, %ld]",
                       value, low, high);
        return invalid(error, capacity, field, reason);
    }
    return true;
}

static bool one_of(const char *value, const char *first, const char *second)
{
    return value != NULL &&
           (strcmp(value, first) == 0 || strcmp(value, second) == 0);
}

static void clear_error(char *error, size_t capacity)
{
    if (error != NULL && capacity != 0U)
        error[0] = '\0';
}

/* =====================================================================
 * TelemetryData
 * ===================================================================== */

static const JsonField telemetry_data_fields[] = {
    FIELD(TelemetryData, telemetry_version, JF_INT),
    FIELD(TelemetryData, lrf_range_m, JF_INT),
    FIELD(TelemetryData, thermal_reticle_x, JF_INT),
    FIELD(TelemetryData, thermal_reticle_y, JF_INT),
    FIELD(TelemetryData, thermal_fov_index, JF_INT),
    FIELD(TelemetryData, thermal_fov_deg, JF_DOUBLE),
    FIELD(TelemetryData, thermal_nuc_cap, JF_BOOL),
    FIELD(TelemetryData, low_light_reticle_x, JF_INT),
    FIELD(TelemetryData, low_light_reticle_y, JF_INT),
    FIELD(TelemetryData, low_light_fov_index, JF_INT),
    FIELD(TelemetryData, low_light_fov_deg, JF_DOUBLE),
    FIELD(TelemetryData, day_reticle_x, JF_INT),
    FIELD(TelemetryData, day_reticle_y, JF_INT),
    FIELD(TelemetryData, day_fov_index, JF_INT),
    FIELD(TelemetryData, day_fov_deg, JF_DOUBLE),
    FIELD(TelemetryData, tracker_enabled, JF_BOOL),
    FIELD(TelemetryData, tracker_x, JF_INT),
    FIELD(TelemetryData, tracker_y, JF_INT),
    FIELD(TelemetryData, tracker_width, JF_INT),
    FIELD(TelemetryData, tracker_height, JF_INT),
    FIELD(TelemetryData, tracker_pan_error, JF_INT),
    FIELD(TelemetryData, tracker_tilt_error, JF_INT),
    FIELD(TelemetryData, pan_deg, JF_DOUBLE),
    FIELD(TelemetryData, tilt_deg, JF_DOUBLE),
    FIELD(TelemetryData, tracker_pan_offset_deg, JF_DOUBLE),
    FIELD(TelemetryData, tracker_tilt_offset_deg, JF_DOUBLE),
    FIELD(TelemetryData, system_temp_c, JF_DOUBLE),
    FIELD(TelemetryData, gps_latitude, JF_DOUBLE),
    FIELD(TelemetryData, gps_lat_dir, JF_CSTR),
    FIELD(TelemetryData, gps_longitude, JF_DOUBLE),
    FIELD(TelemetryData, gps_long_dir, JF_CSTR),
    FIELD(TelemetryData, gps_altitude_m, JF_DOUBLE),
    FIELD(TelemetryData, gps_satellites, JF_INT),
    FIELD(TelemetryData, gps_quality, JF_INT),
    FIELD(TelemetryData, power_low_light_cam, JF_CSTR),
    FIELD(TelemetryData, power_day_cam, JF_CSTR),
    FIELD(TelemetryData, power_thermal_cam, JF_CSTR),
    FIELD(TelemetryData, power_plcb, JF_CSTR),
    FIELD(TelemetryData, power_lrf, JF_CSTR),
    FIELD(TelemetryData, total_power_w, JF_INT),
};

#define COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* Pretty layout identical to the historical FILE* writer. */
static void telemetry_data_write(JsonSink *sink, const TelemetryData *data)
{
    bool first = true;
    sink_text(sink, "{\n");
    sink_fields(sink, data, telemetry_data_fields,
                COUNT_OF(telemetry_data_fields), true, &first);
    sink_text(sink, "\n}\n");
}

bool telemetry_data_as_json(
    const TelemetryData *data,
    FILE *output)
{
    JsonSink sink = {NULL, NULL, 0U, 0U, false};
    if (data == NULL || output == NULL)
        return false;
    sink.file = output;
    telemetry_data_write(&sink, data);
    return !sink.failed && !ferror(output);
}

size_t telemetry_data_to_json(const TelemetryData *data, char *buffer,
                              size_t capacity)
{
    JsonSink sink = buffer_sink(buffer, capacity);
    if (data == NULL)
    {
        if (buffer != NULL && capacity != 0U)
            buffer[0] = '\0';
        return 0U;
    }
    telemetry_data_write(&sink, data);
    return sink.failed ? 0U : sink_finish(&sink);
}

void telemetry_data_init(TelemetryData *data)
{
    if (data == NULL)
        return;
    memset(data, 0, sizeof(*data));
    data->gps_lat_dir = "N";
    data->gps_long_dir = "E";
    data->power_low_light_cam = "OFF";
    data->power_day_cam = "OFF";
    data->power_thermal_cam = "OFF";
    data->power_plcb = "OFF";
    data->power_lrf = "OFF";
}

bool telemetry_data_validate(const TelemetryData *d, char *error,
                             size_t capacity)
{
    clear_error(error, capacity);
    if (d == NULL)
        return invalid(error, capacity, "data", "NULL");
    if (d->telemetry_version < 0)
        return invalid(error, capacity, "telemetry_version", "negative");
    if (!int_in_range(error, capacity, "lrf_range_m", d->lrf_range_m, 0,
                      100000) ||
        !in_range(error, capacity, "thermal_fov_deg", d->thermal_fov_deg,
                  0.0, 180.0) ||
        !in_range(error, capacity, "low_light_fov_deg", d->low_light_fov_deg,
                  0.0, 180.0) ||
        !in_range(error, capacity, "day_fov_deg", d->day_fov_deg, 0.0,
                  180.0) ||
        !int_in_range(error, capacity, "thermal_fov_index",
                      d->thermal_fov_index, 0, 255) ||
        !int_in_range(error, capacity, "low_light_fov_index",
                      d->low_light_fov_index, 0, 255) ||
        !int_in_range(error, capacity, "day_fov_index", d->day_fov_index, 0,
                      255) ||
        !int_in_range(error, capacity, "tracker_width", d->tracker_width, 0,
                      65535) ||
        !int_in_range(error, capacity, "tracker_height", d->tracker_height, 0,
                      65535) ||
        !in_range(error, capacity, "pan_deg", d->pan_deg, -360.0, 360.0) ||
        !in_range(error, capacity, "tilt_deg", d->tilt_deg, -360.0, 360.0) ||
        !in_range(error, capacity, "tracker_pan_offset_deg",
                  d->tracker_pan_offset_deg, -360.0, 360.0) ||
        !in_range(error, capacity, "tracker_tilt_offset_deg",
                  d->tracker_tilt_offset_deg, -360.0, 360.0) ||
        !in_range(error, capacity, "system_temp_c", d->system_temp_c, -100.0,
                  200.0) ||
        !in_range(error, capacity, "gps_latitude", d->gps_latitude, -90.0,
                  90.0) ||
        !in_range(error, capacity, "gps_longitude", d->gps_longitude, -180.0,
                  180.0) ||
        !in_range(error, capacity, "gps_altitude_m", d->gps_altitude_m,
                  -1000.0, 100000.0) ||
        !int_in_range(error, capacity, "gps_satellites", d->gps_satellites, 0,
                      255) ||
        !int_in_range(error, capacity, "gps_quality", d->gps_quality, 0, 9) ||
        !int_in_range(error, capacity, "total_power_w", d->total_power_w, 0,
                      100000))
        return false;
    if (!one_of(d->gps_lat_dir, "N", "S"))
        return invalid(error, capacity, "gps_lat_dir", "must be N or S");
    if (!one_of(d->gps_long_dir, "E", "W"))
        return invalid(error, capacity, "gps_long_dir", "must be E or W");
    if (!one_of(d->power_low_light_cam, "ON", "OFF"))
        return invalid(error, capacity, "power_low_light_cam",
                       "must be ON or OFF");
    if (!one_of(d->power_day_cam, "ON", "OFF"))
        return invalid(error, capacity, "power_day_cam", "must be ON or OFF");
    if (!one_of(d->power_thermal_cam, "ON", "OFF"))
        return invalid(error, capacity, "power_thermal_cam",
                       "must be ON or OFF");
    if (!one_of(d->power_plcb, "ON", "OFF"))
        return invalid(error, capacity, "power_plcb", "must be ON or OFF");
    if (!one_of(d->power_lrf, "ON", "OFF"))
        return invalid(error, capacity, "power_lrf", "must be ON or OFF");
    return true;
}

/* Map a decoded literal onto a static string; NULL when not allowed. */
static const char *literal_choice(JsonSpan value, const char *first,
                                  const char *second)
{
    char text[8];
    if (!span_text(value, text, sizeof(text)))
        return NULL;
    if (strcmp(text, first) == 0)
        return first;
    if (strcmp(text, second) == 0)
        return second;
    return NULL;
}

bool telemetry_data_from_json(const char *json, size_t length,
                              TelemetryData *data)
{
    static const struct
    {
        const char *name;
        size_t offset;
        const char *first;
        const char *second;
    } choices[] = {
        {"gps_lat_dir", offsetof(TelemetryData, gps_lat_dir), "N", "S"},
        {"gps_long_dir", offsetof(TelemetryData, gps_long_dir), "E", "W"},
        {"power_low_light_cam", offsetof(TelemetryData, power_low_light_cam), "ON", "OFF"},
        {"power_day_cam", offsetof(TelemetryData, power_day_cam), "ON", "OFF"},
        {"power_thermal_cam", offsetof(TelemetryData, power_thermal_cam), "ON", "OFF"},
        {"power_plcb", offsetof(TelemetryData, power_plcb), "ON", "OFF"},
        {"power_lrf", offsetof(TelemetryData, power_lrf), "ON", "OFF"},
    };
    TelemetryData parsed;
    JsonSpan object;
    size_t index;
    if (data == NULL || !jr_document(json, length, &object))
        return false;
    telemetry_data_init(&parsed);
    if (!read_fields(object, &parsed, telemetry_data_fields,
                     COUNT_OF(telemetry_data_fields)))
        return false;
    for (index = 0U; index < COUNT_OF(choices); ++index)
    {
        JsonSpan value;
        const char *chosen;
        if (!jr_member(object, choices[index].name, &value))
            continue;
        chosen = literal_choice(value, choices[index].first,
                                choices[index].second);
        if (chosen == NULL)
            return false;
        *(const char **)(void *)((char *)&parsed + choices[index].offset) =
            chosen;
    }
    *data = parsed;
    return true;
}

/* =====================================================================
 * Transport header
 * ===================================================================== */

static const JsonField transport_header_fields[] = {
    FIELD(TelemetryTransportHeader, magic, JF_U32),
    FIELD(TelemetryTransportHeader, version, JF_U16),
    FIELD(TelemetryTransportHeader, topic_id, JF_U16),
    FIELD(TelemetryTransportHeader, seq, JF_U32),
    FIELD(TelemetryTransportHeader, timestamp_ms, JF_U64),
    FIELD(TelemetryTransportHeader, payload_len, JF_U32),
};

void telemetry_transport_header_init(TelemetryTransportHeader *header)
{
    if (header == NULL)
        return;
    memset(header, 0, sizeof(*header));
    header->magic = TELEMETRY_TRANSPORT_MAGIC;
    header->version = TELEMETRY_TRANSPORT_VERSION;
}

bool telemetry_transport_header_validate(
    const TelemetryTransportHeader *header, char *error, size_t capacity)
{
    clear_error(error, capacity);
    if (header == NULL)
        return invalid(error, capacity, "header", "NULL");
    if (header->magic != TELEMETRY_TRANSPORT_MAGIC)
        return invalid(error, capacity, "magic", "not LCU1");
    if (header->version != TELEMETRY_TRANSPORT_VERSION)
        return invalid(error, capacity, "version", "unsupported");
    if (header->payload_len >
        TELEMETRY_TRANSPORT_MAX_DATAGRAM - TELEMETRY_TRANSPORT_HEADER_LEN)
        return invalid(error, capacity, "payload_len",
                       "exceeds datagram limit");
    return true;
}

static uint64_t read_be(const unsigned char *bytes, size_t count)
{
    uint64_t value = 0U;
    size_t index;
    for (index = 0U; index < count; ++index)
        value = (value << 8) | bytes[index];
    return value;
}

static void write_be(unsigned char *bytes, uint64_t value, size_t count)
{
    size_t index;
    for (index = count; index > 0U; --index)
    {
        bytes[index - 1U] = (unsigned char)(value & 0xffU);
        value >>= 8;
    }
}

bool telemetry_transport_header_decode(const void *bytes, size_t length,
                                       TelemetryTransportHeader *header)
{
    const unsigned char *data = (const unsigned char *)bytes;
    if (bytes == NULL || header == NULL ||
        length < TELEMETRY_TRANSPORT_HEADER_LEN)
        return false;
    header->magic = (uint32_t)read_be(data, 4U);
    header->version = (uint16_t)read_be(data + 4, 2U);
    header->topic_id = (uint16_t)read_be(data + 6, 2U);
    header->seq = (uint32_t)read_be(data + 8, 4U);
    header->timestamp_ms = read_be(data + 12, 8U);
    header->payload_len = (uint32_t)read_be(data + 20, 4U);
    return true;
}

bool telemetry_transport_header_encode(
    const TelemetryTransportHeader *header, void *bytes, size_t capacity)
{
    unsigned char *data = (unsigned char *)bytes;
    if (bytes == NULL || header == NULL ||
        capacity < TELEMETRY_TRANSPORT_HEADER_LEN)
        return false;
    write_be(data, header->magic, 4U);
    write_be(data + 4, header->version, 2U);
    write_be(data + 6, header->topic_id, 2U);
    write_be(data + 8, header->seq, 4U);
    write_be(data + 12, header->timestamp_ms, 8U);
    write_be(data + 20, header->payload_len, 4U);
    return true;
}

size_t telemetry_transport_header_to_json(
    const TelemetryTransportHeader *header, char *buffer, size_t capacity)
{
    return compact_object(header, transport_header_fields,
                          COUNT_OF(transport_header_fields), buffer, capacity);
}

/* =====================================================================
 * Drive axis state
 * ===================================================================== */

static const JsonField drive_axis_state_fields[] = {
    FIELD(TelemetryDriveAxisState, has_motion_params, JF_BOOL),
    FIELD(TelemetryDriveAxisState, velocity, JF_DOUBLE),
    FIELD(TelemetryDriveAxisState, accel, JF_DOUBLE),
    FIELD(TelemetryDriveAxisState, decel, JF_DOUBLE),
    FIELD(TelemetryDriveAxisState, target_deg, JF_DOUBLE),
    FIELD(TelemetryDriveAxisState, target_pos, JF_DOUBLE),
    FIELD(TelemetryDriveAxisState, last_update_ms, JF_U32),
};

void telemetry_drive_axis_state_init(TelemetryDriveAxisState *state)
{
    if (state != NULL)
        memset(state, 0, sizeof(*state));
}

bool telemetry_drive_axis_state_validate(const TelemetryDriveAxisState *s,
                                         char *error, size_t capacity)
{
    clear_error(error, capacity);
    if (s == NULL)
        return invalid(error, capacity, "state", "NULL");
    return in_range(error, capacity, "velocity", s->velocity, -1e6, 1e6) &&
           in_range(error, capacity, "accel", s->accel, -1e7, 1e7) &&
           in_range(error, capacity, "decel", s->decel, -1e7, 1e7) &&
           in_range(error, capacity, "target_deg", s->target_deg, -3600.0,
                    3600.0) &&
           in_range(error, capacity, "target_pos", s->target_pos, -1e9, 1e9);
}

size_t telemetry_drive_axis_state_to_json(const TelemetryDriveAxisState *s,
                                          char *buffer, size_t capacity)
{
    return compact_object(s, drive_axis_state_fields,
                          COUNT_OF(drive_axis_state_fields), buffer, capacity);
}

bool telemetry_drive_axis_state_from_json(const char *json, size_t length,
                                          TelemetryDriveAxisState *state)
{
    TelemetryDriveAxisState parsed;
    JsonSpan object;
    if (state == NULL || !jr_document(json, length, &object))
        return false;
    telemetry_drive_axis_state_init(&parsed);
    if (!read_fields(object, &parsed, drive_axis_state_fields,
                     COUNT_OF(drive_axis_state_fields)))
        return false;
    *state = parsed;
    return true;
}

/* =====================================================================
 * Drive fault status / periodic
 * ===================================================================== */

static const JsonField fault_bit_fields[] = {
    FIELD(TelemetryDriveFaultStatus, short_circuit, JF_BOOL),
    FIELD(TelemetryDriveFaultStatus, system_ok, JF_BOOL),
    FIELD(TelemetryDriveFaultStatus, rated_current, JF_BOOL),
    FIELD(TelemetryDriveFaultStatus, over_temp, JF_BOOL),
    FIELD(TelemetryDriveFaultStatus, over_volt, JF_BOOL),
    FIELD(TelemetryDriveFaultStatus, under_volt, JF_BOOL),
    FIELD(TelemetryDriveFaultStatus, motion_error, JF_BOOL),
    FIELD(TelemetryDriveFaultStatus, drive_disable, JF_BOOL),
    FIELD(TelemetryDriveFaultStatus, eeprom_error, JF_BOOL),
    FIELD(TelemetryDriveFaultStatus, commutation_err, JF_BOOL),
    FIELD(TelemetryDriveFaultStatus, lock_rotor, JF_BOOL),
    FIELD(TelemetryDriveFaultStatus, emergency_err, JF_BOOL),
    FIELD(TelemetryDriveFaultStatus, command_error, JF_BOOL),
    FIELD(TelemetryDriveFaultStatus, motion_complete, JF_BOOL),
};

static const JsonField fault_status_fields[] = {
    NAMED(TelemetryDriveFaultStatus, "raw_code", raw_code, JF_U16),
};

static const JsonField drive_periodic_fields[] = {
    FIELD(TelemetryDrivePeriodic, axis, JF_INT),
    FIELD(TelemetryDrivePeriodic, drive_connected, JF_BOOL),
    FIELD(TelemetryDrivePeriodic, motor_current, JF_DOUBLE),
    FIELD(TelemetryDrivePeriodic, dc_bus, JF_DOUBLE),
    NAMED(TelemetryDrivePeriodic, "fault_raw", fault.raw_code, JF_U16),
};

void telemetry_drive_fault_status_init(TelemetryDriveFaultStatus *fault)
{
    if (fault != NULL)
        memset(fault, 0, sizeof(*fault));
}

size_t telemetry_drive_fault_status_to_json(
    const TelemetryDriveFaultStatus *fault, char *buffer, size_t capacity)
{
    JsonSink sink = buffer_sink(buffer, capacity);
    bool first = true;
    if (fault == NULL)
        return compact_object(NULL, NULL, 0U, buffer, capacity);
    sink_text(&sink, "{");
    sink_fields(&sink, fault, fault_status_fields,
                COUNT_OF(fault_status_fields), false, &first);
    sink_fields(&sink, fault, fault_bit_fields, COUNT_OF(fault_bit_fields),
                false, &first);
    sink_text(&sink, "}");
    return sink_finish(&sink);
}

void telemetry_drive_periodic_init(TelemetryDrivePeriodic *periodic)
{
    if (periodic != NULL)
        memset(periodic, 0, sizeof(*periodic));
}

bool telemetry_drive_periodic_validate(const TelemetryDrivePeriodic *p,
                                       char *error, size_t capacity)
{
    clear_error(error, capacity);
    if (p == NULL)
        return invalid(error, capacity, "periodic", "NULL");
    return int_in_range(error, capacity, "axis", p->axis, 0, 15) &&
           in_range(error, capacity, "motor_current", p->motor_current,
                    -1000.0, 1000.0) &&
           in_range(error, capacity, "dc_bus", p->dc_bus, 0.0, 2000.0);
}

size_t telemetry_drive_periodic_to_json(const TelemetryDrivePeriodic *p,
                                        char *buffer, size_t capacity)
{
    JsonSink sink = buffer_sink(buffer, capacity);
    bool first = true;
    bool bits_first = true;
    if (p == NULL)
        return compact_object(NULL, NULL, 0U, buffer, capacity);
    sink_text(&sink, "{");
    sink_fields(&sink, p, drive_periodic_fields,
                COUNT_OF(drive_periodic_fields), false, &first);
    sink_text(&sink, ",\"fault_bits\":{");
    sink_fields(&sink, &p->fault, fault_bit_fields,
                COUNT_OF(fault_bit_fields), false, &bits_first);
    sink_text(&sink, "}}");
    return sink_finish(&sink);
}

bool telemetry_drive_periodic_from_json(const char *json, size_t length,
                                        TelemetryDrivePeriodic *periodic)
{
    TelemetryDrivePeriodic parsed;
    JsonSpan object;
    JsonSpan bits;
    if (periodic == NULL || !jr_document(json, length, &object))
        return false;
    telemetry_drive_periodic_init(&parsed);
    if (!read_fields(object, &parsed, drive_periodic_fields,
                     COUNT_OF(drive_periodic_fields)))
        return false;
    if (jr_member(object, "fault_bits", &bits))
    {
        if (bits.text[0] != '{' ||
            !read_fields(bits, &parsed.fault, fault_bit_fields,
                         COUNT_OF(fault_bit_fields)))
            return false;
    }
    *periodic = parsed;
    return true;
}

/* =====================================================================
 * Drive continuous / once
 * ===================================================================== */

static const JsonField drive_continuous_fields[] = {
    FIELD(TelemetryDriveContinuous, axis, JF_INT),
    FIELD(TelemetryDriveContinuous, actual_pos_mm, JF_DOUBLE),
    OPTIONAL(TelemetryDriveContinuous, "angle_feedback", angle_feedback,
             JF_DOUBLE, has_angle_feedback),
    {"angle_feedback_register", JF_TEXT,
     offsetof(TelemetryDriveContinuous, angle_feedback_register), NO_FLAG,
     sizeof(((TelemetryDriveContinuous *)0)->angle_feedback_register)},
    OPTIONAL(TelemetryDriveContinuous, "pos_mm", pos_mm, JF_DOUBLE,
             has_pos_mm),
    FIELD(TelemetryDriveContinuous, rpm, JF_DOUBLE),
    FIELD(TelemetryDriveContinuous, io_status, JF_U16),
};

void telemetry_drive_continuous_init(TelemetryDriveContinuous *continuous)
{
    if (continuous != NULL)
        memset(continuous, 0, sizeof(*continuous));
}

bool telemetry_drive_continuous_validate(const TelemetryDriveContinuous *c,
                                         char *error, size_t capacity)
{
    clear_error(error, capacity);
    if (c == NULL)
        return invalid(error, capacity, "continuous", "NULL");
    if (!int_in_range(error, capacity, "axis", c->axis, 0, 15) ||
        !in_range(error, capacity, "actual_pos_mm", c->actual_pos_mm, -1e9,
                  1e9) ||
        !in_range(error, capacity, "rpm", c->rpm, -100000.0, 100000.0))
        return false;
    if (c->has_angle_feedback &&
        !in_range(error, capacity, "angle_feedback", c->angle_feedback,
                  -360000.0, 360000.0))
        return false;
    if (c->has_pos_mm &&
        !in_range(error, capacity, "pos_mm", c->pos_mm, -1e9, 1e9))
        return false;
    if (memchr(c->angle_feedback_register, '\0',
               sizeof(c->angle_feedback_register)) == NULL)
        return invalid(error, capacity, "angle_feedback_register",
                       "not NUL-terminated");
    return true;
}

size_t telemetry_drive_continuous_to_json(const TelemetryDriveContinuous *c,
                                          char *buffer, size_t capacity)
{
    return compact_object(c, drive_continuous_fields,
                          COUNT_OF(drive_continuous_fields), buffer, capacity);
}

bool telemetry_drive_continuous_from_json(const char *json, size_t length,
                                          TelemetryDriveContinuous *continuous)
{
    TelemetryDriveContinuous parsed;
    JsonSpan object;
    if (continuous == NULL || !jr_document(json, length, &object))
        return false;
    telemetry_drive_continuous_init(&parsed);
    if (!read_fields(object, &parsed, drive_continuous_fields,
                     COUNT_OF(drive_continuous_fields)))
        return false;
    *continuous = parsed;
    return true;
}

bool telemetry_drive_continuous_angle_deg(const TelemetryDriveContinuous *c,
                                          double *degrees)
{
    if (c == NULL || degrees == NULL)
        return false;
    if (c->has_angle_feedback && isfinite(c->angle_feedback))
    {
        *degrees = c->angle_feedback / 100.0;
        return true;
    }
    if (c->has_pos_mm && isfinite(c->pos_mm))
    {
        *degrees = c->pos_mm;
        return true;
    }
    return false;
}

/* Written after a fixed "type":"once" member. */
static const JsonField drive_once_fields[] = {
    FIELD(TelemetryDriveOnce, axis, JF_INT),
    FIELD(TelemetryDriveOnce, version, JF_U16),
    FIELD(TelemetryDriveOnce, revision, JF_U16),
    FIELD(TelemetryDriveOnce, release, JF_U16),
};

void telemetry_drive_once_init(TelemetryDriveOnce *once)
{
    if (once != NULL)
        memset(once, 0, sizeof(*once));
}

bool telemetry_drive_once_validate(const TelemetryDriveOnce *once,
                                   char *error, size_t capacity)
{
    clear_error(error, capacity);
    if (once == NULL)
        return invalid(error, capacity, "once", "NULL");
    return int_in_range(error, capacity, "axis", once->axis, 0, 15);
}

size_t telemetry_drive_once_to_json(const TelemetryDriveOnce *once,
                                    char *buffer, size_t capacity)
{
    JsonSink sink = buffer_sink(buffer, capacity);
    bool first = false;
    if (once == NULL)
        return compact_object(NULL, NULL, 0U, buffer, capacity);
    sink_text(&sink, "{\"type\":\"once\"");
    sink_fields(&sink, once, drive_once_fields, COUNT_OF(drive_once_fields),
                false, &first);
    sink_text(&sink, "}");
    return sink_finish(&sink);
}

/* =====================================================================
 * Digital I/O
 * ===================================================================== */

static const JsonField dio_fields[] = {
    FIELD(TelemetryDioStatus, dio_connected, JF_BOOL),
    FIELD(TelemetryDioStatus, di_bits, JF_U16),
    FIELD(TelemetryDioStatus, do_bits, JF_U16),
};

void telemetry_dio_status_init(TelemetryDioStatus *status)
{
    if (status != NULL)
        memset(status, 0, sizeof(*status));
}

size_t telemetry_dio_status_to_json(const TelemetryDioStatus *status,
                                    char *buffer, size_t capacity)
{
    return compact_object(status, dio_fields, COUNT_OF(dio_fields), buffer,
                          capacity);
}

bool telemetry_dio_status_from_json(const char *json, size_t length,
                                    TelemetryDioStatus *status)
{
    TelemetryDioStatus parsed;
    JsonSpan object;
    if (status == NULL || !jr_document(json, length, &object))
        return false;
    telemetry_dio_status_init(&parsed);
    if (!read_fields(object, &parsed, dio_fields, COUNT_OF(dio_fields)))
        return false;
    *status = parsed;
    return true;
}

/* =====================================================================
 * IMU attitude / GPS fix
 * ===================================================================== */

static const JsonField imu_attitude_fields[] = {
    FIELD(TelemetryImuAttitude, valid, JF_BOOL),
    NAMED(TelemetryImuAttitude, "roll", roll_deg, JF_DOUBLE),
    NAMED(TelemetryImuAttitude, "pitch", pitch_deg, JF_DOUBLE),
    NAMED(TelemetryImuAttitude, "heading", heading_deg, JF_DOUBLE),
};

void telemetry_imu_attitude_init(TelemetryImuAttitude *attitude)
{
    if (attitude != NULL)
        memset(attitude, 0, sizeof(*attitude));
}

bool telemetry_imu_attitude_validate(const TelemetryImuAttitude *a,
                                     char *error, size_t capacity)
{
    clear_error(error, capacity);
    if (a == NULL)
        return invalid(error, capacity, "attitude", "NULL");
    if (!a->valid)
        return true; /* nothing to check without a fix */
    return in_range(error, capacity, "roll", a->roll_deg, -180.0, 180.0) &&
           in_range(error, capacity, "pitch", a->pitch_deg, -90.0, 90.0) &&
           in_range(error, capacity, "heading", a->heading_deg, 0.0, 360.0);
}

size_t telemetry_imu_attitude_to_json(const TelemetryImuAttitude *a,
                                      char *buffer, size_t capacity)
{
    return compact_object(a, imu_attitude_fields,
                          COUNT_OF(imu_attitude_fields), buffer, capacity);
}

bool telemetry_imu_attitude_from_json(const char *json, size_t length,
                                      TelemetryImuAttitude *attitude)
{
    TelemetryImuAttitude parsed;
    JsonSpan object;
    JsonSpan value;
    if (attitude == NULL || !jr_document(json, length, &object))
        return false;
    telemetry_imu_attitude_init(&parsed);
    if (!read_fields(object, &parsed, imu_attitude_fields,
                     COUNT_OF(imu_attitude_fields)))
        return false;
    /* Python merged payloads carry no "valid": derive it. */
    if (!jr_member(object, "valid", &value))
        parsed.valid = jr_member(object, "roll", &value) &&
                       jr_member(object, "pitch", &value) &&
                       jr_member(object, "heading", &value);
    *attitude = parsed;
    return true;
}

static const JsonField gps_fix_fields[] = {
    FIELD(TelemetryGpsFix, valid, JF_BOOL),
    NAMED(TelemetryGpsFix, "lat", lat_deg, JF_DOUBLE),
    NAMED(TelemetryGpsFix, "lon", lon_deg, JF_DOUBLE),
    OPTIONAL(TelemetryGpsFix, "alt_m", alt_m, JF_DOUBLE, has_alt),
    OPTIONAL(TelemetryGpsFix, "cog", cog_deg, JF_DOUBLE, has_cog),
    OPTIONAL(TelemetryGpsFix, "sog", sog_kn, JF_DOUBLE, has_sog),
};

void telemetry_gps_fix_init(TelemetryGpsFix *fix)
{
    if (fix != NULL)
        memset(fix, 0, sizeof(*fix));
}

bool telemetry_gps_fix_validate(const TelemetryGpsFix *f, char *error,
                                size_t capacity)
{
    clear_error(error, capacity);
    if (f == NULL)
        return invalid(error, capacity, "fix", "NULL");
    if (!f->valid)
        return true;
    if (!in_range(error, capacity, "lat", f->lat_deg, -90.0, 90.0) ||
        !in_range(error, capacity, "lon", f->lon_deg, -180.0, 180.0))
        return false;
    if (f->has_alt &&
        !in_range(error, capacity, "alt_m", f->alt_m, -1000.0, 100000.0))
        return false;
    if (f->has_cog &&
        !in_range(error, capacity, "cog", f->cog_deg, 0.0, 360.0))
        return false;
    if (f->has_sog &&
        !in_range(error, capacity, "sog", f->sog_kn, 0.0, 2000.0))
        return false;
    return true;
}

size_t telemetry_gps_fix_to_json(const TelemetryGpsFix *f, char *buffer,
                                 size_t capacity)
{
    return compact_object(f, gps_fix_fields, COUNT_OF(gps_fix_fields), buffer,
                          capacity);
}

bool telemetry_gps_fix_from_json(const char *json, size_t length,
                                 TelemetryGpsFix *fix)
{
    TelemetryGpsFix parsed;
    JsonSpan object;
    JsonSpan value;
    if (fix == NULL || !jr_document(json, length, &object))
        return false;
    telemetry_gps_fix_init(&parsed);
    if (!read_fields(object, &parsed, gps_fix_fields,
                     COUNT_OF(gps_fix_fields)))
        return false;
    if (!jr_member(object, "valid", &value))
        parsed.valid = jr_member(object, "lat", &value) &&
                       jr_member(object, "lon", &value);
    *fix = parsed;
    return true;
}

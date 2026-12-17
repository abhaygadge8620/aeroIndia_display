#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "multicast_telemetry.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <net/if.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define MT_INVALID_SOCKET (-1)
#define mt_close_socket close

#define MT_TRANSPORT_MAGIC UINT32_C(0x4c435531)
#define MT_TRANSPORT_HEADER_LEN 24U
#define MT_UMC_MAGIC UINT32_C(0x554d4331)
#define MT_UMC_HEADER_LEN 26U
#define MT_DEFAULT_CAMERA_GROUP "239.255.2.4"
#define MT_DEFAULT_CAMERA_PORT 50104
#define MT_DEFAULT_DRIVE_GROUP "239.255.0.1"
#define MT_DEFAULT_DRIVE_PORT 50100
#define MT_DEFAULT_IMU_GROUP "239.255.0.2"
#define MT_DEFAULT_IMU_PORT 50000
#define MT_DEFAULT_WCS_GROUP "239.255.2.7"
#define MT_DEFAULT_WCS_PORT 50107
#define MT_DEFAULT_WCS_STALENESS_MS 2000
#define MT_DEFAULT_CCE_GROUP "239.255.0.8"
#define MT_DEFAULT_CCE_PORT 50108
#define MT_DEFAULT_CCE_STALENESS_MS 2000
#define MT_CONTINUOUS_SCHEMA_V2 2
#define MT_CONTINUOUS_SCHEMA_V3 3
#define MT_CONTINUOUS_COMPLETED_CACHE_LIMIT 4U
#define MT_RECEIVE_BUFFER_SIZE 65535U
#define MT_MAX_JSON_DEPTH 512U
#define MT_PUBLISH_SOURCE "main_display_tracker_tx"

static MtJson *mt_json_new(MtJsonType type)
{
    MtJson *v = (MtJson *)calloc(1U, sizeof(*v));
    if (v != NULL) v->type = type;
    return v;
}

void mt_json_free(MtJson *v)
{
    size_t i;
    if (v == NULL) return;
    if (v->type == MT_JSON_STRING || v->type == MT_JSON_NUMBER) free(v->as.text);
    else if (v->type == MT_JSON_ARRAY) {
        for (i = 0U; i < v->as.array.count; ++i) mt_json_free(v->as.array.items[i]);
        free(v->as.array.items);
    } else if (v->type == MT_JSON_OBJECT) {
        for (i = 0U; i < v->as.object.count; ++i) {
            free(v->as.object.items[i].key);
            mt_json_free(v->as.object.items[i].value);
        }
        free(v->as.object.items);
    }
    free(v);
}

static MtJson *mt_json_string_n(const char *s, size_t n)
{
    MtJson *v = mt_json_new(MT_JSON_STRING);
    if (v == NULL) return NULL;
    v->as.text = (char *)malloc(n + 1U);
    if (v->as.text == NULL) { free(v); return NULL; }
    if (n != 0U) memcpy(v->as.text, s, n);
    v->as.text[n] = '\0';
    return v;
}

static MtJson *mt_json_string(const char *s)
{
    return mt_json_string_n(s == NULL ? "" : s, s == NULL ? 0U : strlen(s));
}

static MtJson *mt_json_number(const char *number)
{
    MtJson *v = mt_json_new(MT_JSON_NUMBER);
    if (v == NULL) return NULL;
    v->as.text = (char *)malloc(strlen(number) + 1U);
    if (v->as.text == NULL) { free(v); return NULL; }
    strcpy(v->as.text, number);
    return v;
}

static MtJson *mt_json_bool(bool b)
{
    MtJson *v = mt_json_new(MT_JSON_BOOL);
    if (v != NULL) v->as.boolean = b;
    return v;
}

static MtJson *mt_json_object(void) { return mt_json_new(MT_JSON_OBJECT); }
static MtJson *mt_json_array(void) { return mt_json_new(MT_JSON_ARRAY); }

static MtJson *mt_json_clone(const MtJson *v)
{
    MtJson *copy;
    size_t i;
    if (v == NULL) return NULL;
    if (v->type == MT_JSON_STRING) return mt_json_string(v->as.text);
    if (v->type == MT_JSON_NUMBER) return mt_json_number(v->as.text);
    if (v->type == MT_JSON_BOOL) return mt_json_bool(v->as.boolean);
    if (v->type == MT_JSON_NULL) return mt_json_new(MT_JSON_NULL);
    copy = mt_json_new(v->type);
    if (copy == NULL) return NULL;
    if (v->type == MT_JSON_ARRAY) {
        for (i = 0U; i < v->as.array.count; ++i) {
            MtJson *item = mt_json_clone(v->as.array.items[i]);
            if (item == NULL) { mt_json_free(copy); return NULL; }
            if (copy->as.array.count == copy->as.array.capacity) {
                size_t cap = copy->as.array.capacity == 0U ? 4U : copy->as.array.capacity * 2U;
                MtJson **p = (MtJson **)realloc(copy->as.array.items, cap * sizeof(*p));
                if (p == NULL) { mt_json_free(item); mt_json_free(copy); return NULL; }
                copy->as.array.items = p; copy->as.array.capacity = cap;
            }
            copy->as.array.items[copy->as.array.count++] = item;
        }
    } else {
        for (i = 0U; i < v->as.object.count; ++i) {
            MtJson *item = mt_json_clone(v->as.object.items[i].value);
            if (item == NULL) { mt_json_free(copy); return NULL; }
            if (copy->as.object.count == copy->as.object.capacity) {
                size_t cap = copy->as.object.capacity == 0U ? 4U : copy->as.object.capacity * 2U;
                MtJsonMember *p = (MtJsonMember *)realloc(copy->as.object.items, cap * sizeof(*p));
                if (p == NULL) { mt_json_free(item); mt_json_free(copy); return NULL; }
                copy->as.object.items = p; copy->as.object.capacity = cap;
            }
            copy->as.object.items[copy->as.object.count].key = (char *)malloc(strlen(v->as.object.items[i].key) + 1U);
            if (copy->as.object.items[copy->as.object.count].key == NULL) {
                mt_json_free(item); mt_json_free(copy); return NULL;
            }
            strcpy(copy->as.object.items[copy->as.object.count].key, v->as.object.items[i].key);
            copy->as.object.items[copy->as.object.count++].value = item;
        }
    }
    return copy;
}

static MtJson *mt_json_get(const MtJson *v, const char *key)
{
    size_t i;
    if (v == NULL || v->type != MT_JSON_OBJECT || key == NULL) return NULL;
    for (i = 0U; i < v->as.object.count; ++i)
        if (strcmp(v->as.object.items[i].key, key) == 0) return v->as.object.items[i].value;
    return NULL;
}

static bool mt_json_set(MtJson *obj, const char *key, MtJson *value)
{
    size_t i;
    MtJsonMember *p;
    if (obj == NULL || obj->type != MT_JSON_OBJECT || key == NULL || value == NULL) return false;
    for (i = 0U; i < obj->as.object.count; ++i) {
        if (strcmp(obj->as.object.items[i].key, key) == 0) {
            mt_json_free(obj->as.object.items[i].value);
            obj->as.object.items[i].value = value;
            return true;
        }
    }
    if (obj->as.object.count == obj->as.object.capacity) {
        size_t cap = obj->as.object.capacity == 0U ? 4U : obj->as.object.capacity * 2U;
        p = (MtJsonMember *)realloc(obj->as.object.items, cap * sizeof(*p));
        if (p == NULL) return false;
        obj->as.object.items = p; obj->as.object.capacity = cap;
    }
    p = &obj->as.object.items[obj->as.object.count];
    p->key = (char *)malloc(strlen(key) + 1U);
    if (p->key == NULL) return false;
    strcpy(p->key, key); p->value = value; ++obj->as.object.count;
    return true;
}

static bool mt_json_array_push(MtJson *array, MtJson *value)
{
    MtJson **p;
    if (array == NULL || array->type != MT_JSON_ARRAY || value == NULL) return false;
    if (array->as.array.count == array->as.array.capacity) {
        size_t cap = array->as.array.capacity == 0U ? 4U : array->as.array.capacity * 2U;
        p = (MtJson **)realloc(array->as.array.items, cap * sizeof(*p));
        if (p == NULL) return false;
        array->as.array.items = p; array->as.array.capacity = cap;
    }
    array->as.array.items[array->as.array.count++] = value;
    return true;
}

static char *mt_trim_copy(const char *s);

static void mt_skip_ws(MtParser *p)
{
    while (p->cursor < p->end && (*p->cursor == ' ' || *p->cursor == '\t' ||
           *p->cursor == '\r' || *p->cursor == '\n')) ++p->cursor;
}

static bool mt_buffer_append(MtBuffer *b, const char *s, size_t n)
{
    size_t needed, cap;
    char *p;
    if (b->failed || n > SIZE_MAX - b->length - 1U) return false;
    needed = b->length + n + 1U;
    if (needed > b->capacity) {
        cap = b->capacity == 0U ? 32U : b->capacity;
        while (cap < needed && cap <= SIZE_MAX / 2U) cap *= 2U;
        if (cap < needed) cap = needed;
        p = (char *)realloc(b->data, cap);
        if (p == NULL) { b->failed = true; return false; }
        b->data = p; b->capacity = cap;
    }
    if (n != 0U) memcpy(b->data + b->length, s, n);
    b->length += n; b->data[b->length] = '\0';
    return true;
}

static bool mt_append_utf8(MtBuffer *b, uint32_t cp)
{
    unsigned char x[4];
    size_t n;
    if (cp <= 0x7fU) { x[0] = (unsigned char)cp; n = 1U; }
    else if (cp <= 0x7ffU) {
        x[0] = (unsigned char)(0xc0U | (cp >> 6)); x[1] = (unsigned char)(0x80U | (cp & 63U)); n = 2U;
    } else if (cp <= 0xffffU && !(cp >= 0xd800U && cp <= 0xdfffU)) {
        x[0] = (unsigned char)(0xe0U | (cp >> 12)); x[1] = (unsigned char)(0x80U | ((cp >> 6) & 63U));
        x[2] = (unsigned char)(0x80U | (cp & 63U)); n = 3U;
    } else if (cp <= 0x10ffffU) {
        x[0] = (unsigned char)(0xf0U | (cp >> 18)); x[1] = (unsigned char)(0x80U | ((cp >> 12) & 63U));
        x[2] = (unsigned char)(0x80U | ((cp >> 6) & 63U)); x[3] = (unsigned char)(0x80U | (cp & 63U)); n = 4U;
    } else return false;
    return mt_buffer_append(b, (const char *)x, n);
}

static bool mt_read_hex4(MtParser *p, uint32_t *out)
{
    unsigned int i;
    uint32_t n = 0U;
    if ((size_t)(p->end - p->cursor) < 4U) return false;
    for (i = 0U; i < 4U; ++i) {
        unsigned char c = p->cursor[i];
        unsigned int d;
        if (c >= '0' && c <= '9') d = (unsigned int)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (unsigned int)(c - 'a') + 10U;
        else if (c >= 'A' && c <= 'F') d = (unsigned int)(c - 'A') + 10U;
        else return false;
        n = (n << 4U) | d;
    }
    p->cursor += 4; *out = n; return true;
}

static MtJson *mt_parse_value(MtParser *p);

static MtJson *mt_parse_string(MtParser *p)
{
    MtBuffer b = {0};
    MtJson *v;
    if (p->cursor >= p->end || *p->cursor++ != '"') return NULL;
    while (p->cursor < p->end) {
        unsigned char c = *p->cursor++;
        if (c == '"') {
            v = mt_json_string_n(b.data == NULL ? "" : b.data, b.length);
            free(b.data); return v;
        }
        if (c < 0x20U) break;
        if (c != '\\') { if (!mt_buffer_append(&b, (const char *)&c, 1U)) break; continue; }
        if (p->cursor >= p->end) break;
        c = *p->cursor++;
        switch (c) {
        case '"': case '\\': case '/': if (!mt_buffer_append(&b, (const char *)&c, 1U)) goto failed; break;
        case 'b': c = '\b'; goto escaped;
        case 'f': c = '\f'; goto escaped;
        case 'n': c = '\n'; goto escaped;
        case 'r': c = '\r'; goto escaped;
        case 't': c = '\t';
escaped:
            if (!mt_buffer_append(&b, (const char *)&c, 1U)) goto failed;
            break;
        case 'u': {
            uint32_t cp;
            if (!mt_read_hex4(p, &cp)) goto failed;
            if (cp >= 0xd800U && cp <= 0xdbffU && (size_t)(p->end - p->cursor) >= 6U &&
                p->cursor[0] == '\\' && p->cursor[1] == 'u') {
                uint32_t low;
                const unsigned char *saved = p->cursor;
                p->cursor += 2U;
                if (mt_read_hex4(p, &low) && low >= 0xdc00U && low <= 0xdfffU)
                    cp = 0x10000U + ((cp - 0xd800U) << 10U) + (low - 0xdc00U);
                else { p->cursor = saved; cp = 0xfffdU; }
            } else if (cp >= 0xd800U && cp <= 0xdfffU) cp = 0xfffdU;
            if (!mt_append_utf8(&b, cp)) goto failed;
            break;
        }
        default: goto failed;
        }
    }
failed:
    free(b.data); return NULL;
}

static MtJson *mt_parse_value(MtParser *p)
{
    MtJson *v = NULL;
    const unsigned char *start;
    if (p->depth++ >= MT_MAX_JSON_DEPTH) { --p->depth; return NULL; }
    mt_skip_ws(p);
    if (p->cursor >= p->end) goto done;
    if (*p->cursor == '"') v = mt_parse_string(p);
    else if (*p->cursor == '{') {
        ++p->cursor; v = mt_json_object();
        if (v == NULL) goto done;
        mt_skip_ws(p);
        if (p->cursor < p->end && *p->cursor == '}') ++p->cursor;
        else for (;;) {
            MtJson *key = mt_parse_string(p), *value;
            if (key == NULL) { mt_json_free(v); v = NULL; goto done; }
            mt_skip_ws(p);
            if (p->cursor >= p->end || *p->cursor++ != ':') { mt_json_free(key); mt_json_free(v); v = NULL; goto done; }
            value = mt_parse_value(p);
            if (value == NULL || !mt_json_set(v, key->as.text, value)) {
                mt_json_free(value); mt_json_free(key); mt_json_free(v); v = NULL; goto done;
            }
            mt_json_free(key); mt_skip_ws(p);
            if (p->cursor < p->end && *p->cursor == '}') { ++p->cursor; break; }
            if (p->cursor >= p->end || *p->cursor++ != ',') { mt_json_free(v); v = NULL; goto done; }
            mt_skip_ws(p);
        }
    } else if (*p->cursor == '[') {
        ++p->cursor; v = mt_json_array();
        if (v == NULL) goto done;
        mt_skip_ws(p);
        if (p->cursor < p->end && *p->cursor == ']') ++p->cursor;
        else for (;;) {
            MtJson *item = mt_parse_value(p);
            if (item == NULL || !mt_json_array_push(v, item)) {
                mt_json_free(item); mt_json_free(v); v = NULL; goto done;
            }
            mt_skip_ws(p);
            if (p->cursor < p->end && *p->cursor == ']') { ++p->cursor; break; }
            if (p->cursor >= p->end || *p->cursor++ != ',') { mt_json_free(v); v = NULL; goto done; }
        }
    } else if ((size_t)(p->end - p->cursor) >= 4U && memcmp(p->cursor, "true", 4U) == 0) {
        p->cursor += 4U; v = mt_json_bool(true);
    } else if ((size_t)(p->end - p->cursor) >= 5U && memcmp(p->cursor, "false", 5U) == 0) {
        p->cursor += 5U; v = mt_json_bool(false);
    } else if ((size_t)(p->end - p->cursor) >= 4U && memcmp(p->cursor, "null", 4U) == 0) {
        p->cursor += 4U; v = mt_json_new(MT_JSON_NULL);
    } else if ((size_t)(p->end - p->cursor) >= 3U &&
               (memcmp(p->cursor, "NaN", 3U) == 0 ||
                ((size_t)(p->end - p->cursor) >= 8U &&
                 memcmp(p->cursor, "Infinity", 8U) == 0))) {
        size_t n = memcmp(p->cursor, "NaN", 3U) == 0 ? 3U : 8U;
        v = mt_json_new(MT_JSON_NUMBER);
        if (v != NULL) {
            v->as.text = (char *)malloc(n + 1U);
            if (v->as.text == NULL) { free(v); v = NULL; }
            else { memcpy(v->as.text, p->cursor, n); v->as.text[n] = '\0'; p->cursor += n; }
        }
    } else if ((size_t)(p->end - p->cursor) >= 9U &&
               *p->cursor == '-' && memcmp(p->cursor + 1U, "Infinity", 8U) == 0) {
        v = mt_json_new(MT_JSON_NUMBER);
        if (v != NULL) {
            v->as.text = (char *)malloc(10U);
            if (v->as.text == NULL) { free(v); v = NULL; }
            else { memcpy(v->as.text, "-Infinity", 10U); p->cursor += 9U; }
        }
    } else {
        start = p->cursor;
        if (*p->cursor == '-') ++p->cursor;
        if (p->cursor >= p->end) goto done;
        if (*p->cursor == '0') ++p->cursor;
        else if (*p->cursor >= '1' && *p->cursor <= '9') while (p->cursor < p->end && isdigit(*p->cursor)) ++p->cursor;
        else goto done;
        if (p->cursor < p->end && *p->cursor == '.') {
            ++p->cursor;
            if (p->cursor >= p->end || !isdigit(*p->cursor)) goto done;
            while (p->cursor < p->end && isdigit(*p->cursor)) ++p->cursor;
        }
        if (p->cursor < p->end && (*p->cursor == 'e' || *p->cursor == 'E')) {
            ++p->cursor; if (p->cursor < p->end && (*p->cursor == '+' || *p->cursor == '-')) ++p->cursor;
            if (p->cursor >= p->end || !isdigit(*p->cursor)) goto done;
            while (p->cursor < p->end && isdigit(*p->cursor)) ++p->cursor;
        }
        {
            size_t n = (size_t)(p->cursor - start);
            v = mt_json_new(MT_JSON_NUMBER);
            if (v != NULL) {
                v->as.text = (char *)malloc(n + 1U);
                if (v->as.text == NULL) { free(v); v = NULL; }
                else { memcpy(v->as.text, start, n); v->as.text[n] = '\0'; }
            }
        }
    }
done:
    --p->depth; return v;
}

static MtJson *mt_json_parse(const unsigned char *data, size_t length)
{
    MtParser p;
    MtJson *v;
    if (data == NULL) return NULL;
    p.cursor = data; p.end = data + length; p.depth = 0U;
    v = mt_parse_value(&p);
    mt_skip_ws(&p);
    if (v == NULL || p.cursor != p.end) { mt_json_free(v); return NULL; }
    return v;
}

static bool mt_serialize_value(MtBuffer *b, const MtJson *v)
{
    size_t i;
    char number[64];
    if (v == NULL) return mt_buffer_append(b, "null", 4U);
    switch (v->type) {
    case MT_JSON_NULL: return mt_buffer_append(b, "null", 4U);
    case MT_JSON_BOOL: return v->as.boolean ? mt_buffer_append(b, "true", 4U) : mt_buffer_append(b, "false", 5U);
    case MT_JSON_NUMBER: return mt_buffer_append(b, v->as.text, strlen(v->as.text));
    case MT_JSON_STRING:
        if (!mt_buffer_append(b, "\"", 1U)) return false;
        for (i = 0U; v->as.text[i] != '\0'; ++i) {
            unsigned char c = (unsigned char)v->as.text[i];
            if (c == '"' || c == '\\') { char x[2] = {'\\', (char)c}; if (!mt_buffer_append(b, x, 2U)) return false; }
            else if (c == '\n') { if (!mt_buffer_append(b, "\\n", 2U)) return false; }
            else if (c == '\r') { if (!mt_buffer_append(b, "\\r", 2U)) return false; }
            else if (c == '\t') { if (!mt_buffer_append(b, "\\t", 2U)) return false; }
            else if (c < 0x20U) { (void)snprintf(number, sizeof(number), "\\u%04x", c); if (!mt_buffer_append(b, number, 6U)) return false; }
            else if (!mt_buffer_append(b, (const char *)&v->as.text[i], 1U)) return false;
        }
        return mt_buffer_append(b, "\"", 1U);
    case MT_JSON_ARRAY:
        if (!mt_buffer_append(b, "[", 1U)) return false;
        for (i = 0U; i < v->as.array.count; ++i) {
            if (i != 0U && !mt_buffer_append(b, ",", 1U)) return false;
            if (!mt_serialize_value(b, v->as.array.items[i])) return false;
        }
        return mt_buffer_append(b, "]", 1U);
    case MT_JSON_OBJECT:
        if (!mt_buffer_append(b, "{", 1U)) return false;
        for (i = 0U; i < v->as.object.count; ++i) {
            MtJson key; memset(&key, 0, sizeof(key)); key.type = MT_JSON_STRING; key.as.text = v->as.object.items[i].key;
            if (i != 0U && !mt_buffer_append(b, ",", 1U)) return false;
            if (!mt_serialize_value(b, &key) || !mt_buffer_append(b, ":", 1U) ||
                !mt_serialize_value(b, v->as.object.items[i].value)) return false;
        }
        return mt_buffer_append(b, "}", 1U);
    }
    return false;
}

char *mt_json_stringify(const MtJson *value)
{
    MtBuffer b = {0};
    if (!mt_serialize_value(&b, value) || b.failed) { free(b.data); return NULL; }
    if (b.data == NULL) {
        b.data = (char *)malloc(1U);
        if (b.data == NULL) return NULL;
        b.data[0] = '\0';
    }
    return b.data;
}

static bool mt_json_truthy(const MtJson *v)
{
    if (v == NULL || v->type == MT_JSON_NULL) return false;
    if (v->type == MT_JSON_BOOL) return v->as.boolean;
    if (v->type == MT_JSON_NUMBER) return strtod(v->as.text, NULL) != 0.0;
    if (v->type == MT_JSON_STRING) return v->as.text[0] != '\0';
    if (v->type == MT_JSON_ARRAY) return v->as.array.count != 0U;
    return v->as.object.count != 0U;
}

static bool mt_maybe_double(const MtJson *v, double *out)
{
    char *end;
    double d;
    if (v == NULL || v->type == MT_JSON_NULL || v->type == MT_JSON_BOOL) return false;
    if (v->type == MT_JSON_NUMBER || v->type == MT_JSON_STRING) {
        const char *start = v->as.text;
        errno = 0; d = strtod(start, &end);
        if (end == start) return false;
        while (*end != '\0' && isspace((unsigned char)*end)) ++end;
        if (*end != '\0') return false;
        *out = d; return true;
    }
    return false;
}

static bool mt_maybe_int64(const MtJson *v, int64_t *out)
{
    char *end;
    int64_t n;
    double d;
    if (v == NULL || v->type == MT_JSON_NULL || v->type == MT_JSON_BOOL) return false;
    if ((v->type == MT_JSON_NUMBER || v->type == MT_JSON_STRING) &&
        strchr(v->as.text, '.') == NULL &&
        strchr(v->as.text, 'e') == NULL && strchr(v->as.text, 'E') == NULL) {
        errno = 0; n = strtoll(v->as.text, &end, 10);
        if (end != v->as.text && errno != ERANGE) {
            while (*end != '\0' && isspace((unsigned char)*end)) ++end;
            if (*end == '\0') { *out = n; return true; }
        }
    }
    if (v->type != MT_JSON_NUMBER) return false;
    if (!mt_maybe_double(v, &d) || !isfinite(d) || d < (double)INT64_MIN || d > (double)INT64_MAX) return false;
    *out = (int64_t)d; return true;
}

static bool mt_maybe_bool(const MtJson *v, bool *out)
{
    static const char *const yes[] = {"1","TRUE","YES","ON","OK","CONNECTED","ONLINE","UP","ACTIVE","ENABLED"};
    static const char *const no[] = {"0","FALSE","NO","OFF","LOST","DISCONNECTED","DOWN","INACTIVE","DISABLED"};
    size_t i;
    char *text;
    if (v == NULL || v->type == MT_JSON_NULL) return false;
    if (v->type == MT_JSON_BOOL) { *out = v->as.boolean; return true; }
    if (v->type == MT_JSON_NUMBER) { *out = strtod(v->as.text, NULL) != 0.0; return true; }
    if (v->type != MT_JSON_STRING) return false;
    text = mt_trim_copy(v->as.text);
    if (text == NULL) return false;
    for (i = 0U; text[i] != '\0'; ++i) text[i] = (char)toupper((unsigned char)text[i]);
    for (i = 0U; i < sizeof(yes)/sizeof(yes[0]); ++i) {
        if (strcmp(text, yes[i]) == 0) { *out = true; free(text); return true; }
    }
    for (i = 0U; i < sizeof(no)/sizeof(no[0]); ++i) {
        if (strcmp(text, no[i]) == 0) { *out = false; free(text); return true; }
    }
    free(text); return false;
}

static MtJson *mt_parse_transport_payload(const unsigned char *data, size_t length);
static MtJson *mt_parse_payload(const unsigned char *data, size_t length)
{
    MtJson *v = mt_parse_transport_payload(data, length);
    if (v != NULL) return v;
    return mt_json_parse(data, length);
}

static uint16_t mt_be16(const unsigned char *p) { return (uint16_t)(((uint16_t)p[0] << 8) | p[1]); }
static uint32_t mt_be32(const unsigned char *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static char *mt_trim_copy(const char *s);

static MtJson *mt_parse_transport_payload(const unsigned char *data, size_t length)
{
    if (data == NULL || length == 0U) return NULL;
    if (data[0] == '{') return mt_json_parse(data, length);
    if (length >= MT_TRANSPORT_HEADER_LEN && mt_be32(data) == MT_TRANSPORT_MAGIC) {
        uint32_t n = mt_be32(data + 20);
        if (n > 0U) {
            size_t available = length - MT_TRANSPORT_HEADER_LEN;
            if ((size_t)n < available) available = (size_t)n;
            return mt_json_parse(data + MT_TRANSPORT_HEADER_LEN, available);
        }
    }
    if (length >= MT_UMC_HEADER_LEN && mt_be32(data) == MT_UMC_MAGIC) {
        uint16_t header_len = mt_be16(data + 6);
        uint32_t n = mt_be32(data + 10);
        if (n > 0U) {
            size_t available = header_len <= length ? length - header_len : 0U;
            if ((size_t)n < available) available = (size_t)n;
            return mt_json_parse(data + (header_len <= length ? header_len : length), available);
        }
    }
    return NULL;
}

static char *mt_parse_topic(const unsigned char *data, size_t length, MtJson **payload)
{
    *payload = NULL;
    if (data == NULL || length == 0U) return NULL;
    if (data[0] == '{') { *payload = mt_parse_transport_payload(data, length); return NULL; }
    if (length >= MT_UMC_HEADER_LEN && mt_be32(data) == MT_UMC_MAGIC) {
        uint16_t header_len = mt_be16(data + 6), topic_len = mt_be16(data + 8);
        uint32_t payload_len = mt_be32(data + 10);
        if (topic_len > 0U && payload_len > 0U) {
            size_t i;
            size_t topic_bytes = length - MT_UMC_HEADER_LEN;
            size_t payload_bytes = header_len <= length ? length - header_len : 0U;
            char *topic;
            if (topic_bytes > topic_len) topic_bytes = topic_len;
            if (payload_bytes > payload_len) payload_bytes = payload_len;
            topic = (char *)malloc(topic_bytes + 1U);
            if (topic == NULL) return NULL;
            memcpy(topic, data + MT_UMC_HEADER_LEN, topic_bytes); topic[topic_bytes] = '\0';
            {
                char *trimmed = mt_trim_copy(topic);
                free(topic);
                topic = trimmed;
            }
            if (topic == NULL) return NULL;
            i = strlen(topic);
            while (i > 0U && isspace((unsigned char)topic[i - 1U])) topic[--i] = '\0';
            *payload = mt_json_parse(data + (header_len <= length ? header_len : length), payload_bytes);
            if (*payload != NULL) return topic;
            free(topic);
        }
    }
    *payload = mt_parse_transport_payload(data, length);
    return NULL;
}

static double mt_wall_ms(void)
{
    struct timeval tv;
    if (gettimeofday(&tv, NULL) != 0) return (double)time(NULL) * 1000.0;
    return (double)tv.tv_sec * 1000.0 + (double)tv.tv_usec / 1000.0;
}

static int64_t mt_wall_us(void)
{
    struct timeval tv;
    if (gettimeofday(&tv, NULL) != 0) return (int64_t)time(NULL) * INT64_C(1000000);
    return (int64_t)tv.tv_sec * INT64_C(1000000) + tv.tv_usec;
}

static int64_t mt_monotonic_us(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (int64_t)ts.tv_sec * INT64_C(1000000) + ts.tv_nsec / 1000;
}

static void mt_sleep_ms(unsigned int ms)
{
    struct timespec ts; ts.tv_sec = (time_t)(ms / 1000U); ts.tv_nsec = (long)(ms % 1000U) * 1000000L;
    (void)nanosleep(&ts, NULL);
}

static void mt_lock_init(MtMutex *m)
{
    (void)pthread_mutex_init(m, NULL);
}
static void mt_lock(MtMutex *m)
{
    (void)pthread_mutex_lock(m);
}
static void mt_unlock(MtMutex *m)
{
    (void)pthread_mutex_unlock(m);
}
static void mt_lock_destroy(MtMutex *m)
{
    (void)pthread_mutex_destroy(m);
}
static bool mt_stopping(const MtReceiverBase *b)
{
    return atomic_load(&b->stop_requested);
}
static void mt_set_stopping(MtReceiverBase *b, bool value)
{
    atomic_store(&b->stop_requested, value);
}

static char *mt_trim_copy(const char *s)
{
    const char *begin = s == NULL ? "" : s, *end;
    char *copy; size_t n;
    while (*begin != '\0' && isspace((unsigned char)*begin)) ++begin;
    end = begin + strlen(begin);
    while (end > begin && isspace((unsigned char)end[-1])) --end;
    n = (size_t)(end - begin); copy = (char *)malloc(n + 1U);
    if (copy != NULL) { memcpy(copy, begin, n); copy[n] = '\0'; }
    return copy;
}

static bool mt_iface_ipv4(const char *name, char *out, size_t cap)
{
    if (name == NULL || *name == '\0') return false;
    {
        int fd = socket(AF_INET, SOCK_DGRAM, 0);
        struct ifreq request;
        struct sockaddr_in *address;
        if (fd < 0) return false;
        memset(&request, 0, sizeof(request));
        (void)snprintf(request.ifr_name, sizeof(request.ifr_name), "%s", name);
        if (ioctl(fd, SIOCGIFADDR, &request) != 0) { close(fd); return false; }
        address = (struct sockaddr_in *)&request.ifr_addr;
        if (inet_ntop(AF_INET, &address->sin_addr, out, (socklen_t)cap) == NULL) { close(fd); return false; }
        close(fd); return true;
    }
}

/* _resolve_iface_name_and_ip(): the interface whose IPv4 address is `ip`. */
static bool mt_iface_name_for_ipv4(const char *ip, char *out, size_t cap)
{
    struct if_nameindex *names = if_nameindex();
    bool found = false;
    if (names == NULL) return false;
    for (struct if_nameindex *it = names; it->if_index != 0U && it->if_name != NULL; ++it) {
        char address[64];
        if (mt_iface_ipv4(it->if_name, address, sizeof(address)) && strcmp(address, ip) == 0) {
            (void)snprintf(out, cap, "%s", it->if_name);
            found = true;
            break;
        }
    }
    if_freenameindex(names);
    return found;
}

static bool mt_is_ipv4(const char *s)
{
    struct in_addr address;
    return s != NULL && inet_pton(AF_INET, s, &address) == 1;
}

/* err/err_cap (optional): receives a human-readable reason on failure, or a
 * "warning: ..." note on success when the configured iface could not be used. */
static bool mt_socket_create(MtReceiverBase *b, const char *group, int port, const char *iface,
                             char *err, size_t err_cap)
{
    struct sockaddr_in address;
    struct ip_mreq membership;
    char iface_ip[64] = "";
    int reuse = 1;
    struct addrinfo hints, *results = NULL, *it;
    char hostname[256];
    const char *step = "socket";
    if (err != NULL && err_cap != 0U) err[0] = '\0';
    b->socket_fd = MT_INVALID_SOCKET;
    if (port < 0 || port > 65535) {
        errno = EINVAL;
        if (err != NULL && err_cap != 0U) (void)snprintf(err, err_cap, "invalid port %d", port);
        return false;
    }
    b->socket_fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (b->socket_fd == MT_INVALID_SOCKET) {
        if (err != NULL && err_cap != 0U) (void)snprintf(err, err_cap, "socket(): %s", strerror(errno));
        return false;
    }
    step = "setsockopt(SO_REUSEADDR)";
    if (setsockopt(b->socket_fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&reuse, sizeof(reuse)) != 0) goto fail;
#ifdef SO_REUSEPORT
    (void)setsockopt(b->socket_fd, SOL_SOCKET, SO_REUSEPORT, &reuse, sizeof(reuse));
#endif
#ifdef SO_BINDTODEVICE
    /* main.py binds to the NIC whether iface names it or gives its IPv4
     * address (e.g. 169.254.214.172); failures are ignored as in Python. */
    if (iface != NULL && *iface != '\0') {
        char device[IF_NAMESIZE] = "";
        if (!mt_is_ipv4(iface))
            (void)snprintf(device, sizeof(device), "%s", iface);
        else
            (void)mt_iface_name_for_ipv4(iface, device, sizeof(device));
        if (device[0] != '\0')
            (void)setsockopt(b->socket_fd, SOL_SOCKET, SO_BINDTODEVICE, device,
                             (socklen_t)(strlen(device) + 1U));
    }
#endif
    memset(&address, 0, sizeof(address)); address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY); address.sin_port = htons((uint16_t)port);
    step = "bind";
    if (bind(b->socket_fd, (struct sockaddr *)&address, sizeof(address)) != 0) {
        address.sin_addr.s_addr = inet_addr(group);
        if (bind(b->socket_fd, (struct sockaddr *)&address, sizeof(address)) != 0) goto fail;
    }
    if (iface != NULL && *iface != '\0') {
        if (mt_is_ipv4(iface)) (void)snprintf(iface_ip, sizeof(iface_ip), "%s", iface);
        else if (!mt_iface_ipv4(iface, iface_ip, sizeof(iface_ip)) && err != NULL && err_cap != 0U)
            (void)snprintf(err, err_cap, "warning: iface '%.32s' has no IPv4 address; joined on default", iface);
    }
    memset(&membership, 0, sizeof(membership));
    step = "group address";
    if (inet_pton(AF_INET, group, &membership.imr_multiaddr) != 1) { errno = EINVAL; goto fail; }
    {
        bool joined = false;
        if (iface_ip[0] != '\0') {
            (void)inet_pton(AF_INET, iface_ip, &membership.imr_interface);
            if (setsockopt(b->socket_fd, IPPROTO_IP, IP_ADD_MEMBERSHIP,
                           (const char *)&membership, sizeof(membership)) == 0) joined = true;
            else if (err != NULL && err_cap != 0U)
                (void)snprintf(err, err_cap, "warning: join on iface %s failed (%s); using INADDR_ANY",
                               iface_ip, strerror(errno));
        } else {
        memset(&hints, 0, sizeof(hints)); hints.ai_family = AF_INET; hints.ai_socktype = SOCK_DGRAM;
        memset(hostname, 0, sizeof(hostname));
        /* buffer pre-zeroed and one byte held back: always NUL-terminated */
        if (gethostname(hostname, sizeof(hostname) - 1U) == 0 &&
            getaddrinfo(hostname, NULL, &hints, &results) == 0) {
            for (it = results; it != NULL; it = it->ai_next) {
                struct sockaddr_in *a = (struct sockaddr_in *)it->ai_addr;
                if ((ntohl(a->sin_addr.s_addr) >> 24) != 127U) {
                    membership.imr_interface = a->sin_addr;
                    if (setsockopt(b->socket_fd, IPPROTO_IP, IP_ADD_MEMBERSHIP,
                                   (const char *)&membership, sizeof(membership)) == 0) joined = true;
                }
            }
            freeaddrinfo(results);
        }
        membership.imr_interface.s_addr = htonl(INADDR_ANY);
        if (setsockopt(b->socket_fd, IPPROTO_IP, IP_ADD_MEMBERSHIP,
                       (const char *)&membership, sizeof(membership)) == 0) joined = true;
        }
        if (!joined) {
            membership.imr_interface.s_addr = htonl(INADDR_ANY);
            step = "IP_ADD_MEMBERSHIP";
            if (setsockopt(b->socket_fd, IPPROTO_IP, IP_ADD_MEMBERSHIP,
                           (const char *)&membership, sizeof(membership)) != 0) goto fail;
        }
    }
    {
        struct timeval timeout = {0, 500000};
        step = "setsockopt(SO_RCVTIMEO)";
        if (setsockopt(b->socket_fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) != 0) goto fail;
    }
    return true;
fail:
    {
        int saved = errno;
        if (err != NULL && err_cap != 0U)
            (void)snprintf(err, err_cap, "%s %.40s:%d: %s", step, group == NULL ? "" : group, port, strerror(saved));
        mt_close_socket(b->socket_fd); b->socket_fd = MT_INVALID_SOCKET;
        errno = saved;
    }
    return false;
}

static bool mt_base_init(MtReceiverBase *b, const char *group, int port, const char *iface)
{
    memset(b, 0, sizeof(*b)); b->socket_fd = MT_INVALID_SOCKET;
    group = group == NULL ? "" : group;
    b->group_addr = (char *)malloc(strlen(group) + 1U);
    b->iface = mt_trim_copy(iface);
    if (b->group_addr == NULL || b->iface == NULL) {
        free(b->group_addr); free(b->iface);
        b->group_addr = NULL; b->iface = NULL;
        return false;
    }
    strcpy(b->group_addr, group);
    b->port = port;
    atomic_init(&b->stop_requested, false);
    mt_lock_init(&b->mutex);
    b->initialized = true;
    return true;
}

/* Idempotent: a second call (or a call after a failed init) is a no-op apart
 * from freeing already-NULL pointers. stats.last_error is preserved so a
 * caller can still report why init failed. */
static void mt_base_dispose(MtReceiverBase *b)
{
    if (b->thread_valid) {
        atomic_store(&b->stop_requested, true);
        (void)pthread_join(b->thread, NULL);
        b->thread_valid = false;
    }
    if (b->socket_fd != MT_INVALID_SOCKET) { mt_close_socket(b->socket_fd); b->socket_fd = MT_INVALID_SOCKET; }
    if (b->initialized) mt_lock_destroy(&b->mutex);
    b->initialized = false;
    b->stats.socket_ok = false; b->stats.running = false;
    free(b->group_addr); free(b->iface);
    b->group_addr = NULL; b->iface = NULL;
}

/* ---- diagnostics helpers (camera / IMU / drive only) --------------------- */

typedef enum MtRxResult { MT_RX_ACCEPTED, MT_RX_IGNORED, MT_RX_PARSE_ERROR } MtRxResult;

static void mt_stats_set_error_locked(MtReceiverBase *b, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    (void)vsnprintf(b->stats.last_error, sizeof(b->stats.last_error), fmt, ap);
    va_end(ap);
}

static void mt_stats_record(MtReceiverBase *b, MtRxResult result, double now_ms,
                            const unsigned char *data, size_t length)
{
    double now_monotonic_ms = mt_monotonic_ms();
    mt_lock(&b->mutex);
    ++b->stats.rx_count;
    b->stats.last_rx_ms = now_ms;
    b->stats.last_rx_monotonic_ms = now_monotonic_ms;
    if (result == MT_RX_ACCEPTED) {
        ++b->stats.accepted_count;
        b->stats.last_accept_ms = now_ms;
        b->stats.last_accept_monotonic_ms = now_monotonic_ms;
    }
    else if (result == MT_RX_IGNORED) ++b->stats.ignored_count;
    else {
        ++b->stats.parse_errors;
        mt_stats_set_error_locked(b, "parse error: %zu-byte datagram is not a JSON object (first byte 0x%02x)",
                                  length, (data != NULL && length != 0U) ? (unsigned int)data[0] : 0U);
    }
    mt_unlock(&b->mutex);
}

/* (Re)open the socket if needed, then start the receive thread. On any
 * failure the socket is closed, no thread is left running, -1 is returned
 * and stats.last_error says why. */
static int mt_diag_start(MtReceiverBase *b, MtThreadEntry entry, void *context)
{
    char err[MT_STATS_ERROR_LEN];
    if (!b->initialized) return -1;
    if (b->thread_valid) return 0;
    atomic_store(&b->stop_requested, false);
    if (b->socket_fd == MT_INVALID_SOCKET) {
        bool ok = mt_socket_create(b, b->group_addr, b->port, b->iface, err, sizeof(err));
        mt_lock(&b->mutex);
        b->stats.socket_ok = ok;
        if (err[0] != '\0') (void)snprintf(b->stats.last_error, sizeof(b->stats.last_error), "%s", err);
        mt_unlock(&b->mutex);
        if (!ok) return -1;
    }
    if (pthread_create(&b->thread, NULL, entry, context) != 0) {
        mt_close_socket(b->socket_fd); b->socket_fd = MT_INVALID_SOCKET;
        mt_lock(&b->mutex);
        b->stats.socket_ok = false;
        mt_stats_set_error_locked(b, "pthread_create failed");
        mt_unlock(&b->mutex);
        return -1;
    }
    b->thread_valid = true;
    mt_lock(&b->mutex); b->stats.running = true; mt_unlock(&b->mutex);
    return 0;
}

/* Idempotent. shutdown() wakes a recvfrom() blocked in the receive thread
 * immediately on Linux (it returns 0 even for an unconnected UDP socket); the
 * 500 ms SO_RCVTIMEO remains as the upper bound if it does not. */
static void mt_diag_stop(MtReceiverBase *b)
{
    if (!b->initialized) return;
    atomic_store(&b->stop_requested, true);
    if (b->thread_valid) {
        if (b->socket_fd != MT_INVALID_SOCKET) (void)shutdown(b->socket_fd, SHUT_RDWR);
        (void)pthread_join(b->thread, NULL);
        b->thread_valid = false;
    }
    if (b->socket_fd != MT_INVALID_SOCKET) { mt_close_socket(b->socket_fd); b->socket_fd = MT_INVALID_SOCKET; }
    mt_lock(&b->mutex); b->stats.running = false; b->stats.socket_ok = false; mt_unlock(&b->mutex);
}

/* Receive one datagram. Timeouts/EINTR return false silently; other errors
 * are counted and recorded, with a short back-off like the Python loop. */
static bool mt_diag_recv(MtReceiverBase *b, unsigned char *buffer, size_t capacity, size_t *length)
{
    ssize_t n = recvfrom(b->socket_fd, buffer, capacity, 0, NULL, NULL);
    if (mt_stopping(b)) return false;   /* woken by stop(): discard */
    if (n < 0) {
        int e = errno;
        if (e == EAGAIN || e == EWOULDBLOCK || e == EINTR) return false;
        mt_lock(&b->mutex);
        ++b->stats.recv_errors;
        mt_stats_set_error_locked(b, "recvfrom: %s", strerror(e));
        mt_unlock(&b->mutex);
        mt_sleep_ms(10U);
        return false;
    }
    *length = (size_t)n;
    return true;
}

static void mt_diag_init_socket(MtReceiverBase *b, bool ok, const char *err)
{
    /* called from init, before any thread exists: no lock needed but harmless */
    mt_lock(&b->mutex);
    b->stats.socket_ok = ok;
    if (err != NULL && err[0] != '\0')
        (void)snprintf(b->stats.last_error, sizeof(b->stats.last_error), "%s", err);
    mt_unlock(&b->mutex);
}

static void mt_diag_get_stats(MtReceiverBase *b, MtReceiverStats *out)
{
    if (out == NULL) return;
    if (b == NULL) { memset(out, 0, sizeof(*out)); return; }
    if (!b->initialized) {
        *out = b->stats; out->socket_ok = false; out->running = false;
        out->last_error[sizeof(out->last_error) - 1U] = '\0';
        return;
    }
    mt_lock(&b->mutex); *out = b->stats; mt_unlock(&b->mutex);
}

static bool mt_recv(MtReceiverBase *b, unsigned char *buffer, size_t capacity, size_t *length)
{
    int n;
    n = (int)recvfrom(b->socket_fd, buffer, capacity, 0, NULL, NULL);
    if (n < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) mt_sleep_ms(10U);
        return false;
    }
    *length = (size_t)n; return true;
}

static char *mt_value_text(const MtJson *v)
{
    MtBuffer b = {0};
    const char *text;
    if (v == NULL || v->type == MT_JSON_NULL) text = "";
    else if (v->type == MT_JSON_STRING) text = v->as.text;
    else if (v->type == MT_JSON_BOOL) text = v->as.boolean ? "True" : "False";
    else if (v->type == MT_JSON_NUMBER) text = v->as.text;
    else text = NULL;
    if (text != NULL) {
        size_t n = strlen(text);
        char *copy = (char *)malloc(n + 1U);
        if (copy != NULL) memcpy(copy, text, n + 1U);
        return copy;
    }
    if (!mt_serialize_value(&b, v)) { free(b.data); return NULL; }
    return b.data;
}

static char *mt_lower_trim(const MtJson *v)
{
    char *raw = mt_value_text(v);
    char *text = raw == NULL ? NULL : mt_trim_copy(raw);
    size_t i;
    free(raw);
    if (text != NULL) for (i = 0U; text[i] != '\0'; ++i) text[i] = (char)tolower((unsigned char)text[i]);
    return text;
}

static MtJson *mt_first(const MtJson *obj, const char *const *keys, size_t count)
{
    size_t i;
    for (i = 0U; i < count; ++i) {
        MtJson *v = mt_json_get(obj, keys[i]);
        if (v != NULL && v->type != MT_JSON_NULL) return v;
    }
    return NULL;
}

static char *mt_text_keys(const MtJson *obj, const char *const *keys, size_t count, const char *fallback, bool upper)
{
    size_t i;
    for (i = 0U; i < count; ++i) {
        MtJson *v = mt_json_get(obj, keys[i]);
        char *s;
        size_t j;
        if (v == NULL || v->type == MT_JSON_NULL) continue;
        s = mt_value_text(v);
        if (s == NULL) return NULL;
        {
            char *trimmed = mt_trim_copy(s);
            free(s); s = trimmed;
        }
        if (s == NULL) return NULL;
        if (s[0] == '\0') { free(s); continue; }
        if (upper) for (j = 0U; s[j] != '\0'; ++j) s[j] = (char)toupper((unsigned char)s[j]);
        return s;
    }
    return mt_trim_copy(fallback);
}

static char *mt_upper_or(const MtJson *obj, const char *key, const char *fallback)
{
    MtJson *v = mt_json_get(obj, key);
    char *raw, *text;
    size_t i;
    if (!mt_json_truthy(v)) return mt_trim_copy(fallback);
    raw = mt_value_text(v);
    text = raw == NULL ? NULL : mt_trim_copy(raw);
    free(raw);
    if (text != NULL) for (i = 0U; text[i] != '\0'; ++i) text[i] = (char)toupper((unsigned char)text[i]);
    return text;
}

static MtJson *mt_mapping(const MtJson *obj, const char *const *keys, size_t count)
{
    size_t i;
    for (i = 0U; i < count; ++i) {
        MtJson *v = mt_json_get(obj, keys[i]);
        if (v != NULL && v->type == MT_JSON_OBJECT) return v;
    }
    return NULL;
}

static bool mt_coerce_axis(const MtJson *v, int *axis)
{
    int64_t n;
    char *s;
    size_t i;
    if (v == NULL || v->type == MT_JSON_BOOL) return false;
    if (v->type == MT_JSON_NUMBER && mt_maybe_int64(v, &n)) { *axis = (int)n; return true; }
    if (v->type != MT_JSON_STRING) return false;
    s = mt_trim_copy(v->as.text);
    if (s == NULL) return false;
    for (i = 0U; s[i] != '\0'; ++i) s[i] = (char)toupper((unsigned char)s[i]);
    if (strcmp(s, "PAN") == 0) { *axis = 2; free(s); return true; }
    if (strcmp(s, "TILT") == 0) { *axis = 1; free(s); return true; }
    if (s[0] != '\0') {
        char *end; errno = 0; n = strtoll(s, &end, 10);
        if (errno == 0 && *end == '\0' && end != s) { *axis = (int)n; free(s); return true; }
    }
    free(s); return false;
}

static bool mt_position_deg(const MtJson *payload, double *value)
{
    MtJson *v = mt_json_get(payload, "angle_feedback");
    if (mt_maybe_double(v, value)) { *value /= 100.0; return true; }
    return mt_maybe_double(mt_json_get(payload, "pos_mm"), value);
}

static void mt_value_set(MtValue *dest, const MtJson *source)
{
    mt_json_free(dest->json);
    dest->present = source != NULL && source->type != MT_JSON_NULL;
    dest->json = dest->present ? mt_json_clone(source) : NULL;
}

void mt_telemetry_snapshot_init(TelemetrySnapshot *s)
{
    if (s != NULL) memset(s, 0, sizeof(*s));
}

void mt_drive_axis_state_snapshot_init(DriveAxisStateSnapshot *s)
{
    if (s != NULL) memset(s, 0, sizeof(*s));
}

void mt_tracker_snapshot_init(TrackerTelemetrySnapshot *s)
{
    if (s == NULL) return;
    memset(s, 0, sizeof(*s));
    s->camera_source_sequence_synthetic = true;
    s->owl_boot_id.json = mt_json_number("0");
    s->owl_boot_id.present = s->owl_boot_id.json != NULL;
    s->source_event_id.json = mt_json_number("0");
    s->source_event_id.present = s->source_event_id.json != NULL;
}

void mt_tracker_snapshot_free(TrackerTelemetrySnapshot *s)
{
    if (s == NULL) return;
#define MT_FREE_VALUE(f) mt_json_free(s->f.json); s->f.json = NULL; s->f.present = false
    MT_FREE_VALUE(owl_boot_id); MT_FREE_VALUE(source_event_id); MT_FREE_VALUE(tracker_valid);
    MT_FREE_VALUE(tracker_status); MT_FREE_VALUE(tracker_age_ms); MT_FREE_VALUE(tracker_frame_id);
    MT_FREE_VALUE(tracker_confidence); MT_FREE_VALUE(tracker_camera_id); MT_FREE_VALUE(tracker_camera_key);
    MT_FREE_VALUE(tracker_hfov_deg); MT_FREE_VALUE(tracker_vfov_deg); MT_FREE_VALUE(tracker_pixel_dx);
    MT_FREE_VALUE(tracker_pixel_dy); MT_FREE_VALUE(tracker_raw_pan_offset_deg);
    MT_FREE_VALUE(tracker_raw_tilt_offset_deg); MT_FREE_VALUE(tracker_publish_reason);
#undef MT_FREE_VALUE
}

static void mt_tracker_snapshot_clone(TrackerTelemetrySnapshot *dst, const TrackerTelemetrySnapshot *src)
{
    *dst = *src;
#define MT_CLONE_VALUE(f) dst->f.json = mt_json_clone(src->f.json)
    MT_CLONE_VALUE(owl_boot_id); MT_CLONE_VALUE(source_event_id); MT_CLONE_VALUE(tracker_valid);
    MT_CLONE_VALUE(tracker_status); MT_CLONE_VALUE(tracker_age_ms); MT_CLONE_VALUE(tracker_frame_id);
    MT_CLONE_VALUE(tracker_confidence); MT_CLONE_VALUE(tracker_camera_id); MT_CLONE_VALUE(tracker_camera_key);
    MT_CLONE_VALUE(tracker_hfov_deg); MT_CLONE_VALUE(tracker_vfov_deg); MT_CLONE_VALUE(tracker_pixel_dx);
    MT_CLONE_VALUE(tracker_pixel_dy); MT_CLONE_VALUE(tracker_raw_pan_offset_deg);
    MT_CLONE_VALUE(tracker_raw_tilt_offset_deg); MT_CLONE_VALUE(tracker_publish_reason);
#undef MT_CLONE_VALUE
}

void mt_wcs_snapshot_free(WcsStatusSnapshot *s)
{
    if (s == NULL) return;
    free(s->system_condition); free(s->system_reason); free(s->control_slew_source);
    free(s->control_tracker_mode); free(s->control_tracking_status);
    free(s->control_tracker_profile); free(s->control_tracker_reason);
    mt_json_free(s->links); mt_json_free(s->axes); mt_json_free(s->payload);
    memset(s, 0, sizeof(*s));
}

void mt_cce_snapshot_free(CceStatusSnapshot *s)
{
    if (s == NULL) return;
    mt_json_free(s->station_states); mt_json_free(s->payload);
    free(s->selected_article_location); free(s->selected_article_status);
    free(s->fcs_requested_mode); free(s->fcs_confirmed_mode);
    memset(s, 0, sizeof(*s));
}

#define MT_THREAD_RETURN void *

static bool mt_thread_start(MtReceiverBase *b, MtThreadEntry entry, void *context)
{
    if (pthread_create(&b->thread, NULL, entry, context) != 0) return false;
    b->thread_valid = true;
    return true;
}

static void mt_thread_join(MtReceiverBase *b)
{
    if (!b->thread_valid) return;
    (void)pthread_join(b->thread, NULL);
    b->thread_valid = false;
}

static MtJson *mt_merge_segments(const MtContinuousSegment *segments, size_t count)
{
    MtJson *merged;
    size_t i, j;
    if (count == 0U) return NULL;
    merged = mt_json_object();
    if (merged == NULL) return NULL;
    for (i = 0U; i < count; ++i) {
        if (segments[i].body == NULL || segments[i].body->type != MT_JSON_OBJECT) {
            mt_json_free(merged); return NULL;
        }
        for (j = 0U; j < segments[i].body->as.object.count; ++j) {
            MtJsonMember *m = &segments[i].body->as.object.items[j];
            MtJson *copy = mt_json_clone(m->value);
            if (copy == NULL || !mt_json_set(merged, m->key, copy)) {
                mt_json_free(copy); mt_json_free(merged); return NULL;
            }
        }
    }
    if (mt_json_get(merged, "local_time_utc_us") == NULL) {
        MtJson *v = mt_json_get(merged, "feedback_sample_wallclock_us");
        if (v != NULL && !mt_json_set(merged, "local_time_utc_us", mt_json_clone(v))) {
            mt_json_free(merged); return NULL;
        }
    }
    if (mt_json_get(merged, "lcu_drv_timestamp_us") == NULL) {
        MtJson *v = mt_json_get(merged, "feedback_sample_monotonic_us");
        if (v != NULL && !mt_json_set(merged, "lcu_drv_timestamp_us", mt_json_clone(v))) {
            mt_json_free(merged); return NULL;
        }
    }
    return merged;
}

static void mt_segments_free(MtContinuousSegment *segments, size_t count)
{
    size_t i;
    for (i = 0U; i < count; ++i) { free(segments[i].name); mt_json_free(segments[i].body); }
    free(segments);
}

static void mt_bundle_lists_free(DriveMulticastTelemetryReceiver *r)
{
    MtPendingBundle *p = r->pending;
    MtCompletedBundle *c = r->completed;
    while (p != NULL) { MtPendingBundle *next = p->next; mt_segments_free(p->segments, p->count); free(p); p = next; }
    while (c != NULL) { MtCompletedBundle *next = c->next; mt_segments_free(c->segments, c->count); mt_json_free(c->merged); free(c); c = next; }
    r->pending = NULL; r->completed = NULL;
}

static MtContinuousSegment *mt_segment_find(MtContinuousSegment *segments, size_t count, const char *name)
{
    size_t i;
    for (i = 0U; i < count; ++i) if (strcmp(segments[i].name, name) == 0) return &segments[i];
    return NULL;
}

static bool mt_segment_put(MtContinuousSegment **segments, size_t *count, const char *name, const MtJson *body)
{
    MtContinuousSegment *item = mt_segment_find(*segments, *count, name);
    MtJson *copy = mt_json_clone(body);
    if (copy == NULL) return false;
    if (item != NULL) { mt_json_free(item->body); item->body = copy; return true; }
    item = (MtContinuousSegment *)realloc(*segments, (*count + 1U) * sizeof(**segments));
    if (item == NULL) { mt_json_free(copy); return false; }
    *segments = item;
    item = &(*segments)[*count];
    item->name = (char *)malloc(strlen(name) + 1U);
    if (item->name == NULL) { mt_json_free(copy); return false; }
    strcpy(item->name, name); item->body = copy; ++*count;
    return true;
}

static MtJson *mt_continuous_normalize(DriveMulticastTelemetryReceiver *r, const MtJson *body)
{
    MtJson *axis_v = mt_json_get(body, "axis"), *segment_v = mt_json_get(body, "segment");
    MtJson *seq_v = mt_json_get(body, "feedback_sequence"), *index_v = mt_json_get(body, "segment_index");
    MtJson *count_v = mt_json_get(body, "segment_count"), *schema_v = mt_json_get(body, "schema_version");
    int axis, expected = 0;
    int64_t parsed, segment_count, segment_index, schema = 0;
    int64_t sequence;
    bool schema_present = false;
    char *segment_name;
    MtPendingBundle **pending_link, *pending;
    MtCompletedBundle **completed_link, *completed;
    MtJson *merged;
    bool required_met;
    static const char *const v2_required[] = {"command_meta", "state", "sample"};
    if (!mt_coerce_axis(axis_v, &axis)) return NULL;
    if (segment_v == NULL || segment_v->type != MT_JSON_STRING) return mt_json_clone(body);
    segment_name = mt_trim_copy(segment_v->as.text);
    if (segment_name == NULL) return NULL;
    if (segment_name[0] == '\0') { free(segment_name); return mt_json_clone(body); }
    if (!mt_maybe_int64(seq_v, &sequence) || !mt_maybe_int64(index_v, &parsed) ||
        parsed < INT_MIN || parsed > INT_MAX) { free(segment_name); return NULL; }
    segment_index = (int)parsed;
    if (!mt_maybe_int64(count_v, &parsed) || parsed < INT_MIN || parsed > INT_MAX) {
        free(segment_name); return NULL;
    }
    segment_count = (int)parsed;
    if (segment_index < 1 ||
        segment_count < 1 || segment_index > segment_count) { free(segment_name); return NULL; }
    if (schema_v != NULL && mt_maybe_int64(schema_v, &parsed)) {
        schema = parsed; schema_present = true;
    } else if (segment_count == 3 || strcmp(segment_name, "command_meta") == 0 ||
             strcmp(segment_name, "state") == 0 || strcmp(segment_name, "sample") == 0) schema = MT_CONTINUOUS_SCHEMA_V2;
    else if (segment_count == 2 || strcmp(segment_name, "sample_state") == 0) schema = MT_CONTINUOUS_SCHEMA_V3;
    if (!schema_present && (schema == MT_CONTINUOUS_SCHEMA_V2 || schema == MT_CONTINUOUS_SCHEMA_V3))
        schema_present = true;
    if (schema == MT_CONTINUOUS_SCHEMA_V2) expected = 3;
    else if (schema == MT_CONTINUOUS_SCHEMA_V3) expected = 2;
    if (expected != 0 && segment_count != expected) { free(segment_name); return NULL; }

    for (completed_link = &r->completed; *completed_link != NULL; completed_link = &(*completed_link)->next) {
        completed = *completed_link;
        if (completed->axis == axis && completed->sequence == sequence) {
            if (!mt_segment_put(&completed->segments, &completed->count, segment_name, body)) {
                free(segment_name); return NULL;
            }
            merged = mt_merge_segments(completed->segments, completed->count);
            if (merged != NULL) { mt_json_free(completed->merged); completed->merged = mt_json_clone(merged); }
            free(segment_name);
            return merged;
        }
    }

    pending_link = &r->pending;
    while (*pending_link != NULL && (*pending_link)->axis != axis) pending_link = &(*pending_link)->next;
    pending = *pending_link;
    if (pending == NULL || pending->sequence != sequence ||
        pending->segment_count != segment_count || pending->schema_version != schema ||
        pending->schema_present != schema_present) {
        if (pending != NULL) {
            *pending_link = pending->next; mt_segments_free(pending->segments, pending->count); free(pending);
        }
        pending = (MtPendingBundle *)calloc(1U, sizeof(*pending));
        if (pending == NULL) { free(segment_name); return NULL; }
        pending->axis = axis; pending->sequence = sequence; pending->segment_count = segment_count;
        pending->schema_version = schema; pending->schema_present = schema_present;
        pending->next = r->pending; r->pending = pending;
    }
    if (!mt_segment_put(&pending->segments, &pending->count, segment_name, body)) { free(segment_name); return NULL; }
    required_met = true;
    if (schema == MT_CONTINUOUS_SCHEMA_V2) {
        size_t i;
        for (i = 0U; i < sizeof(v2_required)/sizeof(v2_required[0]); ++i)
            if (mt_segment_find(pending->segments, pending->count, v2_required[i]) == NULL) required_met = false;
    }
    if (schema == MT_CONTINUOUS_SCHEMA_V3 &&
        mt_segment_find(pending->segments, pending->count, "sample_state") == NULL) required_met = false;
    if (!required_met) { free(segment_name); return NULL; }
    if (schema == MT_CONTINUOUS_SCHEMA_V2 && mt_segment_find(pending->segments, pending->count, "sample") == NULL) {
        free(segment_name); return NULL;
    }
    if (schema == MT_CONTINUOUS_SCHEMA_V3 && mt_segment_find(pending->segments, pending->count, "sample_state") == NULL) {
        free(segment_name); return NULL;
    }
    merged = mt_merge_segments(pending->segments, pending->count);
    if (merged == NULL) { free(segment_name); return NULL; }
    completed = (MtCompletedBundle *)calloc(1U, sizeof(*completed));
    if (completed == NULL) { mt_json_free(merged); free(segment_name); return NULL; }
    completed->axis = axis; completed->sequence = sequence; completed->segment_count = segment_count;
    completed->schema_version = schema; completed->schema_present = schema_present;
    completed->merged = mt_json_clone(merged);
    {
        size_t i;
        for (i = 0U; i < pending->count; ++i)
            if (!mt_segment_put(&completed->segments, &completed->count,
                                pending->segments[i].name, pending->segments[i].body)) {
                mt_segments_free(completed->segments, completed->count);
                mt_json_free(completed->merged); free(completed); mt_json_free(merged); free(segment_name); return NULL;
            }
    }
    completed->next = r->completed; r->completed = completed;
    {
        size_t n = 0U;
        MtCompletedBundle **link = &r->completed, **oldest_link = NULL;
        int64_t oldest = INT64_MAX;
        while (*link != NULL) {
            if ((*link)->axis == axis) {
                ++n;
                if ((*link)->sequence < oldest) { oldest = (*link)->sequence; oldest_link = link; }
            }
            link = &(*link)->next;
        }
        if (n > MT_CONTINUOUS_COMPLETED_CACHE_LIMIT && oldest_link != NULL) {
            MtCompletedBundle *drop = *oldest_link; *oldest_link = drop->next;
            mt_segments_free(drop->segments, drop->count); mt_json_free(drop->merged); free(drop);
        }
    }
    if (expected != 0 && pending->count >= (size_t)expected) {
        pending_link = &r->pending;
        while (*pending_link != NULL && *pending_link != pending) pending_link = &(*pending_link)->next;
        if (*pending_link == pending) {
            *pending_link = pending->next; mt_segments_free(pending->segments, pending->count); free(pending);
        }
    }
    free(segment_name);
    return merged;
}

static MtRxResult mt_drive_process(DriveMulticastTelemetryReceiver *r, const unsigned char *data, size_t length)
{
    MtJson *payload = mt_parse_payload(data, length), *body, *normalized;
    MtJson *v;
    char *packet_type;
    int axis;
    double position, now;
    MtRxResult result = MT_RX_IGNORED;
    if (payload == NULL || payload->type != MT_JSON_OBJECT) { mt_json_free(payload); return MT_RX_PARSE_ERROR; }
    v = mt_json_get(payload, "body");
    body = v != NULL && v->type == MT_JSON_OBJECT ? v : payload;
    if (!mt_coerce_axis(mt_json_get(body, "axis"), &axis)) { mt_json_free(payload); return MT_RX_IGNORED; }
    v = mt_json_get(body, "type");
    if (v == NULL || v->type != MT_JSON_STRING) v = mt_json_get(payload, "type");
    packet_type = mt_lower_trim(v);
    if (packet_type == NULL) { mt_json_free(payload); return MT_RX_IGNORED; }
    if (strcmp(packet_type, "continuous") != 0) { free(packet_type); mt_json_free(payload); return MT_RX_IGNORED; }
    free(packet_type);
    /* The segment reassembly state (pending/completed) is shared between the
     * receive thread and mt_drive_process_datagram callers: guard it. */
    mt_lock(&r->base.mutex);
    normalized = mt_continuous_normalize(r, body);
    if (normalized != NULL && mt_position_deg(normalized, &position)) {
        now = mt_wall_ms();
        if (axis == r->axis_tilt) {
            r->snapshot.tilt_deg = position; r->snapshot.updated_ms = now;
            r->tilt_axis_state.target_deg = position; r->tilt_axis_state.last_update_ms = now;
            result = MT_RX_ACCEPTED;
        } else if (axis == r->axis_pan) {
            r->snapshot.pan_deg = position; r->snapshot.updated_ms = now;
            r->pan_axis_state.target_deg = position; r->pan_axis_state.last_update_ms = now;
            result = MT_RX_ACCEPTED;
        }
    }
    mt_unlock(&r->base.mutex);
    mt_json_free(normalized); mt_json_free(payload);
    return result;
}

static void mt_drive_handle(DriveMulticastTelemetryReceiver *r, const unsigned char *data, size_t length)
{
    MtRxResult result = mt_drive_process(r, data, length);
    mt_stats_record(&r->base, result, mt_wall_ms(), data, length);
}

void mt_drive_process_datagram(DriveMulticastTelemetryReceiver *r, const unsigned char *data, size_t length)
{
    if (r != NULL && data != NULL && r->base.initialized) mt_drive_handle(r, data, length);
}

static MT_THREAD_RETURN mt_drive_loop(void *arg)
{
    DriveMulticastTelemetryReceiver *r = (DriveMulticastTelemetryReceiver *)arg;
    unsigned char buffer[MT_RECEIVE_BUFFER_SIZE];
    while (!mt_stopping(&r->base)) {
        size_t n = 0U;
        if (mt_diag_recv(&r->base, buffer, sizeof(buffer), &n)) mt_drive_handle(r, buffer, n);
    }
    return 0;
}

int mt_drive_init(DriveMulticastTelemetryReceiver *r, const char *group, int port,
                 int axis_tilt, int axis_pan, const char *iface)
{
    char err[MT_STATS_ERROR_LEN];
    bool ok;
    if (r == NULL) return -1;
    memset(r, 0, sizeof(*r));
    if (!mt_base_init(&r->base, group == NULL ? MT_DEFAULT_DRIVE_GROUP : group, port, iface)) return -1;
    r->axis_tilt = axis_tilt; r->axis_pan = axis_pan;
    ok = mt_socket_create(&r->base, r->base.group_addr, r->base.port, r->base.iface, err, sizeof(err));
    mt_diag_init_socket(&r->base, ok, err);
    if (!ok) { mt_base_dispose(&r->base); return -1; }
    return 0;
}

int mt_drive_start(DriveMulticastTelemetryReceiver *r)
{
    if (r == NULL) return -1;
    return mt_diag_start(&r->base, mt_drive_loop, r);
}

void mt_drive_stop(DriveMulticastTelemetryReceiver *r)
{
    if (r == NULL) return;
    mt_diag_stop(&r->base);
}

void mt_drive_get_snapshot(DriveMulticastTelemetryReceiver *r, TelemetrySnapshot *out)
{
    if (r == NULL || out == NULL) return;
    if (!r->base.initialized) { mt_telemetry_snapshot_init(out); return; }
    mt_lock(&r->base.mutex); *out = r->snapshot; mt_unlock(&r->base.mutex);
}

void mt_drive_get_axis_states(DriveMulticastTelemetryReceiver *r,
                              DriveAxisStateSnapshot *pan, DriveAxisStateSnapshot *tilt)
{
    if (r == NULL) return;
    if (!r->base.initialized) {
        mt_drive_axis_state_snapshot_init(pan); mt_drive_axis_state_snapshot_init(tilt); return;
    }
    mt_lock(&r->base.mutex);
    if (pan != NULL) *pan = r->pan_axis_state;
    if (tilt != NULL) *tilt = r->tilt_axis_state;
    mt_unlock(&r->base.mutex);
}

char *mt_drive_axis_state_as_json(const DriveAxisStateSnapshot *state)
{
    char text[256];
    if (state == NULL) return NULL;
    (void)snprintf(text, sizeof(text),
        "{\"has_motion_params\":%d,\"velocity\":%.17g,\"accel\":%.17g,\"decel\":%.17g,"
        "\"target_deg\":%.17g,\"target_pos\":%.17g,\"last_update_ms\":%.17g}",
        state->has_motion_params, state->velocity, state->accel, state->decel,
        state->target_deg, state->target_pos, state->last_update_ms);
    return mt_trim_copy(text);
}

void mt_drive_dispose(DriveMulticastTelemetryReceiver *r)
{
    if (r == NULL) return;
    mt_drive_stop(r); mt_bundle_lists_free(r); mt_base_dispose(&r->base);
}

bool mt_drive_is_fresh(DriveMulticastTelemetryReceiver *r, int staleness_ms,
                       bool has_now_ms, double now_ms)
{
    double updated;
    if (r == NULL || !r->base.initialized) return false;
    mt_lock(&r->base.mutex); updated = r->snapshot.updated_ms; mt_unlock(&r->base.mutex);
    return mt_updated_ms_is_fresh(updated, staleness_ms, has_now_ms, now_ms);
}

void mt_drive_get_stats(DriveMulticastTelemetryReceiver *r, MtReceiverStats *out)
{
    mt_diag_get_stats(r == NULL ? NULL : &r->base, out);
}

static bool mt_get_int_any(const MtJson *obj, const char *const *keys, size_t count, int64_t *out)
{
    return mt_maybe_int64(mt_first(obj, keys, count), out);
}
static bool mt_get_double_any(const MtJson *obj, const char *const *keys, size_t count, double *out)
{
    return mt_maybe_double(mt_first(obj, keys, count), out);
}
static int64_t mt_int_or(const MtJson *obj, const char *key, int64_t fallback)
{
    int64_t n; return mt_maybe_int64(mt_json_get(obj, key), &n) ? n : fallback;
}
static double mt_double_or(const MtJson *obj, const char *key, double fallback)
{
    double n; return mt_maybe_double(mt_json_get(obj, key), &n) ? n : fallback;
}
static void mt_set_optional(MtValue *out, const MtJson *body, const char *key)
{
    mt_value_set(out, mt_json_get(body, key));
}

static void mt_set_optional_int(MtValue *out, const MtJson *body, const char *key)
{
    int64_t n;
    char text[48];
    MtJson *v = mt_json_get(body, key);
    mt_json_free(out->json); out->json = NULL;
    out->present = mt_maybe_int64(v, &n);
    if (out->present) {
        (void)snprintf(text, sizeof(text), "%" PRId64, n);
        out->json = mt_json_number(text);
        if (out->json == NULL) out->present = false;
    }
}

static void mt_set_optional_double(MtValue *out, const MtJson *body, const char *key)
{
    double n;
    char text[64];
    MtJson *v = mt_json_get(body, key);
    mt_json_free(out->json); out->json = NULL;
    out->present = mt_maybe_double(v, &n);
    if (out->present) {
        (void)snprintf(text, sizeof(text), "%.17g", n);
        out->json = mt_json_number(text);
        if (out->json == NULL) out->present = false;
    }
}

static void mt_set_optional_bool(MtValue *out, const MtJson *body, const char *key)
{
    bool b;
    MtJson *v = mt_json_get(body, key);
    mt_json_free(out->json); out->json = NULL;
    out->present = mt_maybe_bool(v, &b);
    if (out->present) {
        out->json = mt_json_bool(b);
        if (out->json == NULL) out->present = false;
    }
}

static void mt_set_optional_text(MtValue *out, const MtJson *source)
{
    char *text = mt_value_text(mt_json_truthy(source) ? source : NULL);
    out->json = mt_json_string(text == NULL ? "" : text);
    out->present = true;
    free(text);
}

static MtRxResult mt_camera_process(CameraMulticastTelemetryReceiver *r, const unsigned char *data,
                              size_t length, int64_t rx_wall, int64_t rx_mono)
{
    MtJson *payload = mt_parse_payload(data, length), *body, *v;
    TrackerTelemetrySnapshot s; int64_t n;
    char *type, *source;
    static const char *const k_ret_x[] = {"tracker_ret_x","tracker_x"};
    static const char *const k_ret_y[] = {"tracker_ret_y","tracker_y"};
    static const char *const k_width[] = {"tracker_bb_w","tracker_width"};
    static const char *const k_height[] = {"tracker_bb_h","tracker_height"};
    static const char *const k_panerr[] = {"tracker_pan_err","tracker_pan_error"};
    static const char *const k_tilterr[] = {"tracker_tilt_err","tracker_tilt_error"};
    static const char *const k_enable[] = {"tracker_enable_mode","tracker_enabled","tracker_mode"};
    static const char *const k_trackmode[] = {"track_mode","tracker_mode"};
    static const char *const k_lowx[] = {"low_light_ret_x","low_light_reticle_x"};
    static const char *const k_lowy[] = {"low_light_ret_y","low_light_reticle_y"};
    static const char *const k_dayx[] = {"day_ret_x","day_reticle_x"};
    static const char *const k_dayy[] = {"day_ret_y","day_reticle_y"};
    static const char *const k_lrf[] = {"lrf_range_m","lrf_range"};
    static const char *const k_thermx[] = {"thermal_ret_x","thermal_reticle_x"};
    static const char *const k_thermy[] = {"thermal_ret_y","thermal_reticle_y"};
    static const char *const k_sequence[] = {"camera_source_sequence","camera_frame_sequence","tracker_frame_id"};
    static const char *const k_packet[] = {"owl_packet_sequence","seq"};
    if (payload == NULL || payload->type != MT_JSON_OBJECT) { mt_json_free(payload); return MT_RX_PARSE_ERROR; }
    v = mt_json_get(payload, "body"); body = v != NULL && v->type == MT_JSON_OBJECT ? v : payload;
    v = mt_json_get(body, "type"); if (v == NULL || v->type != MT_JSON_STRING) v = mt_json_get(payload, "type");
    type = mt_lower_trim(v);
    if (type == NULL) { mt_json_free(payload); return MT_RX_IGNORED; }
    if (strcmp(type, "tracker_telemetry") != 0 && strcmp(type, "camera_telemetry") != 0 && strcmp(type, "camera_telem") != 0) {
        free(type); mt_json_free(payload); return MT_RX_IGNORED;
    }
    free(type);
    v = mt_json_get(body, "source"); if (!mt_json_truthy(v)) v = mt_json_get(payload, "source");
    source = mt_value_text(v);
    if (r->ignore_publish_source && source != NULL && strcmp(source, MT_PUBLISH_SOURCE) == 0) {
        free(source); mt_json_free(payload); return MT_RX_IGNORED;
    }
    free(source);
    memset(&s, 0, sizeof(s));
#define MT_INT_ALIAS(field, keys) do { n = 0; (void)mt_get_int_any(body, keys, sizeof(keys)/sizeof(keys[0]), &n); s.field = (int)n; } while (0)
#define MT_DOUBLE_ALIAS(field, keys) do { double d_ = 0.0; (void)mt_get_double_any(body, keys, sizeof(keys)/sizeof(keys[0]), &d_); s.field = d_; } while (0)
    MT_INT_ALIAS(tracker_ret_x, k_ret_x); MT_INT_ALIAS(tracker_ret_y, k_ret_y);
    MT_INT_ALIAS(tracker_bb_w, k_width); MT_INT_ALIAS(tracker_bb_h, k_height);
    MT_INT_ALIAS(tracker_pan_err, k_panerr); MT_INT_ALIAS(tracker_tilt_err, k_tilterr);
    MT_INT_ALIAS(track_mode, k_trackmode);
    s.camera_id = (int)mt_int_or(body, "camera_id", 0);
    s.track_cam_id = (int)mt_int_or(body, "track_cam_id", 0);
    if (s.track_cam_id == 0) s.track_cam_id = s.camera_id;
    s.track_type = (int)mt_int_or(body, "track_type", 0);
    s.detection_mode = (int)mt_int_or(body, "detection_mode", 0);
    {
        int64_t enable = 0; (void)mt_get_int_any(body, k_enable, sizeof(k_enable)/sizeof(k_enable[0]), &enable);
        s.active = enable != 0 || s.tracker_bb_w > 0 || s.tracker_bb_h > 0 || s.tracker_ret_x > 0 || s.tracker_ret_y > 0;
    }
    MT_INT_ALIAS(low_light_ret_x, k_lowx); MT_INT_ALIAS(low_light_ret_y, k_lowy);
    MT_INT_ALIAS(day_ret_x, k_dayx); MT_INT_ALIAS(day_ret_y, k_dayy);
    MT_INT_ALIAS(thermal_ret_x, k_thermx); MT_INT_ALIAS(thermal_ret_y, k_thermy);
    MT_DOUBLE_ALIAS(low_light_fov_deg, (const char *const[]){"low_light_fov_deg"});
    MT_DOUBLE_ALIAS(day_fov_deg, (const char *const[]){"day_fov_deg"});
    MT_DOUBLE_ALIAS(thermal_fov_deg, (const char *const[]){"thermal_fov_deg"});
    MT_DOUBLE_ALIAS(lrf_range_m, k_lrf);
    s.pan_deg = mt_double_or(body, "pan_deg", 0.0); s.tilt_deg = mt_double_or(body, "tilt_deg", 0.0);
    s.tracker_pan_offset_deg = mt_double_or(body, "tracker_pan_offset_deg", 0.0);
    s.tracker_tilt_offset_deg = mt_double_or(body, "tracker_tilt_offset_deg", 0.0);
    s.updated_ms = mt_wall_ms();
    s.owl_timestamp_us = mt_int_or(body, "owl_timestamp_us", 0);
    s.owl_rx_wallclock_us = mt_int_or(body, "owl_rx_wallclock_us", 0);
    s.owl_tx_wallclock_us = mt_int_or(body, "owl_tx_wallclock_us", 0);
    if (s.owl_tx_wallclock_us == 0) s.owl_tx_wallclock_us = s.owl_timestamp_us;
    s.camera_timestamp_us = mt_int_or(body, "camera_timestamp_us", s.owl_timestamp_us);
    n = 0; (void)mt_get_int_any(body, k_sequence, sizeof(k_sequence)/sizeof(k_sequence[0]), &n); s.camera_source_sequence = n;
    (void)mt_maybe_bool(mt_json_get(body, "camera_source_sequence_synthetic"), &s.camera_source_sequence_synthetic);
    (void)mt_get_int_any(body, k_packet, sizeof(k_packet)/sizeof(k_packet[0]), &s.owl_packet_sequence);
    mt_set_optional(&s.owl_boot_id, body, "owl_boot_id"); if (!s.owl_boot_id.present) { s.owl_boot_id.present = true; s.owl_boot_id.json = mt_json_number("0"); }
    mt_set_optional(&s.source_event_id, body, "source_event_id"); if (!s.source_event_id.present) { s.source_event_id.present = true; s.source_event_id.json = mt_json_number("0"); }
    s.camera_to_owl_raw_offset_us = mt_int_or(body, "camera_to_owl_raw_offset_us", 0);
    s.camera_to_owl_min_offset_us = mt_int_or(body, "camera_to_owl_min_offset_us", 0);
    s.camera_to_owl_excess_delay_us = mt_int_or(body, "camera_to_owl_excess_delay_us", 0);
    s.camera_clock_drift_ppm = mt_double_or(body, "camera_clock_drift_ppm", 0.0);
    s.tracker_time_us = mt_int_or(body, "tracker_time_us", 0); s.trk_latency_us = mt_int_or(body, "trk_latency_us", 0);
    mt_set_optional_bool(&s.tracker_valid, body, "tracker_valid");
    v = mt_json_get(body, "tracker_status");
    mt_set_optional_text(&s.tracker_status, v);
    mt_set_optional_int(&s.tracker_age_ms, body, "tracker_age_ms");
    mt_set_optional_int(&s.tracker_frame_id, body, "tracker_frame_id");
    mt_set_optional_double(&s.tracker_confidence, body, "tracker_confidence");
    mt_set_optional_int(&s.tracker_camera_id, body, "tracker_camera_id");
    v = mt_json_get(body, "tracker_camera_key");
    mt_set_optional_text(&s.tracker_camera_key, v);
    mt_set_optional_double(&s.tracker_hfov_deg, body, "tracker_hfov_deg");
    mt_set_optional_double(&s.tracker_vfov_deg, body, "tracker_vfov_deg");
    mt_set_optional_double(&s.tracker_pixel_dx, body, "tracker_pixel_dx");
    mt_set_optional_double(&s.tracker_pixel_dy, body, "tracker_pixel_dy");
    mt_set_optional_double(&s.tracker_raw_pan_offset_deg, body, "tracker_raw_pan_offset_deg");
    mt_set_optional_double(&s.tracker_raw_tilt_offset_deg, body, "tracker_raw_tilt_offset_deg");
    v = mt_json_get(body, "tracker_publish_reason");
    mt_set_optional_text(&s.tracker_publish_reason, v);
    (void)mt_maybe_bool(mt_json_get(body, "camera_timestamp_parse_valid"), &s.camera_timestamp_parse_valid);
    (void)mt_maybe_bool(mt_json_get(body, "camera_timestamp_range_valid"), &s.camera_timestamp_range_valid);
    (void)mt_maybe_bool(mt_json_get(body, "camera_timestamp_clock_valid"), &s.camera_timestamp_clock_valid);
    (void)mt_maybe_bool(mt_json_get(body, "timestamp_sequence_valid"), &s.timestamp_sequence_valid);
#undef MT_INT_ALIAS
#undef MT_DOUBLE_ALIAS
    mt_lock(&r->base.mutex);
    mt_tracker_snapshot_free(&r->snapshot);
    mt_tracker_snapshot_clone(&r->snapshot, &s);
    mt_unlock(&r->base.mutex);
    /* Callback hook kept as-is (pre-existing consumer); invoked outside the lock
     * with the caller-local copy, so no receiver-owned pointers escape. */
    if (r->callback != NULL) r->callback(&s, rx_wall, rx_mono, r->callback_user_data);
    mt_tracker_snapshot_free(&s);
    mt_json_free(payload);
    return MT_RX_ACCEPTED;
}

static void mt_camera_handle(CameraMulticastTelemetryReceiver *r, const unsigned char *data, size_t length,
                             int64_t rx_wall, int64_t rx_mono)
{
    MtRxResult result = mt_camera_process(r, data, length, rx_wall, rx_mono);
    mt_stats_record(&r->base, result, mt_wall_ms(), data, length);
}

void mt_camera_process_datagram(CameraMulticastTelemetryReceiver *r, const unsigned char *data, size_t length)
{
    if (r != NULL && data != NULL && r->base.initialized)
        mt_camera_handle(r, data, length, mt_wall_us(), mt_monotonic_us());
}

static MT_THREAD_RETURN mt_camera_loop(void *arg)
{
    CameraMulticastTelemetryReceiver *r = (CameraMulticastTelemetryReceiver *)arg;
    unsigned char buffer[MT_RECEIVE_BUFFER_SIZE];
    while (!mt_stopping(&r->base)) {
        size_t n = 0U;
        if (mt_diag_recv(&r->base, buffer, sizeof(buffer), &n)) {
            int64_t rx_wall = mt_wall_us(), rx_mono = mt_monotonic_us();
            mt_camera_handle(r, buffer, n, rx_wall, rx_mono);
        }
    }
    return 0;
}

int mt_camera_init(CameraMulticastTelemetryReceiver *r, const char *group, int port,
                   int staleness_ms, const char *iface, bool ignore_publish_source,
                   MtTrackerSnapshotCallback callback, void *user_data)
{
    char err[MT_STATS_ERROR_LEN];
    bool ok;
    if (r == NULL) return -1;
    memset(r, 0, sizeof(*r));
    if (!mt_base_init(&r->base, group == NULL ? MT_DEFAULT_CAMERA_GROUP : group, port, iface)) return -1;
    r->staleness_ms = staleness_ms < 1 ? 1 : staleness_ms;
    r->ignore_publish_source = ignore_publish_source; r->callback = callback; r->callback_user_data = user_data;
    ok = mt_socket_create(&r->base, r->base.group_addr, r->base.port, r->base.iface, err, sizeof(err));
    mt_diag_init_socket(&r->base, ok, err);
    if (!ok) { mt_base_dispose(&r->base); return -1; }
    mt_tracker_snapshot_init(&r->snapshot);
    return 0;
}

int mt_camera_start(CameraMulticastTelemetryReceiver *r)
{
    if (r == NULL) return -1;
    return mt_diag_start(&r->base, mt_camera_loop, r);
}

void mt_camera_stop(CameraMulticastTelemetryReceiver *r)
{
    if (r == NULL) return;
    mt_diag_stop(&r->base);
}

void mt_camera_get_snapshot(CameraMulticastTelemetryReceiver *r, TrackerTelemetrySnapshot *out)
{
    double now;
    if (r == NULL || out == NULL) return;
    memset(out, 0, sizeof(*out));
    if (!r->base.initialized) { mt_tracker_snapshot_init(out); return; }
    mt_lock(&r->base.mutex); mt_tracker_snapshot_clone(out, &r->snapshot); mt_unlock(&r->base.mutex);
    if (out->updated_ms <= 0.0) return;
    now = mt_wall_ms();
    if (now - out->updated_ms <= (double)r->staleness_ms) return;
    out->active = false; out->tracker_ret_x = 0; out->tracker_ret_y = 0;
    out->tracker_bb_w = 0; out->tracker_bb_h = 0;
    mt_json_free(out->tracker_valid.json); out->tracker_valid.json = mt_json_bool(false); out->tracker_valid.present = true;
    mt_json_free(out->tracker_status.json); out->tracker_status.json = mt_json_string("STALE"); out->tracker_status.present = true;
    mt_json_free(out->tracker_age_ms.json);
    {
        double age = now - out->updated_ms;
        int64_t ms = age < 0.0 ? 0 : (int64_t)age;
        char buf[48]; (void)snprintf(buf, sizeof(buf), "%" PRId64, ms);
        out->tracker_age_ms.json = mt_json_number(buf); out->tracker_age_ms.present = true;
    }
}

void mt_camera_dispose(CameraMulticastTelemetryReceiver *r)
{
    if (r == NULL) return;
    mt_camera_stop(r); mt_tracker_snapshot_free(&r->snapshot); mt_base_dispose(&r->base);
}

bool mt_camera_is_fresh(CameraMulticastTelemetryReceiver *r, int staleness_ms,
                        bool has_now_ms, double now_ms)
{
    double updated;
    if (r == NULL || !r->base.initialized) return false;
    mt_lock(&r->base.mutex); updated = r->snapshot.updated_ms; mt_unlock(&r->base.mutex);
    return mt_updated_ms_is_fresh(updated, staleness_ms > 0 ? staleness_ms : r->staleness_ms,
                                  has_now_ms, now_ms);
}

void mt_camera_get_stats(CameraMulticastTelemetryReceiver *r, MtReceiverStats *out)
{
    mt_diag_get_stats(r == NULL ? NULL : &r->base, out);
}

static bool mt_append_clone(MtJson *target, const char *key, const MtJson *value)
{
    MtJson *copy = mt_json_clone(value);
    if (copy == NULL) return false;
    if (!mt_json_set(target, key, copy)) { mt_json_free(copy); return false; }
    return true;
}

static MtJson *mt_topics_map(const MtJson *payload)
{
    MtJson *topics = mt_json_get(payload, "topics");
    return topics != NULL && topics->type == MT_JSON_OBJECT ? topics : NULL;
}

static char *mt_topic_leaf(const char *text)
{
    const char *leaf, *slash;
    char *out;
    size_t i;
    if (text == NULL) return mt_trim_copy("");
    slash = strrchr(text, '/'); leaf = slash == NULL ? text : slash + 1;
    out = mt_trim_copy(leaf);
    if (out != NULL) for (i = 0U; out[i] != '\0'; ++i) out[i] = (char)tolower((unsigned char)out[i]);
    return out;
}

static MtJson *mt_imu_build_payload(const MtJson *topics, const char *last_topic)
{
    MtJson *out = mt_json_object(), *topic_copy;
    MtJson *nav, *gps, *pure, *euler, *angles, *wgs;
    size_t i;
    if (out == NULL) return NULL;
    topic_copy = mt_json_clone(topics);
    if (topic_copy == NULL || !mt_json_set(out, "topics", topic_copy)) {
        mt_json_free(topic_copy); mt_json_free(out); return NULL;
    }
    if (topics != NULL && topics->type == MT_JSON_OBJECT) {
        for (i = 0U; i < topics->as.object.count; ++i) {
            MtJsonMember *m = &topics->as.object.items[i];
            if (m->value != NULL && m->value->type == MT_JSON_OBJECT &&
                !mt_append_clone(out, m->key, m->value)) { mt_json_free(out); return NULL; }
        }
    }
    if (last_topic != NULL && *last_topic != '\0') {
        MtJson *s = mt_json_string(last_topic);
        if (s == NULL || !mt_json_set(out, "last_topic", s)) { mt_json_free(s); mt_json_free(out); return NULL; }
    }
    nav = mt_json_get(topics, "nav_para1");
    if (nav != NULL && nav->type == MT_JSON_OBJECT) {
        euler = mt_json_get(nav, "euler_deg");
        wgs = mt_json_get(nav, "wgs84");
        if (euler != NULL && euler->type == MT_JSON_ARRAY && euler->as.array.count >= 3U) {
            if (!mt_append_clone(out, "roll", euler->as.array.items[0]) ||
                !mt_append_clone(out, "pitch", euler->as.array.items[1]) ||
                !mt_append_clone(out, "heading", euler->as.array.items[2])) { mt_json_free(out); return NULL; }
        }
        if (wgs != NULL && wgs->type == MT_JSON_OBJECT) {
            MtJson *v = mt_json_get(wgs, "lat");
            if (v != NULL && !mt_append_clone(out, "lat", v)) { mt_json_free(out); return NULL; }
            v = mt_json_get(wgs, "lon");
            if (v != NULL && !mt_append_clone(out, "lon", v)) { mt_json_free(out); return NULL; }
        }
    }
    gps = mt_json_get(topics, "gps_para");
    if (gps != NULL && gps->type == MT_JSON_OBJECT) {
        wgs = mt_json_get(gps, "wgs84");
        if (wgs != NULL && wgs->type == MT_JSON_OBJECT) {
            MtJson *v = mt_json_get(wgs, "lat");
            if (v != NULL && !mt_append_clone(out, "lat", v)) { mt_json_free(out); return NULL; }
            v = mt_json_get(wgs, "lon");
            if (v != NULL && !mt_append_clone(out, "lon", v)) { mt_json_free(out); return NULL; }
        }
        {
            MtJson *v = mt_json_get(gps, "cog_deg");
            if (v != NULL && !mt_append_clone(out, "cog", v)) { mt_json_free(out); return NULL; }
            v = mt_json_get(gps, "sog_kn");
            if (v != NULL && !mt_append_clone(out, "sog", v)) { mt_json_free(out); return NULL; }
        }
    }
    pure = mt_json_get(topics, "pure_ins");
    if (pure != NULL && pure->type == MT_JSON_OBJECT) {
        angles = mt_json_get(pure, "angles_deg");
        if (angles != NULL && angles->type == MT_JSON_ARRAY && angles->as.array.count >= 3U) {
            if (!mt_append_clone(out, "roll", angles->as.array.items[0]) ||
                !mt_append_clone(out, "pitch", angles->as.array.items[1]) ||
                !mt_append_clone(out, "heading", angles->as.array.items[2])) { mt_json_free(out); return NULL; }
        }
    }
    return out;
}

static MtRxResult mt_imu_process(ImuMulticastReceiver *r, const unsigned char *data, size_t length)
{
    MtJson *payload = NULL, *body, *topics, *new_topics, *new_payload, *topic_name;
    char *topic = mt_parse_topic(data, length, &payload), *key = NULL;
    MtJson *v;
    if (payload == NULL || payload->type != MT_JSON_OBJECT) { free(topic); mt_json_free(payload); return MT_RX_PARSE_ERROR; }
    v = mt_json_get(payload, "body"); body = v != NULL && v->type == MT_JSON_OBJECT ? v : payload;
    if (topic != NULL && topic[0] != '\0') key = mt_topic_leaf(topic);
    else {
        topic_name = mt_json_get(payload, "topic");
        if (topic_name != NULL && topic_name->type != MT_JSON_NULL) {
            char *text = mt_value_text(topic_name);
            key = mt_topic_leaf(text); free(text);
        }
    }
    /* Read-modify-write of the accumulated topic map must be atomic w.r.t.
     * other writers (receive thread vs mt_imu_process_datagram) and readers:
     * hold the mutex for the whole merge, as the Python reference does. */
    mt_lock(&r->base.mutex);
    topics = mt_topics_map(r->payload);
    new_topics = mt_json_clone(topics);
    if (new_topics == NULL) new_topics = mt_json_object();
    if (new_topics == NULL) {
        mt_unlock(&r->base.mutex); free(topic); free(key); mt_json_free(payload); return MT_RX_IGNORED;
    }
    if (key != NULL && key[0] != '\0') {
        MtJson *body_copy = mt_json_clone(body);
        if (body_copy == NULL || !mt_json_set(new_topics, key, body_copy)) {
            mt_unlock(&r->base.mutex);
            mt_json_free(body_copy); mt_json_free(new_topics); free(topic); free(key); mt_json_free(payload);
            return MT_RX_IGNORED;
        }
    }
    new_payload = mt_imu_build_payload(new_topics, key);
    mt_json_free(new_topics);
    if (new_payload != NULL) {
        mt_json_free(r->payload); r->payload = new_payload; r->updated_ms = mt_wall_ms();
    }
    mt_unlock(&r->base.mutex);
    free(topic); free(key); mt_json_free(payload);
    return new_payload != NULL ? MT_RX_ACCEPTED : MT_RX_IGNORED;
}

static void mt_imu_handle(ImuMulticastReceiver *r, const unsigned char *data, size_t length)
{
    MtRxResult result = mt_imu_process(r, data, length);
    mt_stats_record(&r->base, result, mt_wall_ms(), data, length);
}

void mt_imu_process_datagram(ImuMulticastReceiver *r, const unsigned char *data, size_t length)
{
    if (r != NULL && data != NULL && r->base.initialized) mt_imu_handle(r, data, length);
}

static MT_THREAD_RETURN mt_imu_loop(void *arg)
{
    ImuMulticastReceiver *r = (ImuMulticastReceiver *)arg;
    unsigned char buffer[MT_RECEIVE_BUFFER_SIZE];
    while (!mt_stopping(&r->base)) {
        size_t n = 0U;
        if (mt_diag_recv(&r->base, buffer, sizeof(buffer), &n)) mt_imu_handle(r, buffer, n);
    }
    return 0;
}

int mt_imu_init(ImuMulticastReceiver *r, const char *group, int port, const char *iface)
{
    MtJson *topics, *payload;
    if (r == NULL) return -1;
    memset(r, 0, sizeof(*r));
    if (!mt_base_init(&r->base, group == NULL ? MT_DEFAULT_IMU_GROUP : group, port, iface)) return -1;
    topics = mt_json_object(); payload = mt_json_object();
    if (topics == NULL || payload == NULL || !mt_json_set(payload, "topics", topics)) {
        mt_json_free(topics); mt_json_free(payload); mt_base_dispose(&r->base); return -1;
    }
    r->payload = payload;
    {
        char err[MT_STATS_ERROR_LEN];
        bool ok = mt_socket_create(&r->base, r->base.group_addr, r->base.port, r->base.iface, err, sizeof(err));
        mt_diag_init_socket(&r->base, ok, err);
        if (!ok) { mt_json_free(r->payload); r->payload = NULL; mt_base_dispose(&r->base); return -1; }
    }
    return 0;
}

int mt_imu_start(ImuMulticastReceiver *r)
{
    if (r == NULL) return -1;
    return mt_diag_start(&r->base, mt_imu_loop, r);
}

void mt_imu_stop(ImuMulticastReceiver *r)
{
    if (r == NULL) return;
    mt_diag_stop(&r->base);
}

MtJson *mt_imu_get_snapshot_ex(ImuMulticastReceiver *r, double *updated_ms_out)
{
    MtJson *out, *number_json;
    char number[64];
    double updated;
    if (updated_ms_out != NULL) *updated_ms_out = 0.0;
    if (r == NULL || !r->base.initialized) return NULL;
    mt_lock(&r->base.mutex);
    out = mt_json_clone(r->payload);
    updated = r->updated_ms;
    mt_unlock(&r->base.mutex);
    (void)snprintf(number, sizeof(number), "%.17g", updated);
    number_json = mt_json_number(number);
    if (out != NULL && !mt_json_set(out, "updated_ms", number_json)) {
        mt_json_free(number_json); mt_json_free(out); out = NULL;
    } else if (out == NULL) mt_json_free(number_json);
    if (updated_ms_out != NULL && out != NULL) *updated_ms_out = updated;
    return out;
}

MtJson *mt_imu_get_snapshot(ImuMulticastReceiver *r)
{
    return mt_imu_get_snapshot_ex(r, NULL);
}

void mt_imu_dispose(ImuMulticastReceiver *r)
{
    if (r == NULL) return;
    mt_imu_stop(r); mt_json_free(r->payload); r->payload = NULL; mt_base_dispose(&r->base);
}

bool mt_imu_is_fresh(ImuMulticastReceiver *r, int staleness_ms, bool has_now_ms, double now_ms)
{
    double updated;
    if (r == NULL || !r->base.initialized) return false;
    mt_lock(&r->base.mutex); updated = r->updated_ms; mt_unlock(&r->base.mutex);
    return mt_updated_ms_is_fresh(updated, staleness_ms, has_now_ms, now_ms);
}

void mt_imu_get_stats(ImuMulticastReceiver *r, MtReceiverStats *out)
{
    mt_diag_get_stats(r == NULL ? NULL : &r->base, out);
}

void mt_wcs_snapshot_init(WcsStatusSnapshot *s)
{
    if (s == NULL) return;
    memset(s, 0, sizeof(*s));
    s->system_condition = mt_trim_copy("UNKNOWN"); s->system_reason = mt_trim_copy("");
    s->control_slew_source = mt_trim_copy("NONE"); s->control_tracker_mode = mt_trim_copy("OFF");
    s->control_tracking_status = mt_trim_copy(""); s->control_tracker_profile = mt_trim_copy("");
    s->control_tracker_reason = mt_trim_copy("");
}

static bool mt_wcs_fresh(const WcsStatusSnapshot *s, double now_ms, int staleness_ms)
{
    return s != NULL && s->updated_ms > 0.0 && now_ms - s->updated_ms <= (double)staleness_ms;
}

bool mt_wcs_snapshot_is_fresh(const WcsStatusSnapshot *s, bool has_now_ms,
                              double now_ms, int staleness_ms)
{
    if (!has_now_ms) now_ms = mt_wall_ms();
    return mt_wcs_fresh(s, now_ms, staleness_ms);
}

static MtJson *mt_object_or_empty(const MtJson *v)
{
    return v != NULL && v->type == MT_JSON_OBJECT ? mt_json_clone(v) : mt_json_object();
}

static bool mt_wcs_process(WcsStatusMulticastReceiver *r, const unsigned char *data, size_t length)
{
    MtJson *payload = mt_parse_payload(data, length), *status, *body, *header, *v;
    MtJson *system, *control, *links, *axes;
    WcsStatusSnapshot next;
    char *topic, *tracker_mode, *tracking_status;
    bool b;
    static const char *const system_keys[] = {"system","status"};
    static const char *const control_keys[] = {"control","tracking","tracker"};
    static const char *const links_keys[] = {"links","link_status","linkStatus"};
    static const char *const axes_keys[] = {"axes","axis_status","axisStatus"};
    static const char *const tracker_mode_keys[] = {"tracker_mode","tracking_status","trackerStatus","status"};
    static const char *const tracking_keys[] = {"tracking_status","tracker_status","status"};
    if (payload == NULL || payload->type != MT_JSON_OBJECT) { mt_json_free(payload); return false; }
    body = mt_json_get(payload, "body");
    status = payload;
    if (body != NULL && body->type == MT_JSON_OBJECT) {
        MtJson *body_header = mt_json_get(body, "header"), *body_control = mt_json_get(body, "control");
        if ((body_header != NULL && body_header->type == MT_JSON_OBJECT) ||
            (body_control != NULL && body_control->type == MT_JSON_OBJECT)) status = body;
    }
    header = mt_json_get(status, "header");
    if (header == NULL || header->type != MT_JSON_OBJECT) { mt_json_free(payload); return false; }
    v = mt_json_get(header, "topic");
    if (mt_json_truthy(v)) {
        char *raw = mt_value_text(v); topic = raw == NULL ? NULL : mt_trim_copy(raw); free(raw);
    } else {
        v = mt_json_get(status, "topic");
        {
            char *raw = mt_json_truthy(v) ? mt_value_text(v) : mt_trim_copy("");
            topic = raw == NULL ? NULL : mt_trim_copy(raw); free(raw);
        }
    }
    if (topic == NULL) { mt_json_free(payload); return false; }
    {
        size_t i; for (i = 0U; topic[i] != '\0'; ++i) topic[i] = (char)toupper((unsigned char)topic[i]);
    }
    if (strcmp(topic, "WCSSTATUS") != 0) { free(topic); mt_json_free(payload); return false; }
    free(topic);
    system = mt_mapping(status, system_keys, 2U);
    control = mt_mapping(status, control_keys, 3U);
    links = mt_mapping(status, links_keys, 3U);
    axes = mt_mapping(status, axes_keys, 3U);
    tracker_mode = mt_text_keys(control, tracker_mode_keys, 4U, "OFF", false);
    tracking_status = mt_text_keys(control, tracking_keys, 3U, tracker_mode == NULL ? "" : tracker_mode, false);
    if (tracker_mode == NULL || tracking_status == NULL) {
        free(tracker_mode); free(tracking_status); mt_json_free(payload); return false;
    }
    mt_wcs_snapshot_init(&next);
    free(next.system_condition); next.system_condition = mt_text_keys(system, (const char *const[]){"condition","state"}, 2U, "UNKNOWN", true);
    free(next.system_reason); next.system_reason = mt_text_keys(system, (const char *const[]){"reason","message"}, 2U, "", false);
    free(next.control_slew_source); next.control_slew_source = mt_text_keys(control, (const char *const[]){"slew_source","source"}, 2U, "NONE", true);
    free(next.control_tracker_mode);
    {
        size_t i; for (i = 0U; tracker_mode[i] != '\0'; ++i) tracker_mode[i] = (char)toupper((unsigned char)tracker_mode[i]);
    }
    next.control_tracker_mode = tracker_mode;
    {
        size_t i; for (i = 0U; tracking_status[i] != '\0'; ++i) tracking_status[i] = (char)toupper((unsigned char)tracking_status[i]);
    }
    free(next.control_tracking_status); next.control_tracking_status = tracking_status;
    free(next.control_tracker_profile); next.control_tracker_profile = mt_text_keys(control, (const char *const[]){"tracker_profile","tracking_profile","profile"}, 3U, "", false);
    free(next.control_tracker_reason); next.control_tracker_reason = mt_text_keys(control, (const char *const[]){"tracker_reason","reason"}, 2U, "", false);
    v = mt_json_get(control, "tracker_enabled"); next.control_tracker_enabled = mt_maybe_bool(v, &b) ? b : false;
    v = mt_json_get(control, "motion_permitted"); next.control_motion_permitted = mt_maybe_bool(v, &b) ? b : false;
    v = mt_json_get(control, "estop_active"); next.control_estop_active = mt_maybe_bool(v, &b) ? b : false;
    next.links = mt_object_or_empty(links); next.axes = mt_object_or_empty(axes); next.payload = mt_json_clone(status);
    next.updated_ms = mt_wall_ms();
    if (next.system_condition == NULL || next.system_reason == NULL || next.control_slew_source == NULL ||
        next.control_tracker_mode == NULL || next.control_tracking_status == NULL ||
        next.control_tracker_profile == NULL || next.control_tracker_reason == NULL ||
        next.links == NULL || next.axes == NULL || next.payload == NULL) {
        mt_wcs_snapshot_free(&next); mt_json_free(payload); return false;
    }
    mt_lock(&r->base.mutex); mt_wcs_snapshot_free(&r->snapshot); r->snapshot = next; mt_unlock(&r->base.mutex);
    mt_json_free(payload); return true;
}

void mt_wcs_process_datagram(WcsStatusMulticastReceiver *r, const unsigned char *data, size_t length)
{
    if (r != NULL && data != NULL) (void)mt_wcs_process(r, data, length);
}

static MT_THREAD_RETURN mt_wcs_loop(void *arg)
{
    WcsStatusMulticastReceiver *r = (WcsStatusMulticastReceiver *)arg;
    unsigned char buffer[MT_RECEIVE_BUFFER_SIZE];
    while (!mt_stopping(&r->base)) {
        size_t n = 0U;
        if (r->base.socket_fd == MT_INVALID_SOCKET) { mt_sleep_ms(50U); continue; }
        if (mt_recv(&r->base, buffer, sizeof(buffer), &n)) (void)mt_wcs_process(r, buffer, n);
    }
    return 0;
}

int mt_wcs_init(WcsStatusMulticastReceiver *r, const char *group, int port,
                const char *iface, int staleness_ms)
{
    if (r == NULL) return -1;
    memset(r, 0, sizeof(*r));
    if (!mt_base_init(&r->base, group == NULL ? MT_DEFAULT_WCS_GROUP : group, port, iface)) return -1;
    r->staleness_ms = staleness_ms < 1 ? 1 : staleness_ms;
    mt_wcs_snapshot_init(&r->snapshot);
    if (r->snapshot.system_condition == NULL || r->snapshot.system_reason == NULL ||
        r->snapshot.control_slew_source == NULL || r->snapshot.control_tracker_mode == NULL ||
        r->snapshot.control_tracking_status == NULL || r->snapshot.control_tracker_profile == NULL ||
        r->snapshot.control_tracker_reason == NULL) {
        mt_wcs_snapshot_free(&r->snapshot); mt_base_dispose(&r->base); return -1;
    }
    return 0;
}

int mt_wcs_start(WcsStatusMulticastReceiver *r)
{
    if (r == NULL) return -1;
    if (r->base.thread_valid) return 0;
    mt_set_stopping(&r->base, false);
    if (r->base.socket_fd == MT_INVALID_SOCKET &&
        !mt_socket_create(&r->base, r->base.group_addr, r->base.port, r->base.iface, NULL, 0U)) return -1;
    return mt_thread_start(&r->base, mt_wcs_loop, r) ? 0 : -1;
}

void mt_wcs_stop(WcsStatusMulticastReceiver *r)
{
    if (r == NULL) return;
    mt_set_stopping(&r->base, true); mt_thread_join(&r->base);
    if (r->base.socket_fd != MT_INVALID_SOCKET) { mt_close_socket(r->base.socket_fd); r->base.socket_fd = MT_INVALID_SOCKET; }
}

void mt_wcs_get_snapshot(WcsStatusMulticastReceiver *r, WcsStatusSnapshot *out)
{
    if (r == NULL || out == NULL) return;
    memset(out, 0, sizeof(*out)); mt_lock(&r->base.mutex);
    out->system_condition = mt_trim_copy(r->snapshot.system_condition == NULL ? "UNKNOWN" : r->snapshot.system_condition);
    out->system_reason = mt_trim_copy(r->snapshot.system_reason == NULL ? "" : r->snapshot.system_reason);
    out->control_slew_source = mt_trim_copy(r->snapshot.control_slew_source == NULL ? "NONE" : r->snapshot.control_slew_source);
    out->control_tracker_mode = mt_trim_copy(r->snapshot.control_tracker_mode == NULL ? "OFF" : r->snapshot.control_tracker_mode);
    out->control_tracking_status = mt_trim_copy(r->snapshot.control_tracking_status == NULL ? "" : r->snapshot.control_tracking_status);
    out->control_tracker_profile = mt_trim_copy(r->snapshot.control_tracker_profile == NULL ? "" : r->snapshot.control_tracker_profile);
    out->control_tracker_enabled = r->snapshot.control_tracker_enabled;
    out->control_tracker_reason = mt_trim_copy(r->snapshot.control_tracker_reason == NULL ? "" : r->snapshot.control_tracker_reason);
    out->control_motion_permitted = r->snapshot.control_motion_permitted;
    out->control_estop_active = r->snapshot.control_estop_active;
    out->links = mt_object_or_empty(r->snapshot.links); out->axes = mt_object_or_empty(r->snapshot.axes);
    out->payload = mt_object_or_empty(r->snapshot.payload); out->updated_ms = r->snapshot.updated_ms;
    mt_unlock(&r->base.mutex);
}

bool mt_wcs_is_link_ok(WcsStatusMulticastReceiver *r, bool has_now_ms, double now_ms)
{
    bool result;
    if (r == NULL) return false;
    mt_lock(&r->base.mutex);
    result = mt_wcs_fresh(&r->snapshot, has_now_ms ? now_ms : mt_wall_ms(), r->staleness_ms);
    mt_unlock(&r->base.mutex); return result;
}

void mt_wcs_dispose(WcsStatusMulticastReceiver *r)
{
    if (r == NULL) return;
    mt_wcs_stop(r); mt_wcs_snapshot_free(&r->snapshot); mt_base_dispose(&r->base);
}

void mt_cce_snapshot_init(CceStatusSnapshot *s)
{
    if (s == NULL) return;
    memset(s, 0, sizeof(*s));
    s->station_states = mt_json_object();
    s->selected_article_location = mt_trim_copy("NONE");
    s->selected_article_status = mt_trim_copy("NONE");
    s->fcs_requested_mode = mt_trim_copy("UNKNOWN");
    s->fcs_confirmed_mode = mt_trim_copy("UNKNOWN");
}

static bool mt_cce_fresh(const CceStatusSnapshot *s, double now_ms, int staleness_ms)
{
    return s != NULL && s->updated_ms > 0.0 && now_ms - s->updated_ms <= (double)staleness_ms;
}

bool mt_cce_snapshot_is_fresh(const CceStatusSnapshot *s, bool has_now_ms,
                              double now_ms, int staleness_ms)
{
    if (!has_now_ms) now_ms = mt_wall_ms();
    return mt_cce_fresh(s, now_ms, staleness_ms);
}

static MtJson *mt_extract_cce(const MtJson *payload, unsigned int depth)
{
    static const char *const keys[] = {"body","payload","message","data"};
    size_t i;
    MtJson *v;
    if (payload == NULL || payload->type != MT_JSON_OBJECT || depth > MT_MAX_JSON_DEPTH) return NULL;
    v = mt_json_get(payload, "cce");
    if (v != NULL && v->type == MT_JSON_OBJECT) return (MtJson *)payload;
    for (i = 0U; i < sizeof(keys)/sizeof(keys[0]); ++i) {
        v = mt_json_get(payload, keys[i]);
        if (v != NULL && v->type == MT_JSON_OBJECT) {
            MtJson *found = mt_extract_cce(v, depth + 1U);
            if (found != NULL) return found;
        }
    }
    return NULL;
}

static int mt_nonnegative_int(const MtJson *obj, const char *key)
{
    int64_t n;
    if (!mt_maybe_int64(mt_json_get(obj, key), &n) || n < 0) return 0;
    return n > INT_MAX ? INT_MAX : (int)n;
}

static MtJson *mt_cce_station_states(const MtJson *tier1, const MtJson *tier2)
{
    MtJson *out = mt_json_object();
    const MtJson *sources[2] = {tier1, tier2};
    size_t k, i;
    if (out == NULL) return NULL;
    for (k = 0U; k < 2U; ++k) {
        const MtJson *stations = mt_json_get(sources[k], "stations");
        if (stations == NULL || stations->type != MT_JSON_OBJECT) continue;
        for (i = 0U; i < stations->as.object.count; ++i) {
            MtJsonMember *m = &stations->as.object.items[i];
            char *key = mt_trim_copy(m->key), *value;
            MtJson *v;
            size_t j;
            if (key == NULL) { mt_json_free(out); return NULL; }
            for (j = 0U; key[j] != '\0'; ++j) key[j] = (char)toupper((unsigned char)key[j]);
            if (m->value != NULL && m->value->type == MT_JSON_STRING) {
                value = mt_trim_copy(m->value->as.text);
                if (value != NULL) for (j = 0U; value[j] != '\0'; ++j) value[j] = (char)toupper((unsigned char)value[j]);
            } else value = mt_trim_copy(mt_json_truthy(m->value) ? "AVL" : "NONE");
            v = value == NULL ? NULL : mt_json_string(value);
            free(value);
            if (v == NULL || !mt_json_set(out, key, v)) { free(key); mt_json_free(v); mt_json_free(out); return NULL; }
            free(key);
        }
    }
    return out;
}

static bool mt_cce_process_snapshot(CceStatusMulticastReceiver *r, const MtJson *payload, double now_ms)
{
    MtJson *cce = mt_json_get(payload, "cce"), *fcs = mt_json_get(payload, "fcs");
    MtJson *availability = mt_json_get(cce, "availability");
    MtJson *tier1 = mt_json_get(availability, "tier1"), *tier2 = mt_json_get(availability, "tier2");
    MtJson *t1l = mt_json_get(tier1, "left"), *t1r = mt_json_get(tier1, "right");
    MtJson *t2l = mt_json_get(tier2, "left"), *t2r = mt_json_get(tier2, "right");
    CceStatusSnapshot next;
    bool b;
    memset(&next, 0, sizeof(next));
    next.first_tier.left_bcu_count = mt_nonnegative_int(t1l, "bcus");
    next.first_tier.right_bcu_count = mt_nonnegative_int(t1r, "bcus");
    next.first_tier.left_article_count = mt_nonnegative_int(t1l, "articles");
    next.first_tier.right_article_count = mt_nonnegative_int(t1r, "articles");
    next.second_tier.left_bcu_count = mt_nonnegative_int(t2l, "bcus");
    next.second_tier.right_bcu_count = mt_nonnegative_int(t2r, "bcus");
    next.second_tier.left_article_count = mt_nonnegative_int(t2l, "articles");
    next.second_tier.right_article_count = mt_nonnegative_int(t2r, "articles");
    next.station_states = mt_cce_station_states(tier1, tier2);
    next.selected_article_location = mt_upper_or(cce, "selected_article_location", "NONE");
    next.selected_article_status = mt_upper_or(cce, "selected_article_status", "NONE");
    next.fcs_requested_mode = mt_upper_or(fcs, "requested_mode", "UNKNOWN");
    next.fcs_confirmed_mode = mt_upper_or(fcs, "confirmed_mode", "UNKNOWN");
    next.article_available = mt_maybe_bool(mt_json_get(cce, "article_available"), &b) && b;
    next.article_active = mt_maybe_bool(mt_json_get(cce, "article_active"), &b) && b;
    next.article_ready = mt_maybe_bool(mt_json_get(cce, "article_ready"), &b) && b;
    next.bcu_available = mt_maybe_bool(mt_json_get(cce, "bcu_available"), &b) && b;
    next.bcu_request = mt_maybe_bool(mt_json_get(cce, "bcu_request"), &b) && b;
    next.updated_ms = now_ms; next.payload = mt_json_clone(payload);
    if (next.station_states == NULL || next.selected_article_location == NULL ||
        next.selected_article_status == NULL || next.fcs_requested_mode == NULL ||
        next.fcs_confirmed_mode == NULL || next.payload == NULL) {
        mt_cce_snapshot_free(&next); return false;
    }
    mt_lock(&r->base.mutex); mt_cce_snapshot_free(&r->snapshot); r->snapshot = next; mt_unlock(&r->base.mutex);
    return true;
}

static bool mt_cce_process(CceStatusMulticastReceiver *r, const unsigned char *data, size_t length)
{
    MtJson *payload = mt_parse_payload(data, length), *snapshot;
    MtJson *event_v, *outer_event;
    char *event = NULL;
    bool result = false;
    if (payload == NULL || payload->type != MT_JSON_OBJECT) { mt_json_free(payload); return false; }
    snapshot = mt_extract_cce(payload, 0U);
    if (snapshot != NULL) {
        event_v = mt_json_get(snapshot, "event");
        outer_event = mt_json_get(payload, "event");
        event = mt_value_text(mt_json_truthy(event_v) ? event_v : outer_event);
        if (event != NULL) {
            char *trimmed = mt_trim_copy(event);
            free(event); event = trimmed;
        }
        if (event != NULL) {
            size_t i; for (i = 0U; event[i] != '\0'; ++i) event[i] = (char)tolower((unsigned char)event[i]);
            if (strcmp(event, "state_snapshot") == 0 ||
                (mt_json_get(snapshot, "cce") != NULL && mt_json_get(snapshot, "cce")->type == MT_JSON_OBJECT))
                result = mt_cce_process_snapshot(r, snapshot, mt_wall_ms());
        }
    }
    free(event); mt_json_free(payload); return result;
}

void mt_cce_process_datagram(CceStatusMulticastReceiver *r, const unsigned char *data, size_t length)
{
    if (r != NULL && data != NULL) (void)mt_cce_process(r, data, length);
}

static MT_THREAD_RETURN mt_cce_loop(void *arg)
{
    CceStatusMulticastReceiver *r = (CceStatusMulticastReceiver *)arg;
    unsigned char buffer[MT_RECEIVE_BUFFER_SIZE];
    while (!mt_stopping(&r->base)) {
        size_t n = 0U;
        if (r->base.socket_fd == MT_INVALID_SOCKET) { mt_sleep_ms(50U); continue; }
        if (mt_recv(&r->base, buffer, sizeof(buffer), &n)) (void)mt_cce_process(r, buffer, n);
    }
    return 0;
}

int mt_cce_init(CceStatusMulticastReceiver *r, const char *group, int port,
                const char *iface, int staleness_ms)
{
    if (r == NULL) return -1;
    memset(r, 0, sizeof(*r));
    if (!mt_base_init(&r->base, group == NULL ? MT_DEFAULT_CCE_GROUP : group, port, iface)) return -1;
    r->staleness_ms = staleness_ms < 1 ? 1 : staleness_ms;
    mt_cce_snapshot_init(&r->snapshot);
    if (r->snapshot.station_states == NULL || r->snapshot.selected_article_location == NULL ||
        r->snapshot.selected_article_status == NULL || r->snapshot.fcs_requested_mode == NULL ||
        r->snapshot.fcs_confirmed_mode == NULL) {
        mt_cce_snapshot_free(&r->snapshot); mt_base_dispose(&r->base); return -1;
    }
    return 0;
}

int mt_cce_start(CceStatusMulticastReceiver *r)
{
    if (r == NULL) return -1;
    if (r->base.thread_valid) return 0;
    mt_set_stopping(&r->base, false);
    if (r->base.socket_fd == MT_INVALID_SOCKET &&
        !mt_socket_create(&r->base, r->base.group_addr, r->base.port, r->base.iface, NULL, 0U)) return -1;
    return mt_thread_start(&r->base, mt_cce_loop, r) ? 0 : -1;
}

void mt_cce_stop(CceStatusMulticastReceiver *r)
{
    if (r == NULL) return;
    mt_set_stopping(&r->base, true); mt_thread_join(&r->base);
    if (r->base.socket_fd != MT_INVALID_SOCKET) { mt_close_socket(r->base.socket_fd); r->base.socket_fd = MT_INVALID_SOCKET; }
}

void mt_cce_get_snapshot(CceStatusMulticastReceiver *r, CceStatusSnapshot *out)
{
    if (r == NULL || out == NULL) return;
    memset(out, 0, sizeof(*out)); mt_lock(&r->base.mutex);
    *out = r->snapshot;
    out->station_states = mt_object_or_empty(r->snapshot.station_states);
    out->payload = mt_object_or_empty(r->snapshot.payload);
    out->selected_article_location = mt_trim_copy(r->snapshot.selected_article_location == NULL ? "NONE" : r->snapshot.selected_article_location);
    out->selected_article_status = mt_trim_copy(r->snapshot.selected_article_status == NULL ? "NONE" : r->snapshot.selected_article_status);
    out->fcs_requested_mode = mt_trim_copy(r->snapshot.fcs_requested_mode == NULL ? "UNKNOWN" : r->snapshot.fcs_requested_mode);
    out->fcs_confirmed_mode = mt_trim_copy(r->snapshot.fcs_confirmed_mode == NULL ? "UNKNOWN" : r->snapshot.fcs_confirmed_mode);
    mt_unlock(&r->base.mutex);
}

bool mt_cce_is_link_ok(CceStatusMulticastReceiver *r, bool has_now_ms, double now_ms)
{
    bool result;
    if (r == NULL) return false;
    mt_lock(&r->base.mutex);
    result = mt_cce_fresh(&r->snapshot, has_now_ms ? now_ms : mt_wall_ms(), r->staleness_ms);
    mt_unlock(&r->base.mutex); return result;
}

void mt_cce_dispose(CceStatusMulticastReceiver *r)
{
    if (r == NULL) return;
    mt_cce_stop(r); mt_cce_snapshot_free(&r->snapshot); mt_base_dispose(&r->base);
}

void mt_cce_tier_as_json(const CceTierAvailability *tier, char *buffer, size_t capacity)
{
    if (tier == NULL || buffer == NULL || capacity == 0U) return;
    (void)snprintf(buffer, capacity,
        "{\"left_bcu_count\":%d,\"right_bcu_count\":%d,\"left_article_count\":%d,\"right_article_count\":%d}",
        tier->left_bcu_count, tier->right_bcu_count, tier->left_article_count, tier->right_article_count);
}

/* ---- public diagnostics helpers ------------------------------------------ */

double mt_now_ms(void)
{
    return mt_wall_ms();
}

double mt_monotonic_ms(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0.0;
    return (double)now.tv_sec * 1000.0 + (double)now.tv_nsec / 1000000.0;
}

bool mt_updated_ms_is_fresh(double updated_ms, int staleness_ms, bool has_now_ms, double now_ms)
{
    if (!(updated_ms > 0.0)) return false;
    if (staleness_ms <= 0) staleness_ms = MT_DEFAULT_DIAG_STALENESS_MS;
    if (!has_now_ms) now_ms = mt_wall_ms();
    return now_ms - updated_ms <= (double)staleness_ms;
}

const MtJson *mt_json_object_get(const MtJson *obj, const char *key)
{
    return mt_json_get(obj, key);
}

bool mt_json_as_double(const MtJson *v, double *out)
{
    double d;
    if (out == NULL || !mt_maybe_double(v, &d)) return false;
    *out = d;
    return true;
}
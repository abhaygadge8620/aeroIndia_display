/*
 * Native C implementation of modules/panel_io.py.
 *
 * Build as C11 on Linux and link with pthreads.
 * The API is deliberately kept in this source file as requested.
 */

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include "panel_io.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <time.h>
#include <stdatomic.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define PANEL_INVALID_SOCKET (-1)
#define panel_close_socket close

#define DEFAULT_PANEL_GROUP_ADDR "239.255.2.3"
#define DEFAULT_PANEL_PORT 50103
#define DEFAULT_PANEL_STALENESS_MS 1500
#define PANEL_RX_BUFFER_SIZE 65535U

static int64_t panel_now_ms(void);

static void panel_lock(PanelIoController *controller)
{
    (void)pthread_mutex_lock(&controller->lock);
}

static void panel_unlock(PanelIoController *controller)
{
    (void)pthread_mutex_unlock(&controller->lock);
}

/* Thread-safe strerror for either the XSI or the GNU strerror_r flavour. */
static void panel_errno_text(int error_number, char *buffer, size_t capacity)
{
    if (buffer == NULL || capacity == 0U)
        return;
    buffer[0] = '\0';
#if defined(_GNU_SOURCE) && defined(__GLIBC__)
    {
        char *message = strerror_r(error_number, buffer, capacity);
        if (message != buffer)
            (void)snprintf(buffer, capacity, "%s", message);
    }
#else
    if (strerror_r(error_number, buffer, capacity) != 0)
        (void)snprintf(buffer, capacity, "errno %d", error_number);
#endif
}

/*
 * Record an error.  `error` keeps its historical meaning (last API error);
 * `last_error` plus its timestamp are the diagnostics copy.  Both are
 * written under the lock once the mutex exists, because the receive
 * thread may record errors concurrently with API callers.
 */
static void panel_set_error(PanelIoController *controller, const char *message)
{
    const char *text = message == NULL ? "unknown error" : message;
    if (controller == NULL)
        return;
    if (!controller->lock_initialized)
    {
        (void)snprintf(controller->error, sizeof(controller->error), "%s",
                       text);
        return;
    }
    panel_lock(controller);
    (void)snprintf(controller->error, sizeof(controller->error), "%s", text);
    (void)snprintf(controller->last_error, sizeof(controller->last_error),
                   "%s", text);
    controller->last_error_time_ms = panel_now_ms();
    controller->has_last_error_time_ms = true;
    panel_unlock(controller);
}

/* Record `message: strerror(error_number)`. */
static void panel_set_errno_error(PanelIoController *controller,
                                  const char *message, int error_number)
{
    char reason[128];
    char combined[256];
    panel_errno_text(error_number, reason, sizeof(reason));
    (void)snprintf(combined, sizeof(combined), "%s: %s (errno %d)",
                   message == NULL ? "error" : message, reason, error_number);
    panel_set_error(controller, combined);
}

static void panel_sleep_ms(unsigned int milliseconds)
{
    struct timespec delay;
    delay.tv_sec = (time_t)(milliseconds / 1000U);
    delay.tv_nsec = (long)(milliseconds % 1000U) * 1000000L;
    while (nanosleep(&delay, &delay) != 0 && errno == EINTR)
        ;
}

static int64_t panel_monotonic_ms(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return 0;
    return (int64_t)now.tv_sec * 1000LL + now.tv_nsec / 1000000LL;
}

static int64_t panel_now_ms(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_REALTIME, &now) != 0)
        return 0;
    return (int64_t)now.tv_sec * 1000LL + now.tv_nsec / 1000000LL;
}

static bool panel_copy_string(char **target, const char *source)
{
    size_t length;
    char *copy;
    if (target == NULL || source == NULL)
        return false;
    length = strlen(source) + 1U;
    copy = (char *)malloc(length);
    if (copy == NULL)
        return false;
    memcpy(copy, source, length);
    *target = copy;
    return true;
}

static void panel_states_free(PanelElementState *states, size_t count)
{
    size_t index;
    for (index = 0U; index < count; ++index)
    {
        free(states[index].name);
        free(states[index].key);
    }
    free(states);
}

static void panel_snapshot_clear_maps(PanelSnapshot *snapshot)
{
    if (snapshot == NULL)
        return;
    free(snapshot->description);
    snapshot->description = NULL;
    panel_states_free(snapshot->inputs_by_id, snapshot->inputs_by_id_count);
    panel_states_free(snapshot->inputs_by_name, snapshot->inputs_by_name_count);
    snapshot->inputs_by_id = NULL;
    snapshot->inputs_by_name = NULL;
    snapshot->inputs_by_id_count = 0U;
    snapshot->inputs_by_name_count = 0U;
}

static bool panel_states_copy(PanelElementState **destination,
                              size_t *destination_count,
                              const PanelElementState *source,
                              size_t source_count)
{
    PanelElementState *copy;
    size_t index;
    *destination = NULL;
    *destination_count = 0U;
    if (source_count == 0U)
        return true;
    if (source_count > SIZE_MAX / sizeof(*copy))
        return false;
    copy = (PanelElementState *)calloc(source_count, sizeof(*copy));
    if (copy == NULL)
        return false;
    for (index = 0U; index < source_count; ++index)
    {
        copy[index].id = source[index].id;
        copy[index].value = source[index].value;
        if (!panel_copy_string(&copy[index].name, source[index].name))
        {
            panel_states_free(copy, index);
            return false;
        }
        if (source[index].key != NULL &&
            !panel_copy_string(&copy[index].key, source[index].key))
        {
            panel_states_free(copy, index + 1U);
            return false;
        }
    }
    *destination = copy;
    *destination_count = source_count;
    return true;
}

static bool panel_state_set(PanelElementState **states, size_t *count,
                            int id, const char *name, const char *key,
                            int value, bool by_id)
{
    size_t index;
    char *copy = NULL;
    char *key_copy = NULL;
    if (!panel_copy_string(&copy, name))
        return false;
    if (key != NULL && !panel_copy_string(&key_copy, key))
    {
        free(copy);
        return false;
    }
    for (index = 0U; index < *count; ++index)
    {
        bool matches = by_id
            ? (*states)[index].id == id
            : (*states)[index].key != NULL &&
              strcmp((*states)[index].key, key) == 0;
        if (matches)
        {
            free((*states)[index].name);
            free((*states)[index].key);
            (*states)[index].name = copy;
            (*states)[index].key = key_copy;
            (*states)[index].id = id;
            (*states)[index].value = value;
            return true;
        }
    }
    if (*count == SIZE_MAX / sizeof(**states))
    {
        free(copy);
        free(key_copy);
        return false;
    }
    {
        PanelElementState *grown = (PanelElementState *)realloc(
            *states, (*count + 1U) * sizeof(**states));
        if (grown == NULL)
        {
            free(copy);
            free(key_copy);
            return false;
        }
        *states = grown;
        (*states)[*count].id = id;
        (*states)[*count].name = copy;
        (*states)[*count].key = key_copy;
        (*states)[*count].value = value;
        ++*count;
    }
    return true;
}

static bool panel_json_reserve(PanelJsonParser *parser)
{
    PanelJsonToken *grown;
    size_t capacity;
    if (parser->token_count < parser->token_capacity)
        return true;
    capacity = parser->token_capacity == 0U ? 128U :
               parser->token_capacity * 2U;
    if (capacity < parser->token_capacity ||
        capacity > SIZE_MAX / sizeof(*parser->tokens))
        return false;
    grown = (PanelJsonToken *)realloc(parser->tokens,
                                      capacity * sizeof(*parser->tokens));
    if (grown == NULL)
        return false;
    parser->tokens = grown;
    parser->token_capacity = capacity;
    return true;
}

static size_t panel_json_token(PanelJsonParser *parser, PanelJsonType type,
                               size_t start, size_t end)
{
    size_t index;
    if (!panel_json_reserve(parser))
        return SIZE_MAX;
    index = parser->token_count++;
    memset(&parser->tokens[index], 0, sizeof(parser->tokens[index]));
    parser->tokens[index].type = type;
    parser->tokens[index].start = start;
    parser->tokens[index].end = end;
    parser->tokens[index].first_child = SIZE_MAX;
    parser->tokens[index].next_sibling = SIZE_MAX;
    return index;
}

static void panel_json_space(PanelJsonParser *parser)
{
    while (parser->cursor < parser->length &&
           (parser->text[parser->cursor] == ' ' ||
            parser->text[parser->cursor] == '\t' ||
            parser->text[parser->cursor] == '\r' ||
            parser->text[parser->cursor] == '\n'))
        ++parser->cursor;
}

static bool panel_utf8_valid(const unsigned char *text, size_t length)
{
    size_t index = 0U;
    while (index < length)
    {
        unsigned char lead = text[index];
        if (lead <= 0x7fU)
        {
            ++index;
        }
        else if (lead >= 0xc2U && lead <= 0xdfU &&
                 index + 1U < length &&
                 text[index + 1U] >= 0x80U && text[index + 1U] <= 0xbfU)
            index += 2U;
        else if (lead == 0xe0U && index + 2U < length &&
                 text[index + 1U] >= 0xa0U && text[index + 1U] <= 0xbfU &&
                 text[index + 2U] >= 0x80U && text[index + 2U] <= 0xbfU)
            index += 3U;
        else if (((lead >= 0xe1U && lead <= 0xecU) ||
                  (lead >= 0xeeU && lead <= 0xefU)) &&
                 index + 2U < length &&
                 text[index + 1U] >= 0x80U && text[index + 1U] <= 0xbfU &&
                 text[index + 2U] >= 0x80U && text[index + 2U] <= 0xbfU)
            index += 3U;
        else if (lead == 0xedU && index + 2U < length &&
                 text[index + 1U] >= 0x80U && text[index + 1U] <= 0x9fU &&
                 text[index + 2U] >= 0x80U && text[index + 2U] <= 0xbfU)
            index += 3U;
        else if (lead == 0xf0U && index + 3U < length &&
                 text[index + 1U] >= 0x90U && text[index + 1U] <= 0xbfU &&
                 text[index + 2U] >= 0x80U && text[index + 2U] <= 0xbfU &&
                 text[index + 3U] >= 0x80U && text[index + 3U] <= 0xbfU)
            index += 4U;
        else if (lead >= 0xf1U && lead <= 0xf3U && index + 3U < length &&
                 text[index + 1U] >= 0x80U && text[index + 1U] <= 0xbfU &&
                 text[index + 2U] >= 0x80U && text[index + 2U] <= 0xbfU &&
                 text[index + 3U] >= 0x80U && text[index + 3U] <= 0xbfU)
            index += 4U;
        else if (lead == 0xf4U && index + 3U < length &&
                 text[index + 1U] >= 0x80U && text[index + 1U] <= 0x8fU &&
                 text[index + 2U] >= 0x80U && text[index + 2U] <= 0xbfU &&
                 text[index + 3U] >= 0x80U && text[index + 3U] <= 0xbfU)
            index += 4U;
        else
            return false;
    }
    return true;
}

static bool panel_json_string(PanelJsonParser *parser, size_t *start,
                              size_t *end)
{
    if (parser->cursor >= parser->length ||
        parser->text[parser->cursor] != '"')
        return false;
    ++parser->cursor;
    *start = parser->cursor;
    while (parser->cursor < parser->length)
    {
        unsigned char c = parser->text[parser->cursor++];
        if (c == '"')
        {
            *end = parser->cursor - 1U;
            return true;
        }
        if (c < 0x20U)
            return false;
        if (c == '\\')
        {
            if (parser->cursor >= parser->length)
                return false;
            c = parser->text[parser->cursor++];
            if (c == 'u')
            {
                unsigned int i;
                for (i = 0U; i < 4U; ++i)
                {
                    unsigned char h;
                    if (parser->cursor >= parser->length)
                        return false;
                    h = parser->text[parser->cursor++];
                    if (!isxdigit(h))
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

static size_t panel_json_value(PanelJsonParser *parser, unsigned int depth);

static bool panel_json_link_child(PanelJsonParser *parser, size_t parent,
                                  size_t child, size_t *last_child)
{
    if (child == SIZE_MAX)
        return false;
    if (parser->tokens[parent].first_child == SIZE_MAX)
        parser->tokens[parent].first_child = child;
    else
        parser->tokens[*last_child].next_sibling = child;
    *last_child = child;
    ++parser->tokens[parent].child_count;
    return true;
}

static size_t panel_json_value(PanelJsonParser *parser, unsigned int depth)
{
    size_t token;
    size_t last_child = SIZE_MAX;
    size_t start;
    size_t end;
    unsigned char c;
    if (depth > 128U)
        return SIZE_MAX;
    panel_json_space(parser);
    if (parser->cursor >= parser->length)
        return SIZE_MAX;
    c = parser->text[parser->cursor];
    if (c == '{' || c == '[')
    {
        PanelJsonType type = c == '{' ? PANEL_JSON_OBJECT : PANEL_JSON_ARRAY;
        unsigned char close = c == '{' ? '}' : ']';
        ++parser->cursor;
        token = panel_json_token(parser, type, parser->cursor - 1U, 0U);
        if (token == SIZE_MAX)
            return SIZE_MAX;
        panel_json_space(parser);
        if (parser->cursor < parser->length &&
            parser->text[parser->cursor] == close)
        {
            ++parser->cursor;
            parser->tokens[token].end = parser->cursor;
            return token;
        }
        for (;;)
        {
            size_t child;
            if (type == PANEL_JSON_OBJECT)
            {
                size_t key_start;
                size_t key_end;
                size_t key_token;
                if (!panel_json_string(parser, &key_start, &key_end))
                    return SIZE_MAX;
                key_token = panel_json_token(parser, PANEL_JSON_STRING,
                                             key_start, key_end);
                if (key_token == SIZE_MAX)
                    return SIZE_MAX;
                if (!panel_json_link_child(parser, token, key_token,
                                           &last_child))
                    return SIZE_MAX;
                panel_json_space(parser);
                if (parser->cursor >= parser->length ||
                    parser->text[parser->cursor++] != ':')
                    return SIZE_MAX;
                child = panel_json_value(parser, depth + 1U);
            }
            else
                child = panel_json_value(parser, depth + 1U);
            if (child == SIZE_MAX ||
                !panel_json_link_child(parser, token, child, &last_child))
                return SIZE_MAX;
            panel_json_space(parser);
            if (parser->cursor >= parser->length)
                return SIZE_MAX;
            if (parser->text[parser->cursor] == close)
            {
                ++parser->cursor;
                parser->tokens[token].end = parser->cursor;
                return token;
            }
            if (parser->text[parser->cursor++] != ',')
                return SIZE_MAX;
            panel_json_space(parser);
        }
    }
    if (c == '"')
    {
        if (!panel_json_string(parser, &start, &end))
            return SIZE_MAX;
        return panel_json_token(parser, PANEL_JSON_STRING, start, end);
    }
    if (c == 't' && parser->length - parser->cursor >= 4U &&
        memcmp(parser->text + parser->cursor, "true", 4U) == 0)
    {
        start = parser->cursor;
        parser->cursor += 4U;
        return panel_json_token(parser, PANEL_JSON_TRUE, start, parser->cursor);
    }
    if (c == 'f' && parser->length - parser->cursor >= 5U &&
        memcmp(parser->text + parser->cursor, "false", 5U) == 0)
    {
        start = parser->cursor;
        parser->cursor += 5U;
        return panel_json_token(parser, PANEL_JSON_FALSE, start, parser->cursor);
    }
    if (c == 'n' && parser->length - parser->cursor >= 4U &&
        memcmp(parser->text + parser->cursor, "null", 4U) == 0)
    {
        start = parser->cursor;
        parser->cursor += 4U;
        return panel_json_token(parser, PANEL_JSON_NULL, start, parser->cursor);
    }
    start = parser->cursor;
    if (c == '-')
        ++parser->cursor;
    if (parser->cursor >= parser->length)
        return SIZE_MAX;
    /* Python json.loads also accepts NaN, Infinity and -Infinity; the
     * token is a number that panel_json_to_int rejects as an id/value. */
    {
        static const char *const special[] = {"NaN", "Infinity"};
        for (size_t i = 0U; i < 2U; ++i)
        {
            size_t n = strlen(special[i]);
            if ((c != '-' || i == 1U) &&
                parser->length - parser->cursor >= n &&
                memcmp(parser->text + parser->cursor, special[i], n) == 0)
            {
                parser->cursor += n;
                return panel_json_token(parser, PANEL_JSON_NUMBER, start,
                                        parser->cursor);
            }
        }
    }
    if (parser->text[parser->cursor] == '0')
        ++parser->cursor;
    else if (parser->text[parser->cursor] >= '1' &&
             parser->text[parser->cursor] <= '9')
    {
        do
        {
            ++parser->cursor;
        } while (parser->cursor < parser->length &&
                 isdigit(parser->text[parser->cursor]));
    }
    else
        return SIZE_MAX;
    if (parser->cursor < parser->length &&
        parser->text[parser->cursor] == '.')
    {
        ++parser->cursor;
        if (parser->cursor >= parser->length ||
            !isdigit(parser->text[parser->cursor]))
            return SIZE_MAX;
        while (parser->cursor < parser->length &&
               isdigit(parser->text[parser->cursor]))
            ++parser->cursor;
    }
    if (parser->cursor < parser->length &&
        (parser->text[parser->cursor] == 'e' ||
         parser->text[parser->cursor] == 'E'))
    {
        ++parser->cursor;
        if (parser->cursor < parser->length &&
            (parser->text[parser->cursor] == '+' ||
             parser->text[parser->cursor] == '-'))
            ++parser->cursor;
        if (parser->cursor >= parser->length ||
            !isdigit(parser->text[parser->cursor]))
            return SIZE_MAX;
        while (parser->cursor < parser->length &&
               isdigit(parser->text[parser->cursor]))
            ++parser->cursor;
    }
    end = parser->cursor;
    return panel_json_token(parser, PANEL_JSON_NUMBER, start, end);
}

static bool panel_json_parse(const unsigned char *text, size_t length,
                             PanelJsonParser *parser, size_t *root)
{
    memset(parser, 0, sizeof(*parser));
    parser->text = text;
    parser->length = length;
    if (text == NULL || !panel_utf8_valid(text, length))
        return false;
    *root = panel_json_value(parser, 0U);
    panel_json_space(parser);
    return *root != SIZE_MAX && parser->cursor == parser->length &&
           parser->tokens[*root].type == PANEL_JSON_OBJECT;
}

static char *panel_json_decode_string(const PanelJsonParser *parser,
                                      size_t token);

static size_t panel_json_object_get(const PanelJsonParser *parser,
                                    size_t object, const char *key)
{
    size_t token;
    size_t found = SIZE_MAX;
    if (object >= parser->token_count ||
        parser->tokens[object].type != PANEL_JSON_OBJECT)
        return SIZE_MAX;
    token = parser->tokens[object].first_child;
    while (token != SIZE_MAX)
    {
        size_t value = parser->tokens[token].next_sibling;
        char *decoded_key;
        if (value == SIZE_MAX)
            break;
        decoded_key = panel_json_decode_string(parser, token);
        if (decoded_key == NULL)
            return SIZE_MAX;
        if (strcmp(decoded_key, key) == 0)
            found = value;
        free(decoded_key);
        token = parser->tokens[value].next_sibling;
    }
    return found;
}

static bool panel_json_to_int(const PanelJsonParser *parser, size_t token,
                              int *number)
{
    char *text;
    size_t length;
    char *end;
    long value;
    bool valid = false;
    if (token >= parser->token_count)
        return false;
    if (parser->tokens[token].type == PANEL_JSON_TRUE)
    {
        *number = 1;
        return true;
    }
    if (parser->tokens[token].type == PANEL_JSON_FALSE ||
        parser->tokens[token].type == PANEL_JSON_NULL)
    {
        if (parser->tokens[token].type == PANEL_JSON_FALSE)
        {
            *number = 0;
            return true;
        }
        return false;
    }
    if (parser->tokens[token].type != PANEL_JSON_STRING &&
        parser->tokens[token].type != PANEL_JSON_NUMBER)
        return false;
    length = parser->tokens[token].end - parser->tokens[token].start;
    if (length == 0U || length == SIZE_MAX)
        return false;
    text = (char *)malloc(length + 1U);
    if (text == NULL)
        return false;
    memcpy(text, parser->text + parser->tokens[token].start, length);
    text[length] = '\0';
    if (parser->tokens[token].type == PANEL_JSON_STRING)
    {
        char *first = text;
        size_t text_length;
        while (*first != '\0' && isspace((unsigned char)*first))
            ++first;
        memmove(text, first, strlen(first) + 1U);
        text_length = strlen(text);
        while (text_length > 0U &&
               isspace((unsigned char)text[text_length - 1U]))
            text[--text_length] = '\0';
        if (text_length == 0U)
            goto done;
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
                        goto done;
                }
                else
                    *write++ = *read;
                ++read;
            }
            *write = '\0';
        }
    }
    errno = 0;
    if (parser->tokens[token].type == PANEL_JSON_NUMBER &&
        strpbrk(text, ".eE") != NULL)
    {
        double floating = strtod(text, &end);
        double integral = trunc(floating);
        if (errno != 0 || end == text || *end != '\0' ||
            !isfinite(floating) || integral < (double)INT_MIN ||
            integral > (double)INT_MAX)
            goto done;
        *number = (int)integral;
        valid = true;
        goto done;
    }
    value = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' ||
        value < INT_MIN || value > INT_MAX)
        goto done;
    *number = (int)value;
    valid = true;
done:
    free(text);
    return valid;
}

static char *panel_json_decode_string(const PanelJsonParser *parser,
                                      size_t token)
{
    size_t start;
    size_t end;
    size_t input;
    size_t output = 0U;
    size_t capacity;
    char *decoded;
    if (token >= parser->token_count ||
        parser->tokens[token].type != PANEL_JSON_STRING)
        return NULL;
    start = parser->tokens[token].start;
    end = parser->tokens[token].end;
    capacity = end - start + 1U;
    decoded = (char *)malloc(capacity);
    if (decoded == NULL)
        return NULL;
    for (input = start; input < end; ++input)
    {
        unsigned char c = parser->text[input];
        if (c == '\\' && input + 1U < end)
        {
            ++input;
            c = parser->text[input];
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
                    unsigned int codepoint = 0U;
                    size_t digit;
                    bool valid = true;
                    for (digit = 1U; digit <= 4U; ++digit)
                    {
                        unsigned char hex = parser->text[input + digit];
                        codepoint <<= 4U;
                        if (hex >= '0' && hex <= '9')
                            codepoint |= (unsigned int)(hex - '0');
                        else if (hex >= 'a' && hex <= 'f')
                            codepoint |= (unsigned int)(hex - 'a' + 10);
                        else if (hex >= 'A' && hex <= 'F')
                            codepoint |= (unsigned int)(hex - 'A' + 10);
                        else
                        {
                            valid = false;
                            break;
                        }
                    }
                    input += 4U;
                    if (valid && codepoint >= 0xd800U &&
                        codepoint <= 0xdbffU && input + 6U < end &&
                        parser->text[input + 1U] == '\\' &&
                        parser->text[input + 2U] == 'u')
                    {
                        unsigned int low = 0U;
                        for (digit = 3U; digit <= 6U; ++digit)
                        {
                            unsigned char hex = parser->text[input + digit];
                            low <<= 4U;
                            if (hex >= '0' && hex <= '9')
                                low |= (unsigned int)(hex - '0');
                            else if (hex >= 'a' && hex <= 'f')
                                low |= (unsigned int)(hex - 'a' + 10);
                            else if (hex >= 'A' && hex <= 'F')
                                low |= (unsigned int)(hex - 'A' + 10);
                            else
                            {
                                valid = false;
                                break;
                            }
                        }
                        if (valid && low >= 0xdc00U && low <= 0xdfffU)
                        {
                            codepoint = 0x10000U +
                                ((codepoint - 0xd800U) << 10U) +
                                (low - 0xdc00U);
                            input += 6U;
                        }
                    }
                    if (!valid || (codepoint >= 0xd800U &&
                                   codepoint <= 0xdfffU))
                        codepoint = 0xfffdU;
                    if (codepoint <= 0x7fU)
                        decoded[output++] = (char)codepoint;
                    else if (codepoint <= 0x7ffU)
                    {
                        decoded[output++] = (char)(0xc0U | (codepoint >> 6U));
                        decoded[output++] = (char)(0x80U |
                                                   (codepoint & 0x3fU));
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
                else
                    decoded[output++] = '?';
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

static void panel_upper_strip(char *text)
{
    size_t length;
    size_t start = 0U;
    size_t index;
    if (text == NULL)
        return;
    length = strlen(text);
    while (start < length && isspace((unsigned char)text[start]))
        ++start;
    while (length > start && isspace((unsigned char)text[length - 1U]))
        --length;
    if (start != 0U)
        memmove(text, text + start, length - start);
    text[length - start] = '\0';
    for (index = 0U; text[index] != '\0'; ++index)
        text[index] = (char)toupper((unsigned char)text[index]);
}

static void panel_strip(char *text)
{
    size_t length;
    size_t start = 0U;
    if (text == NULL)
        return;
    length = strlen(text);
    while (start < length && isspace((unsigned char)text[start]))
        ++start;
    while (length > start && isspace((unsigned char)text[length - 1U]))
        --length;
    if (start != 0U)
        memmove(text, text + start, length - start);
    text[length - start] = '\0';
}

static bool panel_extract_section(const PanelJsonParser *parser,
                                  size_t root, const char *section_name,
                                  PanelElementState **by_id,
                                  size_t *by_id_count,
                                  PanelElementState **by_name,
                                  size_t *by_name_count)
{
    size_t section = panel_json_object_get(parser, root, section_name);
    size_t item_name;
    if (section == SIZE_MAX ||
        parser->tokens[section].type != PANEL_JSON_OBJECT)
        return true;
    item_name = parser->tokens[section].first_child;
    while (item_name != SIZE_MAX)
    {
        size_t item = parser->tokens[item_name].next_sibling;
        size_t id_token;
        size_t value_token;
        int id;
        int value = 0;
        char *name;
        char *normalized;
        if (item == SIZE_MAX)
            break;
        if (parser->tokens[item].type == PANEL_JSON_OBJECT)
        {
            id_token = panel_json_object_get(parser, item, "id");
            value_token = panel_json_object_get(parser, item, "value");
            if (id_token != SIZE_MAX &&
                panel_json_to_int(parser, id_token, &id))
            {
                bool value_is_false = value_token == SIZE_MAX ||
                    parser->tokens[value_token].type == PANEL_JSON_NULL ||
                    parser->tokens[value_token].type == PANEL_JSON_FALSE ||
                    (parser->tokens[value_token].type == PANEL_JSON_STRING &&
                     parser->tokens[value_token].start ==
                     parser->tokens[value_token].end) ||
                    (parser->tokens[value_token].type == PANEL_JSON_ARRAY &&
                     parser->tokens[value_token].child_count == 0U) ||
                    (parser->tokens[value_token].type == PANEL_JSON_OBJECT &&
                     parser->tokens[value_token].child_count == 0U);
                if (!value_is_false &&
                    !panel_json_to_int(parser, value_token, &value))
                {
                    item_name = parser->tokens[item].next_sibling;
                    continue;
                }
                name = panel_json_decode_string(parser, item_name);
                if (name == NULL)
                    return false;
                normalized = (char *)malloc(strlen(name) + 1U);
                if (normalized == NULL)
                {
                    free(name);
                    return false;
                }
                memcpy(normalized, name, strlen(name) + 1U);
                panel_upper_strip(normalized);
                if (!panel_state_set(by_id, by_id_count, id, name, NULL,
                                     value, true) ||
                    !panel_state_set(by_name, by_name_count, id, name,
                                     normalized, value, false))
                {
                    free(name);
                    free(normalized);
                    return false;
                }
                free(name);
                free(normalized);
            }
        }
        item_name = parser->tokens[item].next_sibling;
    }
    return true;
}

/*
 * Parse one datagram and, when it is a button_led_snapshot, atomically
 * replace the input maps.  Counters are updated under the same lock
 * acquisition that publishes the result so stats and state agree.
 */
static PanelIoIngestResult panel_parse_snapshot(PanelIoController *controller,
                                                const unsigned char *data,
                                                size_t length)
{
    PanelJsonParser parser;
    size_t root;
    size_t token;
    char *channel = NULL;
    char *type = NULL;
    PanelElementState *by_id = NULL;
    PanelElementState *by_name = NULL;
    size_t by_id_count = 0U;
    size_t by_name_count = 0U;
    PanelIoIngestResult outcome = PANEL_IO_INGEST_PARSE_ERROR;
    if (!panel_json_parse(data, length, &parser, &root))
        goto done;
    outcome = PANEL_IO_INGEST_IGNORED;
    token = panel_json_object_get(&parser, root, "channel");
    if (token != SIZE_MAX)
    {
        if (parser.tokens[token].type == PANEL_JSON_STRING)
            channel = panel_json_decode_string(&parser, token);
        else if (parser.tokens[token].type != PANEL_JSON_NULL &&
                 parser.tokens[token].type != PANEL_JSON_FALSE)
            channel = panel_json_decode_string(&parser, token);
    }
    token = panel_json_object_get(&parser, root, "type");
    if (token != SIZE_MAX && parser.tokens[token].type == PANEL_JSON_STRING)
        type = panel_json_decode_string(&parser, token);
    panel_strip(channel);
    panel_strip(type);
    if (channel == NULL || type == NULL ||
        strcmp(channel, "button_led") != 0 ||
        strcmp(type, "button_led_snapshot") != 0)
        goto done;
    if (!panel_extract_section(&parser, root, "buttons",
                               &by_id, &by_id_count,
                               &by_name, &by_name_count) ||
        !panel_extract_section(&parser, root, "switches",
                               &by_id, &by_id_count,
                               &by_name, &by_name_count) ||
        !panel_extract_section(&parser, root, "knobs",
                               &by_id, &by_id_count,
                               &by_name, &by_name_count))
    {
        outcome = PANEL_IO_INGEST_NO_MEMORY;
        goto done;
    }
    panel_lock(controller);
    panel_states_free(controller->inputs_by_id,
                      controller->inputs_by_id_count);
    panel_states_free(controller->inputs_by_name,
                      controller->inputs_by_name_count);
    controller->inputs_by_id = by_id;
    controller->inputs_by_id_count = by_id_count;
    controller->inputs_by_name = by_name;
    controller->inputs_by_name_count = by_name_count;
    controller->last_rx_time_ms = panel_now_ms();
    controller->last_rx_monotonic_ms = panel_monotonic_ms();
    controller->has_last_rx_time_ms = true;
    ++controller->rx_datagrams;
    controller->rx_bytes += (uint64_t)length;
    ++controller->rx_snapshots;
    panel_unlock(controller);
    by_id = NULL;
    by_name = NULL;
    by_id_count = 0U;
    by_name_count = 0U;
    outcome = PANEL_IO_INGEST_ACCEPTED;
done:
    free(channel);
    free(type);
    panel_states_free(by_id, by_id_count);
    panel_states_free(by_name, by_name_count);
    free(parser.tokens);
    if (outcome != PANEL_IO_INGEST_ACCEPTED)
    {
        char message[128] = "";
        if (outcome == PANEL_IO_INGEST_PARSE_ERROR)
            (void)snprintf(message, sizeof(message),
                           "Malformed panel datagram (%zu bytes): not a "
                           "UTF-8 JSON object", length);
        else if (outcome == PANEL_IO_INGEST_NO_MEMORY)
            (void)snprintf(message, sizeof(message),
                           "Out of memory while applying panel snapshot");
        panel_lock(controller);
        ++controller->rx_datagrams;
        controller->rx_bytes += (uint64_t)length;
        if (outcome == PANEL_IO_INGEST_IGNORED)
            ++controller->rx_ignored;
        else
        {
            ++controller->rx_parse_errors;
            (void)snprintf(controller->last_error,
                           sizeof(controller->last_error), "%s", message);
            controller->last_error_time_ms = panel_now_ms();
            controller->has_last_error_time_ms = true;
        }
        panel_unlock(controller);
    }
    return outcome;
}

static bool panel_socket_startup(PanelIoController *controller)
{
    (void)controller;
    return true;
}

static void panel_socket_cleanup(PanelIoController *controller)
{
    (void)controller;
}

static bool panel_setup_sockets(PanelIoController *controller)
{
    struct sockaddr_in bind_address;
    struct ip_mreq membership;
    int reuse = 1;
    unsigned char ttl = 1U;
    if (controller->rx_sock == PANEL_INVALID_SOCKET)
    {
        controller->rx_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (controller->rx_sock == PANEL_INVALID_SOCKET)
        {
            panel_set_errno_error(controller,
                                  "Unable to create panel receive socket",
                                  errno);
            return false;
        }
        if (setsockopt(controller->rx_sock, SOL_SOCKET, SO_REUSEADDR,
                       (const char *)&reuse, sizeof(reuse)) != 0)
        {
            panel_set_errno_error(controller,
                                  "Unable to set panel SO_REUSEADDR", errno);
            return false;
        }
#ifdef SO_REUSEPORT
        (void)setsockopt(controller->rx_sock, SOL_SOCKET, SO_REUSEPORT,
                         (const char *)&reuse, sizeof(reuse));
#endif
        memset(&bind_address, 0, sizeof(bind_address));
        bind_address.sin_family = AF_INET;
        bind_address.sin_port = htons((uint16_t)controller->port);
        bind_address.sin_addr.s_addr = htonl(INADDR_ANY);
        if (bind(controller->rx_sock, (struct sockaddr *)&bind_address,
                 sizeof(bind_address)) != 0)
        {
            int bind_error = errno;
            if (inet_pton(AF_INET, controller->group_addr,
                          &bind_address.sin_addr) != 1 ||
                bind(controller->rx_sock, (struct sockaddr *)&bind_address,
                     sizeof(bind_address)) != 0)
            {
                panel_set_errno_error(controller,
                                      "Unable to bind panel receive socket",
                                      bind_error);
                return false;
            }
        }
        memset(&membership, 0, sizeof(membership));
        if (inet_pton(AF_INET, controller->group_addr,
                      &membership.imr_multiaddr) != 1 ||
            !IN_MULTICAST(ntohl(membership.imr_multiaddr.s_addr)))
        {
            panel_set_error(controller, "Invalid panel multicast group address");
            return false;
        }
        if (controller->iface[0] == '\0')
            membership.imr_interface.s_addr = htonl(INADDR_ANY);
        else if (inet_pton(AF_INET, controller->iface,
                           &membership.imr_interface) != 1)
        {
            panel_set_error(controller, "Invalid panel interface IPv4 address");
            return false;
        }
        if (setsockopt(controller->rx_sock, IPPROTO_IP, IP_ADD_MEMBERSHIP,
                       (const char *)&membership, sizeof(membership)) != 0)
        {
            int join_error = errno;
            /*
             * Fallback: the configured interface address may not exist on
             * this host (e.g. a development station).  Join on the
             * default interface instead and record why.
             */
            if (membership.imr_interface.s_addr != htonl(INADDR_ANY))
            {
                char message[200];
                membership.imr_interface.s_addr = htonl(INADDR_ANY);
                if (setsockopt(controller->rx_sock, IPPROTO_IP,
                               IP_ADD_MEMBERSHIP, (const char *)&membership,
                               sizeof(membership)) == 0)
                {
                    (void)snprintf(message, sizeof(message),
                                   "Panel multicast join on iface %s failed; "
                                   "joined on INADDR_ANY",
                                   controller->iface);
                    panel_set_errno_error(controller, message, join_error);
                    if (controller->lock_initialized)
                    {
                        panel_lock(controller);
                        controller->iface_join_fallback = true;
                        panel_unlock(controller);
                    }
                    join_error = 0;
                }
            }
            if (join_error != 0)
            {
                panel_set_errno_error(controller,
                                      "Unable to join panel multicast group",
                                      join_error);
                return false;
            }
        }
        {
            /* Bounded receive wait so stop() is observed within ~250 ms. */
            struct timeval timeout = {0, 250000};
            if (setsockopt(controller->rx_sock, SOL_SOCKET, SO_RCVTIMEO,
                           &timeout, sizeof(timeout)) != 0)
            {
                panel_set_errno_error(controller,
                                      "Unable to set panel receive timeout",
                                      errno);
                return false;
            }
        }
    }
    if (controller->tx_sock == PANEL_INVALID_SOCKET)
    {
        controller->tx_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (controller->tx_sock == PANEL_INVALID_SOCKET)
        {
            panel_set_error(controller, "Unable to create panel transmit socket");
            return false;
        }
        if (setsockopt(controller->tx_sock, IPPROTO_IP, IP_MULTICAST_TTL,
                       (const char *)&ttl, sizeof(ttl)) != 0)
        {
            panel_set_error(controller,
                            "Unable to set panel multicast TTL");
            return false;
        }
        if (controller->iface[0] != '\0')
        {
            struct in_addr interface_address;
            if (inet_pton(AF_INET, controller->iface,
                          &interface_address) == 1)
                (void)setsockopt(controller->tx_sock, IPPROTO_IP,
                                 IP_MULTICAST_IF,
                                 (const char *)&interface_address,
                                 sizeof(interface_address));
        }
    }
    return true;
}

static void *panel_rx_thread(void *context)
{
    PanelIoController *controller = (PanelIoController *)context;
    unsigned char *buffer = (unsigned char *)malloc(PANEL_RX_BUFFER_SIZE);
    if (buffer == NULL)
    {
        panel_set_error(controller, "Unable to allocate panel receive buffer");
        panel_lock(controller);
        controller->running = false;
        panel_unlock(controller);
        return NULL;
    }
    while (!atomic_load(&controller->stop_requested))
    {
        struct sockaddr_in sender;
        socklen_t sender_length = sizeof(sender);
        ssize_t received = recvfrom(controller->rx_sock, buffer,
                                    PANEL_RX_BUFFER_SIZE, 0,
                                    (struct sockaddr *)&sender,
                                    &sender_length);
        int receive_error = errno;
        (void)sender;
        if (atomic_load(&controller->stop_requested))
            break; /* includes the wake-up caused by shutdown() in stop() */
        if (received >= 0)
        {
            /* Invalid JSON and irrelevant snapshots are counted, not fatal. */
            (void)panel_parse_snapshot(controller, buffer, (size_t)received);
        }
        else if (receive_error != EAGAIN && receive_error != EWOULDBLOCK &&
                 receive_error != EINTR)
        {
            panel_set_errno_error(controller, "Panel receive failed",
                                  receive_error);
            panel_lock(controller);
            ++controller->rx_socket_errors;
            panel_unlock(controller);
            panel_sleep_ms(50U);
        }
    }
    free(buffer);
    return NULL;
}

bool PanelIoController_init(PanelIoController *controller,
                            const char *group_addr, int port,
                            const char *iface, int staleness_ms)
{
    size_t iface_start = 0U;
    size_t iface_end;
    const char *selected_group =
        group_addr == NULL ? DEFAULT_PANEL_GROUP_ADDR : group_addr;
    if (controller == NULL)
        return false;
    memset(controller, 0, sizeof(*controller));
    controller->rx_sock = PANEL_INVALID_SOCKET;
    controller->tx_sock = PANEL_INVALID_SOCKET;
    atomic_init(&controller->stop_requested, false);
    if (strlen(selected_group) >= sizeof(controller->group_addr))
    {
        panel_set_error(controller, "Panel group address is too long");
        return false;
    }
    (void)snprintf(controller->group_addr, sizeof(controller->group_addr),
                   "%s", selected_group);
    controller->port = port;
    controller->staleness_ms = staleness_ms;
    if (iface == NULL)
        iface = "";
    iface_end = strlen(iface);
    while (iface_start < iface_end &&
           isspace((unsigned char)iface[iface_start]))
        ++iface_start;
    while (iface_end > iface_start &&
           isspace((unsigned char)iface[iface_end - 1U]))
        --iface_end;
    if (iface_end - iface_start >= sizeof(controller->iface))
    {
        panel_set_error(controller, "Panel interface address is too long");
        return false;
    }
    memcpy(controller->iface, iface + iface_start, iface_end - iface_start);
    controller->iface[iface_end - iface_start] = '\0';
    if (pthread_mutex_init(&controller->lock, NULL) != 0)
    {
        panel_set_error(controller, "Unable to initialize panel mutex");
        return false;
    }
    controller->lock_initialized = true;
    if (pthread_cond_init(&controller->pulse_condition, NULL) != 0)
    {
        (void)pthread_mutex_destroy(&controller->lock);
        controller->lock_initialized = false;
        panel_set_error(controller, "Unable to initialize panel condition");
        return false;
    }
    return true;
}

bool PanelIoController_init_default(PanelIoController *controller)
{
    return PanelIoController_init(controller, DEFAULT_PANEL_GROUP_ADDR,
                                  DEFAULT_PANEL_PORT, "",
                                  DEFAULT_PANEL_STALENESS_MS);
}

bool PanelIoController_start(PanelIoController *controller)
{
    if (controller == NULL || !controller->lock_initialized)
        return false;
    if (controller->port < 0 || controller->port > 65535)
    {
        panel_set_error(controller, "Panel UDP port is outside the valid range");
        return false;
    }
    panel_lock(controller);
    if (controller->running)
    {
        panel_unlock(controller);
        return true;
    }
    panel_unlock(controller);
    if (controller->rx_thread_started)
    {
        (void)pthread_join(controller->rx_thread, NULL);
        controller->rx_thread_started = false;
    }
    panel_lock(controller);
    atomic_store(&controller->stop_requested, false);
    panel_unlock(controller);
    if (!panel_socket_startup(controller))
        return false;
    if (!panel_setup_sockets(controller))
    {
        if (controller->rx_sock != PANEL_INVALID_SOCKET)
        {
            (void)panel_close_socket(controller->rx_sock);
            controller->rx_sock = PANEL_INVALID_SOCKET;
        }
        if (controller->tx_sock != PANEL_INVALID_SOCKET)
        {
            (void)panel_close_socket(controller->tx_sock);
            controller->tx_sock = PANEL_INVALID_SOCKET;
        }
        panel_socket_cleanup(controller);
        return false;
    }
    panel_lock(controller);
    controller->running = true;
    panel_unlock(controller);
    if (pthread_create(&controller->rx_thread, NULL, panel_rx_thread,
                       controller) != 0)
    {
        panel_lock(controller);
        controller->running = false;
        panel_unlock(controller);
        panel_set_error(controller, "Unable to create panel receive thread");
        (void)panel_close_socket(controller->rx_sock);
        (void)panel_close_socket(controller->tx_sock);
        controller->rx_sock = PANEL_INVALID_SOCKET;
        controller->tx_sock = PANEL_INVALID_SOCKET;
        panel_socket_cleanup(controller);
        return false;
    }
    controller->rx_thread_started = true;
    return true;
}

void PanelIoController_stop(PanelIoController *controller)
{
    /* Idempotent; a controller whose init failed owns no resources. */
    if (controller == NULL || !controller->lock_initialized)
        return;
    atomic_store(&controller->stop_requested, true);
    if (controller->rx_thread_started)
    {
        /* Wake a blocked recvfrom() immediately (Linux UDP semantics);
         * the 250 ms SO_RCVTIMEO still bounds the wait otherwise. */
        if (controller->rx_sock != PANEL_INVALID_SOCKET)
            (void)shutdown(controller->rx_sock, SHUT_RDWR);
        (void)pthread_join(controller->rx_thread, NULL);
        controller->rx_thread_started = false;
    }
    panel_lock(controller);
    controller->running = false;
    panel_unlock(controller);
    if (controller->rx_sock != PANEL_INVALID_SOCKET)
    {
        (void)panel_close_socket(controller->rx_sock);
        controller->rx_sock = PANEL_INVALID_SOCKET;
    }
    if (controller->tx_sock != PANEL_INVALID_SOCKET)
    {
        (void)panel_close_socket(controller->tx_sock);
        controller->tx_sock = PANEL_INVALID_SOCKET;
    }
    panel_socket_cleanup(controller);
}

void PanelIoController_destroy(PanelIoController *controller)
{
    if (controller == NULL)
        return;
    PanelIoController_stop(controller);
    if (controller->lock_initialized)
    {
        panel_lock(controller);
        while (controller->active_pulses != 0U)
        {
            (void)pthread_cond_wait(&controller->pulse_condition,
                                    &controller->lock);
        }
        panel_unlock(controller);
    }
    panel_states_free(controller->inputs_by_id,
                      controller->inputs_by_id_count);
    panel_states_free(controller->inputs_by_name,
                      controller->inputs_by_name_count);
    controller->inputs_by_id = NULL;
    controller->inputs_by_name = NULL;
    controller->inputs_by_id_count = 0U;
    controller->inputs_by_name_count = 0U;
    if (controller->lock_initialized)
    {
        (void)pthread_cond_destroy(&controller->pulse_condition);
        (void)pthread_mutex_destroy(&controller->lock);
        controller->lock_initialized = false;
    }
}

bool PanelIoController_input_value(PanelIoController *controller, int id,
                                   int *value)
{
    bool found = false;
    if (controller == NULL || value == NULL || !controller->lock_initialized)
        return false;
    panel_lock(controller);
    for (size_t i = 0U; i < controller->inputs_by_id_count; ++i)
        if (controller->inputs_by_id[i].id == id)
        {
            *value = controller->inputs_by_id[i].value;
            found = true;
            break;
        }
    panel_unlock(controller);
    return found;
}

bool PanelIoController_snapshot(PanelIoController *controller,
                                PanelSnapshot *snapshot)
{
    int64_t age_ms;
    int written;
    char description[INET_ADDRSTRLEN + 64];
    if (controller == NULL || snapshot == NULL ||
        !controller->lock_initialized)
        return false;
    memset(snapshot, 0, sizeof(*snapshot));
    panel_lock(controller);
    snapshot->has_last_rx_time_ms = controller->has_last_rx_time_ms;
    snapshot->last_rx_time_ms = controller->last_rx_time_ms;
    if (!panel_states_copy(&snapshot->inputs_by_id,
                           &snapshot->inputs_by_id_count,
                           controller->inputs_by_id,
                           controller->inputs_by_id_count) ||
        !panel_states_copy(&snapshot->inputs_by_name,
                           &snapshot->inputs_by_name_count,
                           controller->inputs_by_name,
                           controller->inputs_by_name_count))
    {
        panel_unlock(controller);
        panel_snapshot_clear_maps(snapshot);
        return false;
    }
    if (!controller->has_last_rx_time_ms)
    {
        snapshot->connected = false;
        written = snprintf(description, sizeof(description), "WAITING %s:%d",
                           controller->group_addr, controller->port);
    }
    else
    {
        age_ms = panel_now_ms() - controller->last_rx_time_ms;
        snapshot->connected = !(age_ms > controller->staleness_ms);
        if (!snapshot->connected)
            written = snprintf(description, sizeof(description),
                               "STALE %s:%d age=%" PRId64 "ms",
                               controller->group_addr, controller->port,
                               age_ms);
        else
            written = snprintf(description, sizeof(description),
                               "CONNECTED %s:%d age=%" PRId64 "ms",
                               controller->group_addr, controller->port,
                               age_ms);
    }
    panel_unlock(controller);
    if (written < 0)
    {
        panel_snapshot_clear_maps(snapshot);
        return false;
    }
    snapshot->description = NULL;
    if (!panel_copy_string(&snapshot->description, description))
    {
        panel_snapshot_clear_maps(snapshot);
        return false;
    }
    return true;
}

void PanelSnapshot_destroy(PanelSnapshot *snapshot)
{
    if (snapshot == NULL)
        return;
    panel_snapshot_clear_maps(snapshot);
    snapshot->connected = false;
    snapshot->has_last_rx_time_ms = false;
    snapshot->last_rx_time_ms = 0;
}

const PanelElementState *PanelSnapshot_get_by_id(const PanelSnapshot *snapshot,
                                                 int id)
{
    size_t index;
    if (snapshot == NULL)
        return NULL;
    for (index = 0U; index < snapshot->inputs_by_id_count; ++index)
        if (snapshot->inputs_by_id[index].id == id)
            return &snapshot->inputs_by_id[index];
    return NULL;
}

const PanelElementState *PanelSnapshot_get_by_name(
    const PanelSnapshot *snapshot, const char *name)
{
    size_t index;
    char *normalized;
    size_t start = 0U;
    size_t end;
    if (snapshot == NULL || name == NULL)
        return NULL;
    end = strlen(name);
    while (start < end && isspace((unsigned char)name[start]))
        ++start;
    while (end > start && isspace((unsigned char)name[end - 1U]))
        --end;
    normalized = (char *)malloc(end - start + 1U);
    if (normalized == NULL)
        return NULL;
    memcpy(normalized, name + start, end - start);
    normalized[end - start] = '\0';
    panel_upper_strip(normalized);
    for (index = 0U; index < snapshot->inputs_by_name_count; ++index)
        if (snapshot->inputs_by_name[index].key != NULL &&
            strcmp(snapshot->inputs_by_name[index].key, normalized) == 0)
        {
            free(normalized);
            return &snapshot->inputs_by_name[index];
        }
    free(normalized);
    return NULL;
}

static bool panel_string_append(PanelString *string, const char *data,
                                size_t length)
{
    char *grown;
    size_t needed;
    size_t capacity;
    if (length > SIZE_MAX - string->length - 1U)
        return false;
    needed = string->length + length + 1U;
    if (needed > string->capacity)
    {
        capacity = string->capacity == 0U ? 128U : string->capacity;
        while (capacity < needed)
        {
            if (capacity > SIZE_MAX / 2U)
            {
                capacity = needed;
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
    memcpy(string->data + string->length, data, length);
    string->length += length;
    string->data[string->length] = '\0';
    return true;
}

static bool panel_json_append_string(PanelString *json, const char *text)
{
    const unsigned char *cursor = (const unsigned char *)text;
    if (!panel_string_append(json, "\"", 1U))
        return false;
    while (*cursor != '\0')
    {
        char escaped[13];
        size_t escaped_length = 0U;
        size_t consumed = 1U;
        switch (*cursor)
        {
        case '"': memcpy(escaped, "\\\"", 2U); escaped_length = 2U; break;
        case '\\': memcpy(escaped, "\\\\", 2U); escaped_length = 2U; break;
        case '\b': memcpy(escaped, "\\b", 2U); escaped_length = 2U; break;
        case '\f': memcpy(escaped, "\\f", 2U); escaped_length = 2U; break;
        case '\n': memcpy(escaped, "\\n", 2U); escaped_length = 2U; break;
        case '\r': memcpy(escaped, "\\r", 2U); escaped_length = 2U; break;
        case '\t': memcpy(escaped, "\\t", 2U); escaped_length = 2U; break;
        default:
            if (*cursor < 0x20U)
            {
                (void)snprintf(escaped, sizeof(escaped), "\\u%04x", *cursor);
                escaped_length = 6U;
            }
            else if (*cursor >= 0x80U)
            {
                unsigned int codepoint;
                if ((*cursor & 0xe0U) == 0xc0U &&
                    cursor[1] >= 0x80U && cursor[1] <= 0xbfU)
                {
                    codepoint = ((unsigned int)(*cursor & 0x1fU) << 6U) |
                                (unsigned int)(cursor[1] & 0x3fU);
                    consumed = 2U;
                }
                else if ((*cursor & 0xf0U) == 0xe0U &&
                         cursor[1] >= 0x80U && cursor[1] <= 0xbfU &&
                         cursor[2] >= 0x80U && cursor[2] <= 0xbfU)
                {
                    codepoint = ((unsigned int)(*cursor & 0x0fU) << 12U) |
                                ((unsigned int)(cursor[1] & 0x3fU) << 6U) |
                                (unsigned int)(cursor[2] & 0x3fU);
                    consumed = 3U;
                }
                else if ((*cursor & 0xf8U) == 0xf0U &&
                         cursor[1] >= 0x80U && cursor[1] <= 0xbfU &&
                         cursor[2] >= 0x80U && cursor[2] <= 0xbfU &&
                         cursor[3] >= 0x80U && cursor[3] <= 0xbfU)
                {
                    codepoint = ((unsigned int)(*cursor & 0x07U) << 18U) |
                                ((unsigned int)(cursor[1] & 0x3fU) << 12U) |
                                ((unsigned int)(cursor[2] & 0x3fU) << 6U) |
                                (unsigned int)(cursor[3] & 0x3fU);
                    consumed = 4U;
                }
                else
                {
                    codepoint = *cursor;
                    (void)snprintf(escaped, sizeof(escaped), "\\u%04x",
                                   codepoint);
                    escaped_length = 6U;
                    break;
                }
                if (codepoint <= 0xffffU)
                {
                    (void)snprintf(escaped, sizeof(escaped), "\\u%04x",
                                   codepoint);
                    escaped_length = 6U;
                }
                else
                {
                    unsigned int adjusted = codepoint - 0x10000U;
                    unsigned int high = 0xd800U + (adjusted >> 10U);
                    unsigned int low = 0xdc00U + (adjusted & 0x3ffU);
                    (void)snprintf(escaped, sizeof(escaped),
                                   "\\u%04x\\u%04x", high, low);
                    escaped_length = 12U;
                }
            }
            else
            {
                escaped[0] = (char)*cursor;
                escaped_length = 1U;
            }
            break;
        }
        if (!panel_string_append(json, escaped, escaped_length))
            return false;
        cursor += consumed;
    }
    return panel_string_append(json, "\"", 1U);
}

bool PanelIoController_set_led(PanelIoController *controller, int led_id,
                               const char *name, int value)
{
    PanelString json = {NULL, 0U, 0U};
    struct sockaddr_in target;
    uint64_t sequence;
    char number[64];
    bool sent = false;
    if (controller == NULL || name == NULL ||
        controller->tx_sock == PANEL_INVALID_SOCKET)
        return false;
    panel_lock(controller);
    sequence = ++controller->seq;
    panel_unlock(controller);
    if (!panel_string_append(&json, "{\"type\":\"button_led\","
                            "\"channel\":\"button_led\",\"seq\":",
                            strlen("{\"type\":\"button_led\","
                                   "\"channel\":\"button_led\",\"seq\":")) ||
        snprintf(number, sizeof(number), "%" PRIu64, sequence) < 0 ||
        !panel_string_append(&json, number, strlen(number)) ||
        !panel_string_append(&json, ",\"id\":", 6U))
        goto done;
    if (snprintf(number, sizeof(number), "%d", led_id) < 0 ||
        !panel_string_append(&json, number, strlen(number)) ||
        !panel_string_append(&json, ",\"name\":", 8U) ||
        !panel_json_append_string(&json, name) ||
        !panel_string_append(&json, ",\"value\":", 9U))
        goto done;
    if (snprintf(number, sizeof(number), "%d", value != 0 ? 1 : 0) < 0 ||
        !panel_string_append(&json, number, strlen(number)) ||
        !panel_string_append(&json,
            ",\"direction\":\"tx\",\"source\":\"main_display\"}",
            strlen(",\"direction\":\"tx\",\"source\":\"main_display\"}")))
        goto done;
    memset(&target, 0, sizeof(target));
    target.sin_family = AF_INET;
    target.sin_port = htons((uint16_t)controller->port);
    if (inet_pton(AF_INET, controller->group_addr, &target.sin_addr) != 1)
        goto done;
    sent = sendto(controller->tx_sock, json.data, json.length, 0,
                  (struct sockaddr *)&target, sizeof(target)) >= 0;
done:
    free(json.data);
    return sent;
}

static void *panel_delayed_led_off(void *context)
{
    PanelPulseTask *task = (PanelPulseTask *)context;
    PanelIoController *controller = task->controller;
    panel_sleep_ms((unsigned int)task->duration_ms);
    (void)PanelIoController_set_led(controller, task->led_id,
                                    task->name, 0);
    panel_lock(controller);
    --controller->active_pulses;
    (void)pthread_cond_broadcast(&controller->pulse_condition);
    panel_unlock(controller);
    free(task->name);
    free(task);
    return NULL;
}

bool PanelIoController_pulse_led(PanelIoController *controller, int led_id,
                                 const char *name, int duration_ms)
{
    PanelPulseTask *task;
    if (controller == NULL || name == NULL || !controller->lock_initialized)
        return false;
    (void)PanelIoController_set_led(controller, led_id, name, 1);
    task = (PanelPulseTask *)calloc(1U, sizeof(*task));
    if (task == NULL)
        return false;
    task->controller = controller;
    task->led_id = led_id;
    task->duration_ms = duration_ms < 1 ? 1 : duration_ms;
    if (!panel_copy_string(&task->name, name))
    {
        free(task);
        return false;
    }
    panel_lock(controller);
    ++controller->active_pulses;
    panel_unlock(controller);
    {
        pthread_t thread;
        if (pthread_create(&thread, NULL, panel_delayed_led_off, task) != 0)
        {
            panel_lock(controller);
            --controller->active_pulses;
            (void)pthread_cond_broadcast(&controller->pulse_condition);
            panel_unlock(controller);
            free(task->name);
            free(task);
            return false;
        }
        (void)pthread_detach(thread);
    }
    return true;
}

/* ------------------------------------------------------------------
 * Read-only receive diagnostics.  None of these functions transmit.
 * ------------------------------------------------------------------ */

int64_t PanelIoController_now_ms(void)
{
    return panel_now_ms();
}

PanelIoIngestResult PanelIoController_ingest_datagram(
    PanelIoController *controller, const void *data, size_t length)
{
    if (controller == NULL || !controller->lock_initialized ||
        (data == NULL && length != 0U))
        return PANEL_IO_INGEST_INVALID_ARGUMENT;
    if (data == NULL)
        data = "";
    return panel_parse_snapshot(controller, (const unsigned char *)data,
                                length);
}

/* Caller holds the lock. */
static int64_t panel_age_locked(const PanelIoController *controller,
                                int64_t now_ms)
{
    if (!controller->has_last_rx_time_ms)
        return -1;
    return now_ms - controller->last_rx_time_ms;
}

/* Caller holds the lock.  Same rule as Python _connection_state_locked. */
static bool panel_connected_locked(const PanelIoController *controller,
                                   int64_t now_ms)
{
    if (!controller->has_last_rx_time_ms)
        return false;
    return !(now_ms - controller->last_rx_time_ms >
             (int64_t)controller->staleness_ms);
}

int64_t PanelIoController_age_ms(PanelIoController *controller,
                                 int64_t now_ms)
{
    int64_t age;
    if (controller == NULL || !controller->lock_initialized)
        return -1;
    panel_lock(controller);
    age = panel_age_locked(controller, now_ms);
    panel_unlock(controller);
    return age;
}

bool PanelIoController_is_connected(PanelIoController *controller,
                                    int64_t now_ms)
{
    bool connected;
    if (controller == NULL || !controller->lock_initialized)
        return false;
    panel_lock(controller);
    connected = panel_connected_locked(controller, now_ms);
    panel_unlock(controller);
    return connected;
}

bool PanelIoController_get_stats(PanelIoController *controller,
                                 int64_t now_ms, PanelIoStats *stats)
{
    if (stats != NULL)
        memset(stats, 0, sizeof(*stats));
    if (controller == NULL || stats == NULL || !controller->lock_initialized)
        return false;
    panel_lock(controller);
    stats->rx_datagrams = controller->rx_datagrams;
    stats->rx_bytes = controller->rx_bytes;
    stats->rx_snapshots = controller->rx_snapshots;
    stats->rx_parse_errors = controller->rx_parse_errors;
    stats->rx_ignored = controller->rx_ignored;
    stats->rx_socket_errors = controller->rx_socket_errors;
    stats->running = controller->running;
    stats->connected = panel_connected_locked(controller, now_ms);
    stats->has_last_rx_time_ms = controller->has_last_rx_time_ms;
    stats->last_rx_time_ms = controller->last_rx_time_ms;
    stats->age_ms = panel_age_locked(controller, now_ms);
    stats->staleness_ms = controller->staleness_ms;
    stats->iface_join_fallback = controller->iface_join_fallback;
    stats->input_count = controller->inputs_by_id_count;
    (void)snprintf(stats->last_error, sizeof(stats->last_error), "%s",
                   controller->last_error);
    stats->has_last_error_time_ms = controller->has_last_error_time_ms;
    stats->last_error_time_ms = controller->last_error_time_ms;
    stats->age_monotonic_ms = controller->has_last_rx_time_ms
        ? panel_monotonic_ms() - controller->last_rx_monotonic_ms : -1;
    panel_unlock(controller);
    return true;
}

void PanelIoController_reset_stats(PanelIoController *controller)
{
    if (controller == NULL || !controller->lock_initialized)
        return;
    panel_lock(controller);
    controller->rx_datagrams = 0U;
    controller->rx_bytes = 0U;
    controller->rx_snapshots = 0U;
    controller->rx_parse_errors = 0U;
    controller->rx_ignored = 0U;
    controller->rx_socket_errors = 0U;
    controller->last_error[0] = '\0';
    controller->has_last_error_time_ms = false;
    controller->last_error_time_ms = 0;
    panel_unlock(controller);
}

bool PanelIoController_last_error(PanelIoController *controller,
                                  char *buffer, size_t capacity)
{
    bool present;
    if (buffer != NULL && capacity > 0U)
        buffer[0] = '\0';
    if (controller == NULL)
        return false;
    if (!controller->lock_initialized)
    {
        /* init() failed: only the legacy field can hold the reason. */
        if (buffer != NULL && capacity > 0U)
            (void)snprintf(buffer, capacity, "%s", controller->error);
        return controller->error[0] != '\0';
    }
    panel_lock(controller);
    present = controller->last_error[0] != '\0';
    if (buffer != NULL && capacity > 0U)
        (void)snprintf(buffer, capacity, "%s", controller->last_error);
    panel_unlock(controller);
    return present;
}

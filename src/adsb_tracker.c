/*
 * Native C11 implementation of modules/adsb_tracker.py (diagnostics only).
 * See include/adsb_tracker.h for the API contract and time base.
 * Linux: pthreads, BSD sockets, libm.
 */

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "adsb_tracker.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define ADSB_PI 3.14159265358979323846
#define ADSB_WGS84_A 6378137.0
#define ADSB_WGS84_F (1.0 / 298.257223563)
#define ADSB_WGS84_E2 (ADSB_WGS84_F * (2.0 - ADSB_WGS84_F))
#define ADSB_DATAGRAM_MAX 65535U

/* ------------------------------------------------------------------ */
/* Small helpers                                                       */
/* ------------------------------------------------------------------ */

/* Python max(a, b) / min(a, b) including NaN behaviour. */
static double py_max(double a, double b) { return b > a ? b : a; }
static double py_min(double a, double b) { return b < a ? b : a; }

static double adsb_radians(double d) { return d * ADSB_PI / 180.0; }
static double adsb_degrees(double r) { return r * 180.0 / ADSB_PI; }

/* Python float % 360.0 (result has the sign of the divisor). */
static double py_mod360(double x)
{
    double r = fmod(x, 360.0);
    if (r != 0.0 && r < 0.0)
        r += 360.0;
    else if (r == 0.0)
        r = 0.0; /* drop -0.0 */
    return r;
}

double AdsbTrackerModule_now(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0.0;
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static double adsb_wall_now(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0)
        return 0.0;
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static char *adsb_strndup(const char *text, size_t length)
{
    char *copy = (char *)malloc(length + 1U);
    if (copy != NULL)
    {
        memcpy(copy, text, length);
        copy[length] = '\0';
    }
    return copy;
}

static char *adsb_strdup(const char *text)
{
    return text == NULL ? NULL : adsb_strndup(text, strlen(text));
}

/* Characters removed by Python str.strip() (ASCII subset). */
static bool py_isspace(unsigned char c)
{
    return c == ' ' || (c >= 0x09U && c <= 0x0dU) || (c >= 0x1cU && c <= 0x1fU);
}

static void py_strip_range(const char *text, size_t length, size_t *start,
                           size_t *end)
{
    size_t s = 0U;
    size_t e = length;
    while (s < e && py_isspace((unsigned char)text[s]))
        ++s;
    while (e > s && py_isspace((unsigned char)text[e - 1U]))
        --e;
    *start = s;
    *end = e;
}

static void adsb_set_error_locked(AdsbTrackerModule *t, const char *fmt,
                                  const char *detail)
{
    (void)snprintf(t->last_error, sizeof(t->last_error), fmt,
                   detail == NULL ? "" : detail);
}

static void adsb_errno_text(int code, char *buffer, size_t capacity)
{
    if (strerror_r(code, buffer, capacity) != 0)
        (void)snprintf(buffer, capacity, "errno %d", code);
}

/* Python bytes.decode(errors="ignore") for UTF-8. */
static char *adsb_utf8_decode_ignore(const unsigned char *src, size_t length,
                                     size_t *out_length)
{
    char *dst = (char *)malloc(length + 1U);
    size_t in = 0U;
    size_t out = 0U;
    if (dst == NULL)
        return NULL;
    while (in < length)
    {
        unsigned char lead = src[in];
        size_t count = 0U;
        if (lead <= 0x7fU)
            count = 1U;
        else if (lead >= 0xc2U && lead <= 0xdfU && in + 1U < length &&
                 src[in + 1U] >= 0x80U && src[in + 1U] <= 0xbfU)
            count = 2U;
        else if (lead >= 0xe0U && lead <= 0xefU && in + 2U < length &&
                 src[in + 1U] >= 0x80U && src[in + 1U] <= 0xbfU &&
                 src[in + 2U] >= 0x80U && src[in + 2U] <= 0xbfU &&
                 !(lead == 0xe0U && src[in + 1U] < 0xa0U) &&
                 !(lead == 0xedU && src[in + 1U] >= 0xa0U))
            count = 3U;
        else if (lead >= 0xf0U && lead <= 0xf4U && in + 3U < length &&
                 src[in + 1U] >= 0x80U && src[in + 1U] <= 0xbfU &&
                 src[in + 2U] >= 0x80U && src[in + 2U] <= 0xbfU &&
                 src[in + 3U] >= 0x80U && src[in + 3U] <= 0xbfU &&
                 !(lead == 0xf0U && src[in + 1U] < 0x90U) &&
                 !(lead == 0xf4U && src[in + 1U] > 0x8fU))
            count = 4U;
        if (count == 0U)
            ++in;
        else
        {
            memcpy(dst + out, src + in, count);
            in += count;
            out += count;
        }
    }
    dst[out] = '\0';
    *out_length = out;
    return dst;
}

/* ------------------------------------------------------------------ */
/* Locale-independent number handling (GTK calls setlocale(LC_ALL,"")) */
/* ------------------------------------------------------------------ */

static pthread_once_t adsb_locale_once = PTHREAD_ONCE_INIT;
static locale_t adsb_c_locale = (locale_t)0;

static void adsb_locale_init(void)
{
    adsb_c_locale = newlocale(LC_ALL_MASK, "C", (locale_t)0);
}

static locale_t adsb_enter_c_locale(void)
{
    (void)pthread_once(&adsb_locale_once, adsb_locale_init);
    if (adsb_c_locale == (locale_t)0)
        return (locale_t)0;
    return uselocale(adsb_c_locale);
}

static void adsb_leave_c_locale(locale_t previous)
{
    if (previous != (locale_t)0)
        (void)uselocale(previous);
}

static bool adsb_ascii_ieq(const char *a, size_t a_len, const char *b)
{
    size_t i;
    if (a_len != strlen(b))
        return false;
    for (i = 0U; i < a_len; ++i)
        if (tolower((unsigned char)a[i]) != b[i])
            return false;
    return true;
}

/*
 * Validates a Python float literal / float() string (decimal digits with
 * single underscores between digits, optional fraction and exponent) in
 * text[0..length) and writes it without underscores to clean.
 * Returns true and sets *is_float when '.' or exponent present.
 */
static bool adsb_scan_decimal(const char *text, size_t length, char *clean,
                              bool *is_float, size_t *clean_length)
{
    size_t i = 0U;
    size_t o = 0U;
    size_t digits = 0U;
    bool prev_digit = false;
    *is_float = false;
    /* integer part */
    while (i < length && (isdigit((unsigned char)text[i]) || text[i] == '_'))
    {
        if (text[i] == '_')
        {
            if (!prev_digit || i + 1U >= length ||
                !isdigit((unsigned char)text[i + 1U]))
                return false;
            prev_digit = false;
        }
        else
        {
            clean[o++] = text[i];
            prev_digit = true;
            ++digits;
        }
        ++i;
    }
    if (i < length && text[i] == '.')
    {
        *is_float = true;
        clean[o++] = '.';
        ++i;
        prev_digit = false;
        if (i < length && text[i] == '_')
            return false;
        while (i < length &&
               (isdigit((unsigned char)text[i]) || text[i] == '_'))
        {
            if (text[i] == '_')
            {
                if (!prev_digit || i + 1U >= length ||
                    !isdigit((unsigned char)text[i + 1U]))
                    return false;
                prev_digit = false;
            }
            else
            {
                clean[o++] = text[i];
                prev_digit = true;
                ++digits;
            }
            ++i;
        }
    }
    if (digits == 0U)
        return false;
    if (i < length && (text[i] == 'e' || text[i] == 'E'))
    {
        size_t exp_digits = 0U;
        *is_float = true;
        clean[o++] = 'e';
        ++i;
        if (i < length && (text[i] == '+' || text[i] == '-'))
            clean[o++] = text[i++];
        prev_digit = false;
        while (i < length &&
               (isdigit((unsigned char)text[i]) || text[i] == '_'))
        {
            if (text[i] == '_')
            {
                if (!prev_digit || i + 1U >= length ||
                    !isdigit((unsigned char)text[i + 1U]))
                    return false;
                prev_digit = false;
            }
            else
            {
                clean[o++] = text[i];
                prev_digit = true;
                ++exp_digits;
            }
            ++i;
        }
        if (exp_digits == 0U)
            return false;
    }
    if (i != length)
        return false;
    clean[o] = '\0';
    *clean_length = o;
    return true;
}

/* Python _safe_float(value): None/"" -> None, float(value) or None. */
static AdsbOptionalDouble py_safe_float(const char *value)
{
    AdsbOptionalDouble result = {false, 0.0};
    size_t start;
    size_t end;
    size_t length;
    const char *text;
    double sign = 1.0;
    char *clean;
    bool is_float;
    size_t clean_length;
    if (value == NULL || value[0] == '\0')
        return result;
    py_strip_range(value, strlen(value), &start, &end);
    text = value + start;
    length = end - start;
    if (length == 0U)
        return result;
    if (text[0] == '+' || text[0] == '-')
    {
        if (text[0] == '-')
            sign = -1.0;
        ++text;
        --length;
    }
    if (adsb_ascii_ieq(text, length, "inf") ||
        adsb_ascii_ieq(text, length, "infinity"))
    {
        result.present = true;
        result.value = sign * INFINITY;
        return result;
    }
    if (adsb_ascii_ieq(text, length, "nan"))
    {
        result.present = true;
        result.value = sign < 0.0 ? -NAN : NAN;
        return result;
    }
    clean = (char *)malloc(length + 2U);
    if (clean == NULL)
        return result;
    if (adsb_scan_decimal(text, length, clean, &is_float, &clean_length))
    {
        locale_t previous = adsb_enter_c_locale();
        result.value = sign * strtod(clean, NULL);
        adsb_leave_c_locale(previous);
        result.present = true;
    }
    free(clean);
    return result;
}

/* Python repr(float) (shortest round-trip, Python formatting rules). */
static void py_float_repr(double value, char *out, size_t capacity)
{
    char tmp[48];
    char digits[24];
    size_t nd = 0U;
    int exponent;
    int precision;
    const char *p;
    bool negative;
    size_t o = 0U;
    if (isnan(value))
    {
        (void)snprintf(out, capacity, "nan");
        return;
    }
    if (isinf(value))
    {
        (void)snprintf(out, capacity, "%s", value < 0.0 ? "-inf" : "inf");
        return;
    }
    for (precision = 1; precision <= 17; ++precision)
    {
        (void)snprintf(tmp, sizeof(tmp), "%.*e", precision - 1, value);
        if (strtod(tmp, NULL) == value)
            break;
    }
    p = tmp;
    negative = (*p == '-');
    if (negative)
        ++p;
    while (*p != '\0' && *p != 'e')
    {
        if (isdigit((unsigned char)*p) && nd + 1U < sizeof(digits))
            digits[nd++] = *p;
        ++p;
    }
    digits[nd] = '\0';
    exponent = (*p == 'e') ? atoi(p + 1) : 0;
    while (nd > 1U && digits[nd - 1U] == '0')
        digits[--nd] = '\0';
    {
        char buffer[64];
        if (negative)
            buffer[o++] = '-';
        if (exponent >= -4 && exponent < 16)
        {
            if (exponent >= 0)
            {
                int i;
                for (i = 0; i <= exponent; ++i)
                    buffer[o++] = (size_t)i < nd ? digits[i] : '0';
                buffer[o++] = '.';
                if ((size_t)exponent + 1U < nd)
                {
                    size_t k;
                    for (k = (size_t)exponent + 1U; k < nd; ++k)
                        buffer[o++] = digits[k];
                }
                else
                    buffer[o++] = '0';
            }
            else
            {
                int i;
                size_t k;
                buffer[o++] = '0';
                buffer[o++] = '.';
                for (i = 0; i < -exponent - 1; ++i)
                    buffer[o++] = '0';
                for (k = 0U; k < nd; ++k)
                    buffer[o++] = digits[k];
            }
            buffer[o] = '\0';
        }
        else
        {
            size_t k;
            buffer[o++] = digits[0];
            if (nd > 1U)
            {
                buffer[o++] = '.';
                for (k = 1U; k < nd; ++k)
                    buffer[o++] = digits[k];
            }
            buffer[o] = '\0';
            (void)snprintf(buffer + o, sizeof(buffer) - o, "e%c%02d",
                           exponent < 0 ? '-' : '+',
                           exponent < 0 ? -exponent : exponent);
        }
        (void)snprintf(out, capacity, "%s", buffer);
    }
}

/* ------------------------------------------------------------------ */
/* _coerce_parts                                                        */
/* ------------------------------------------------------------------ */

typedef struct
{
    char **items;
    size_t count;
    size_t capacity;
} AdsbParts;

static void adsb_parts_free(AdsbParts *parts)
{
    size_t i;
    for (i = 0U; i < parts->count; ++i)
        free(parts->items[i]);
    free(parts->items);
    parts->items = NULL;
    parts->count = 0U;
    parts->capacity = 0U;
}

/* Takes ownership of item. */
static bool adsb_parts_push(AdsbParts *parts, char *item)
{
    if (item == NULL)
        return false;
    if (parts->count == parts->capacity)
    {
        size_t capacity = parts->capacity == 0U ? 24U : parts->capacity * 2U;
        char **grown = (char **)realloc(parts->items,
                                        capacity * sizeof(*grown));
        if (grown == NULL)
        {
            free(item);
            return false;
        }
        parts->items = grown;
        parts->capacity = capacity;
    }
    parts->items[parts->count++] = item;
    return true;
}

static bool adsb_lit_space(char c)
{
    return c == ' ' || c == '\t' || c == '\f' || c == '\n' || c == '\r';
}

static bool adsb_ident_char(char c)
{
    return isalnum((unsigned char)c) || c == '_';
}

static size_t adsb_utf8_encode(unsigned int cp, char *out)
{
    if (cp <= 0x7fU)
    {
        out[0] = (char)cp;
        return 1U;
    }
    if (cp <= 0x7ffU)
    {
        out[0] = (char)(0xc0U | (cp >> 6U));
        out[1] = (char)(0x80U | (cp & 0x3fU));
        return 2U;
    }
    if (cp <= 0xffffU)
    {
        out[0] = (char)(0xe0U | (cp >> 12U));
        out[1] = (char)(0x80U | ((cp >> 6U) & 0x3fU));
        out[2] = (char)(0x80U | (cp & 0x3fU));
        return 3U;
    }
    out[0] = (char)(0xf0U | (cp >> 18U));
    out[1] = (char)(0x80U | ((cp >> 12U) & 0x3fU));
    out[2] = (char)(0x80U | ((cp >> 6U) & 0x3fU));
    out[3] = (char)(0x80U | (cp & 0x3fU));
    return 4U;
}

static int adsb_hex_value(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/*
 * Parses one Python string literal at s[*pos].  Returns 1 ok (*out set),
 * 0 unsupported/syntax error, -1 out of memory.
 */
static int adsb_lit_string(const char *s, size_t len, size_t *pos, char **out)
{
    size_t i = *pos;
    bool raw = false;
    char quote;
    char *buffer;
    size_t o = 0U;
    while (i < len && (s[i] == 'r' || s[i] == 'R' || s[i] == 'u' ||
                       s[i] == 'U'))
    {
        if (s[i] == 'r' || s[i] == 'R')
        {
            if (raw)
                return 0;
            raw = true;
        }
        ++i;
        if (i - *pos > 2U)
            return 0;
    }
    if (i >= len || (s[i] != '\'' && s[i] != '"'))
        return 0;
    quote = s[i++];
    if (i + 1U < len && s[i] == quote && s[i + 1U] == quote)
        return 0; /* triple-quoted: unsupported */
    buffer = (char *)malloc(len * 4U + 1U);
    if (buffer == NULL)
        return -1;
    while (i < len && s[i] != quote)
    {
        char c = s[i];
        if (c == '\n' || c == '\r')
        {
            free(buffer);
            return 0;
        }
        if (c != '\\')
        {
            buffer[o++] = c;
            ++i;
            continue;
        }
        if (i + 1U >= len)
        {
            free(buffer);
            return 0;
        }
        if (raw)
        {
            buffer[o++] = '\\';
            buffer[o++] = s[i + 1U];
            i += 2U;
            continue;
        }
        c = s[i + 1U];
        i += 2U;
        switch (c)
        {
        case '\\': buffer[o++] = '\\'; break;
        case '\'': buffer[o++] = '\''; break;
        case '"': buffer[o++] = '"'; break;
        case 'n': buffer[o++] = '\n'; break;
        case 'r': buffer[o++] = '\r'; break;
        case 't': buffer[o++] = '\t'; break;
        case 'a': buffer[o++] = '\a'; break;
        case 'b': buffer[o++] = '\b'; break;
        case 'f': buffer[o++] = '\f'; break;
        case 'v': buffer[o++] = '\v'; break;
        case '\n': break;
        case 'x':
        case 'u':
        case 'U':
        {
            size_t n = c == 'x' ? 2U : (c == 'u' ? 4U : 8U);
            unsigned int cp = 0U;
            size_t k;
            for (k = 0U; k < n; ++k)
            {
                int h = i + k < len ? adsb_hex_value(s[i + k]) : -1;
                if (h < 0)
                {
                    free(buffer);
                    return 0;
                }
                cp = (cp << 4U) | (unsigned int)h;
            }
            i += n;
            if (cp > 0x10ffffU || cp == 0U ||
                (cp >= 0xd800U && cp <= 0xdfffU))
            {
                free(buffer);
                return 0; /* NUL / surrogates unrepresentable here */
            }
            o += adsb_utf8_encode(cp, buffer + o);
            break;
        }
        default:
            if (c >= '0' && c <= '7')
            {
                unsigned int cp = (unsigned int)(c - '0');
                size_t k;
                for (k = 0U; k < 2U && i < len && s[i] >= '0' && s[i] <= '7';
                     ++k)
                    cp = cp * 8U + (unsigned int)(s[i++] - '0');
                if (cp == 0U)
                {
                    free(buffer);
                    return 0;
                }
                o += adsb_utf8_encode(cp, buffer + o);
            }
            else if (c == 'N')
            {
                free(buffer);
                return 0;
            }
            else
            {
                /* Unknown escape: Python keeps the backslash. */
                buffer[o++] = '\\';
                buffer[o++] = c;
            }
            break;
        }
    }
    if (i >= len)
    {
        free(buffer);
        return 0;
    }
    buffer[o] = '\0';
    *pos = i + 1U;
    *out = buffer;
    return 1;
}

/* Number literal -> str(value).  1 ok, 0 unsupported, -1 OOM. */
static int adsb_lit_number(const char *s, size_t len, size_t *pos, char **out)
{
    size_t i = *pos;
    size_t start;
    bool negative = false;
    bool is_float;
    size_t clean_length;
    char *clean;
    if (s[i] == '+' || s[i] == '-')
    {
        negative = s[i] == '-';
        ++i;
    }
    start = i;
    while (i < len && (isalnum((unsigned char)s[i]) || s[i] == '_' ||
                       s[i] == '.' ||
                       ((s[i] == '+' || s[i] == '-') && i > start &&
                        (s[i - 1U] == 'e' || s[i - 1U] == 'E'))))
        ++i;
    if (i == start)
        return 0;
    clean = (char *)malloc(i - start + 2U);
    if (clean == NULL)
        return -1;
    if (!adsb_scan_decimal(s + start, i - start, clean, &is_float,
                           &clean_length))
    {
        free(clean);
        return 0; /* hex/octal/binary/complex or malformed */
    }
    if (!is_float)
    {
        size_t z = 0U;
        char *text;
        /* Python 3 rejects leading zeros on non-zero decimal ints. */
        while (z + 1U < clean_length && clean[z] == '0')
            ++z;
        if (z > 0U && clean[z] != '0')
        {
            free(clean);
            return 0;
        }
        if (clean[z] == '0')
            z = clean_length - 1U;
        text = (char *)malloc(clean_length - z + 2U);
        if (text == NULL)
        {
            free(clean);
            return -1;
        }
        (void)snprintf(text, clean_length - z + 2U, "%s%s",
                       (negative && clean[z] != '0') ? "-" : "", clean + z);
        free(clean);
        *out = text;
    }
    else
    {
        char repr[64];
        double value;
        locale_t previous = adsb_enter_c_locale();
        value = strtod(clean, NULL);
        if (negative)
            value = -value;
        py_float_repr(value, repr, sizeof(repr));
        adsb_leave_c_locale(previous);
        free(clean);
        *out = adsb_strdup(repr);
        if (*out == NULL)
            return -1;
    }
    *pos = i;
    return 1;
}

/*
 * Subset of ast.literal_eval for a flat list: str / int / float / None /
 * True / False elements.  1 ok, 0 not evaluable (caller falls back to the
 * comma split exactly like Python's except branch), -1 OOM.
 */
static int adsb_literal_list(const char *s, size_t len, AdsbParts *parts)
{
    size_t i = 1U;
    bool expect_value = true;
    for (;;)
    {
        while (i < len && adsb_lit_space(s[i]))
            ++i;
        if (i >= len)
            return 0;
        if (s[i] == ']')
        {
            ++i;
            break;
        }
        if (!expect_value)
        {
            if (s[i] != ',')
                return 0;
            ++i;
            expect_value = true;
            continue;
        }
        if (s[i] == ',')
            return 0;
        {
            char *item = NULL;
            int rc;
            if (s[i] == '\'' || s[i] == '"' ||
                ((s[i] == 'r' || s[i] == 'R' || s[i] == 'u' || s[i] == 'U') &&
                 i + 1U < len &&
                 (s[i + 1U] == '\'' || s[i + 1U] == '"' ||
                  s[i + 1U] == 'r' || s[i + 1U] == 'R' ||
                  s[i + 1U] == 'u' || s[i + 1U] == 'U')))
                rc = adsb_lit_string(s, len, &i, &item);
            else if (isdigit((unsigned char)s[i]) || s[i] == '.' ||
                     s[i] == '+' || s[i] == '-')
                rc = adsb_lit_number(s, len, &i, &item);
            else
            {
                static const char *const names[3] = {"None", "True", "False"};
                size_t n;
                rc = 0;
                for (n = 0U; n < 3U; ++n)
                {
                    size_t nl = strlen(names[n]);
                    if (i + nl <= len && memcmp(s + i, names[n], nl) == 0 &&
                        (i + nl == len || !adsb_ident_char(s[i + nl])))
                    {
                        item = adsb_strdup(n == 0U ? "" : names[n]);
                        rc = item == NULL ? -1 : 1;
                        i += nl;
                        break;
                    }
                }
            }
            if (rc != 1)
                return rc;
            if (!adsb_parts_push(parts, item))
                return -1;
            expect_value = false;
        }
    }
    while (i < len && adsb_lit_space(s[i]))
        ++i;
    return i == len ? 1 : 0;
}

/* Python _coerce_parts(str).  Returns false only on allocation failure. */
static bool adsb_coerce_parts(const char *payload, AdsbParts *parts)
{
    size_t start;
    size_t end;
    size_t length;
    const char *text;
    size_t i;
    size_t field_start;
    memset(parts, 0, sizeof(*parts));
    py_strip_range(payload, strlen(payload), &start, &end);
    text = payload + start;
    length = end - start;
    if (length == 0U)
        return true;
    if (text[0] == '[' && text[length - 1U] == ']')
    {
        int rc = adsb_literal_list(text, length, parts);
        if (rc == 1)
            return true;
        adsb_parts_free(parts);
        if (rc < 0)
            return false;
    }
    field_start = 0U;
    for (i = 0U; i <= length; ++i)
    {
        if (i == length || text[i] == ',')
        {
            size_t s0;
            size_t e0;
            py_strip_range(text + field_start, i - field_start, &s0, &e0);
            if (!adsb_parts_push(parts, adsb_strndup(text + field_start + s0,
                                                     e0 - s0)))
            {
                adsb_parts_free(parts);
                return false;
            }
            field_start = i + 1U;
        }
    }
    return true;
}

/* ------------------------------------------------------------------ */
/* Geometry (Python helpers)                                           */
/* ------------------------------------------------------------------ */

static void adsb_geodetic_to_ecef(double lat_deg, double lon_deg, double h_m,
                                  double *x, double *y, double *z)
{
    double lat = adsb_radians(lat_deg);
    double lon = adsb_radians(lon_deg);
    double sin_lat = sin(lat);
    double cos_lat = cos(lat);
    double n = ADSB_WGS84_A / sqrt(1.0 - ADSB_WGS84_E2 * sin_lat * sin_lat);
    *x = (n + h_m) * cos_lat * cos(lon);
    *y = (n + h_m) * cos_lat * sin(lon);
    *z = (n * (1.0 - ADSB_WGS84_E2) + h_m) * sin_lat;
}

static void adsb_ecef_to_enu(double dx, double dy, double dz, double lat0_deg,
                             double lon0_deg, double *east, double *north,
                             double *up)
{
    double lat0 = adsb_radians(lat0_deg);
    double lon0 = adsb_radians(lon0_deg);
    double sin_lat = sin(lat0);
    double cos_lat = cos(lat0);
    double sin_lon = sin(lon0);
    double cos_lon = cos(lon0);
    *east = -sin_lon * dx + cos_lon * dy;
    *north = -sin_lat * cos_lon * dx - sin_lat * sin_lon * dy + cos_lat * dz;
    *up = cos_lat * cos_lon * dx + cos_lat * sin_lon * dy + sin_lat * dz;
}

static void adsb_az_el_from_enu(double east, double north, double up,
                                double *azimuth_deg, double *elevation_deg,
                                double *range_m)
{
    *azimuth_deg = py_mod360(adsb_degrees(atan2(east, north)) + 360.0);
    *elevation_deg = adsb_degrees(atan2(up, hypot(east, north)));
    *range_m = sqrt(east * east + north * north + up * up);
}

static double adsb_haversine_km(double lat1, double lon1, double lat2,
                                double lon2)
{
    const double earth_radius_km = 6371.0088;
    double dlat = adsb_radians(lat2 - lat1);
    double dlon = adsb_radians(lon2 - lon1);
    double a = pow(sin(dlat / 2.0), 2.0) +
               cos(adsb_radians(lat1)) * cos(adsb_radians(lat2)) *
                   pow(sin(dlon / 2.0), 2.0);
    return earth_radius_km * (2.0 * atan2(sqrt(a), sqrt(1.0 - a)));
}

static double adsb_bearing_deg(double lat1, double lon1, double lat2,
                               double lon2)
{
    double phi1 = adsb_radians(lat1);
    double phi2 = adsb_radians(lat2);
    double delta_lambda = adsb_radians(lon2 - lon1);
    double y = sin(delta_lambda) * cos(phi2);
    double x = cos(phi1) * sin(phi2) -
               sin(phi1) * cos(phi2) * cos(delta_lambda);
    return py_mod360(adsb_degrees(atan2(y, x)) + 360.0);
}

static void adsb_velocity_from_track(double gs_kt, double track_deg,
                                     double *east_mps, double *north_mps)
{
    double speed_mps = gs_kt * 0.514444;
    double track_rad = adsb_radians(py_mod360(track_deg));
    *east_mps = speed_mps * sin(track_rad);
    *north_mps = speed_mps * cos(track_rad);
}

double AdsbTracker_baro_to_geo_height_m(double alt_baro_ft, double qnh_hpa,
                                        double bias_ft, double geoid_sep_m,
                                        double clamp_ft_min,
                                        double clamp_ft_max)
{
    double pressure_alt_ft = py_max(clamp_ft_min,
                                    py_min(clamp_ft_max, alt_baro_ft));
    double true_alt_ft = pressure_alt_ft + (qnh_hpa - 1013.25) * 27.0 +
                         bias_ft;
    return (true_alt_ft * 0.3048) + geoid_sep_m;
}

/* ------------------------------------------------------------------ */
/* Records                                                             */
/* ------------------------------------------------------------------ */

static void adsb_aircraft_clear(AdsbAircraft *a)
{
    free(a->hex);
    free(a->callsign);
    free(a->squawk);
    free(a->last_subtype);
    memset(a, 0, sizeof(*a));
    a->slot = -1;
}

static bool adsb_aircraft_copy(AdsbAircraft *dst, const AdsbAircraft *src)
{
    *dst = *src;
    dst->hex = adsb_strdup(src->hex);
    dst->callsign = adsb_strdup(src->callsign);
    dst->squawk = adsb_strdup(src->squawk);
    dst->last_subtype = adsb_strdup(src->last_subtype);
    if ((src->hex != NULL && dst->hex == NULL) ||
        (src->callsign != NULL && dst->callsign == NULL) ||
        (src->squawk != NULL && dst->squawk == NULL) ||
        (src->last_subtype != NULL && dst->last_subtype == NULL))
    {
        adsb_aircraft_clear(dst);
        return false;
    }
    return true;
}

static AdsbAircraft *adsb_find_locked(AdsbTrackerModule *t, const char *hex)
{
    size_t i;
    for (i = 0U; i < t->aircraft_count; ++i)
        if (strcmp(t->aircraft[i].hex, hex) == 0)
            return &t->aircraft[i];
    return NULL;
}

/* Python _update_slot_assignments_locked. */
static void adsb_update_slots_locked(AdsbTrackerModule *t)
{
    size_t order[ADSB_SLOT_COUNT];
    size_t kept = 0U;
    size_t i;
    /* Stable selection of the 10 nearest in-range records (ties keep
     * insertion order, like Python's stable sort over dict order). */
    for (i = 0U; i < t->aircraft_count; ++i)
    {
        const AdsbAircraft *a = &t->aircraft[i];
        size_t at;
        if (!a->in_range || !a->has_geometry)
            continue;
        if (kept == ADSB_SLOT_COUNT &&
            !(a->range_km < t->aircraft[order[kept - 1U]].range_km))
            continue;
        at = kept < ADSB_SLOT_COUNT ? kept : ADSB_SLOT_COUNT - 1U;
        while (at > 0U && a->range_km < t->aircraft[order[at - 1U]].range_km)
        {
            order[at] = order[at - 1U];
            --at;
        }
        order[at] = i;
        if (kept < ADSB_SLOT_COUNT)
            ++kept;
    }
    for (i = 0U; i < t->aircraft_count; ++i)
    {
        size_t k;
        bool keeper = false;
        if (t->aircraft[i].slot < 0)
            continue;
        for (k = 0U; k < kept; ++k)
            if (order[k] == i)
                keeper = true;
        if (!keeper)
            t->aircraft[i].slot = -1;
    }
    for (i = 0U; i < kept; ++i)
    {
        AdsbAircraft *a = &t->aircraft[order[i]];
        int slot;
        if (a->slot >= 0)
            continue;
        for (slot = 0; slot < (int)ADSB_SLOT_COUNT; ++slot)
        {
            size_t j;
            bool used = false;
            for (j = 0U; j < t->aircraft_count; ++j)
                if (t->aircraft[j].slot == slot)
                    used = true;
            if (!used)
            {
                a->slot = slot;
                break;
            }
        }
    }
}

/* Python _update_motion_state_locked. */
static void adsb_update_motion_locked(AdsbAircraft *row, double now,
                                      double east, double north, double up)
{
    bool has_prev = row->has_geometry;
    bool has_derived = false;
    bool has_track = false;
    double de = 0.0, dn = 0.0, du = 0.0;
    double te = 0.0, tn = 0.0, tu = 0.0;
    double ve, vn, vu;
    if (has_prev)
    {
        const double a = ADSB_POSITION_SMOOTHING_ALPHA;
        east = (a * east) + ((1.0 - a) * row->east_smooth_m);
        north = (a * north) + ((1.0 - a) * row->north_smooth_m);
        up = (a * up) + ((1.0 - a) * row->up_smooth_m);
        {
            double dt = now - row->geometry_time;
            if (0.05 <= dt && dt <= 60.0)
            {
                de = (east - row->east_smooth_m) / dt;
                dn = (north - row->north_smooth_m) / dt;
                du = (up - row->up_smooth_m) / dt;
                has_derived = true;
            }
        }
    }
    if (row->gs_kt.present && row->track_deg.present)
    {
        double vrate = row->vrate_fpm.present ? row->vrate_fpm.value : 0.0;
        adsb_velocity_from_track(row->gs_kt.value, row->track_deg.value, &te,
                                 &tn);
        tu = vrate * 0.00508;
        has_track = true;
    }
    if (has_derived && has_track)
    {
        ve = (0.65 * de) + (0.35 * te);
        vn = (0.65 * dn) + (0.35 * tn);
        vu = (0.65 * du) + (0.35 * tu);
    }
    else if (has_derived)
    {
        ve = de;
        vn = dn;
        vu = du;
    }
    else if (has_track)
    {
        ve = te;
        vn = tn;
        vu = tu;
    }
    else
    {
        ve = has_prev ? row->vel_east_mps : 0.0;
        vn = has_prev ? row->vel_north_mps : 0.0;
        vu = has_prev ? row->vel_up_mps : 0.0;
    }
    if (has_prev)
    {
        const double a = ADSB_VELOCITY_SMOOTHING_ALPHA;
        ve = (a * ve) + ((1.0 - a) * row->vel_east_mps);
        vn = (a * vn) + ((1.0 - a) * row->vel_north_mps);
        vu = (a * vu) + ((1.0 - a) * row->vel_up_mps);
    }
    row->east_m = east;
    row->north_m = north;
    row->up_m = up;
    row->east_smooth_m = east;
    row->north_smooth_m = north;
    row->up_smooth_m = up;
    row->geometry_time = now;
    row->vel_east_mps = ve;
    row->vel_north_mps = vn;
    row->vel_up_mps = vu;
    row->has_geometry = true;
}

static bool adsb_replace_string(char **slot, const char *value)
{
    char *copy = adsb_strdup(value);
    if (copy == NULL)
        return false;
    free(*slot);
    *slot = copy;
    return true;
}

/*
 * Python _ingest_basesation_line on already-coerced parts.
 * Returns 1 accepted, 0 rejected, -1 out of memory.
 */
static int adsb_ingest_parts_locked(AdsbTrackerModule *t,
                                    const AdsbParts *parts, double now)
{
    char **p = parts->items;
    size_t n = parts->count;
    char *hex;
    size_t k;
    AdsbAircraft *row;
    const char *callsign;
    const char *squawk;
    const char *is_ground;
    AdsbOptionalDouble alt_ft, gs_kt, track_deg, lat, lon, vrate_fpm;
    if (n < 5U || strcmp(p[0], "MSG") != 0)
        return 0;
    if (p[4][0] == '\0')
        return 0;
    hex = adsb_strdup(p[4]);
    if (hex == NULL)
        return -1;
    for (k = 0U; hex[k] != '\0'; ++k)
        if (hex[k] >= 'a' && hex[k] <= 'z')
            hex[k] = (char)(hex[k] - 'a' + 'A');

    callsign = (n > 10U && p[10][0] != '\0') ? p[10] : NULL;
    alt_ft = n > 11U ? py_safe_float(p[11]) : (AdsbOptionalDouble){false, 0};
    gs_kt = n > 12U ? py_safe_float(p[12]) : (AdsbOptionalDouble){false, 0};
    track_deg = n > 13U ? py_safe_float(p[13])
                        : (AdsbOptionalDouble){false, 0};
    lat = n > 14U ? py_safe_float(p[14]) : (AdsbOptionalDouble){false, 0};
    lon = n > 15U ? py_safe_float(p[15]) : (AdsbOptionalDouble){false, 0};
    vrate_fpm = n > 16U ? py_safe_float(p[16])
                        : (AdsbOptionalDouble){false, 0};
    squawk = (n > 17U && p[17][0] != '\0') ? p[17] : NULL;
    is_ground = (n > 21U && p[21][0] != '\0') ? p[21] : NULL;

    row = adsb_find_locked(t, hex);
    if (row == NULL)
    {
        if (t->aircraft_count == t->aircraft_capacity)
        {
            size_t capacity = t->aircraft_capacity == 0U
                                  ? 16U : t->aircraft_capacity * 2U;
            AdsbAircraft *grown = (AdsbAircraft *)realloc(
                t->aircraft, capacity * sizeof(*grown));
            if (grown == NULL)
            {
                free(hex);
                return -1;
            }
            t->aircraft = grown;
            t->aircraft_capacity = capacity;
        }
        row = &t->aircraft[t->aircraft_count];
        memset(row, 0, sizeof(*row));
        row->slot = -1;
        row->hex = hex;
        row->last_subtype = adsb_strdup("");
        if (row->last_subtype == NULL)
        {
            free(hex);
            row->hex = NULL;
            return -1;
        }
        ++t->aircraft_count;
    }
    else
        free(hex);

    if (callsign != NULL && !adsb_replace_string(&row->callsign, callsign))
        return -1;
    if (squawk != NULL && !adsb_replace_string(&row->squawk, squawk))
        return -1;
    if (!adsb_replace_string(&row->last_subtype, n > 1U ? p[1] : ""))
        return -1;
    if (alt_ft.present)
        row->alt_ft = alt_ft;
    if (gs_kt.present)
        row->gs_kt = gs_kt;
    if (track_deg.present)
        row->track_deg = track_deg;
    if (lat.present)
        row->lat = lat;
    if (lon.present)
        row->lon = lon;
    if (vrate_fpm.present)
        row->vrate_fpm = vrate_fpm;
    if (is_ground != NULL &&
        (strcmp(is_ground, "0") == 0 || strcmp(is_ground, "1") == 0))
    {
        row->has_on_ground = true;
        row->on_ground = strcmp(is_ground, "1") == 0;
    }
    row->last_update = now;

    {
        bool has_position = row->lat.present && row->lon.present;
        double own_alt_m = t->has_own_alt_m ? t->own_alt_m : 0.0;
        double geoid_sep_m = t->altitude_shim.geoid_sep_m;
        if (has_position && t->has_own_lat && t->has_own_lon)
        {
            double target_h_m;
            double own_h_m = own_alt_m + geoid_sep_m;
            if (row->alt_ft.present)
            {
                if (t->altitude_shim.enabled)
                    target_h_m = AdsbTracker_baro_to_geo_height_m(
                        row->alt_ft.value, t->altitude_shim.qnh_hpa,
                        t->altitude_shim.baro_bias_ft, geoid_sep_m,
                        t->altitude_shim.clamp_ft_min,
                        t->altitude_shim.clamp_ft_max);
                else
                    target_h_m = row->alt_ft.value * 0.3048;
            }
            else
                target_h_m = own_alt_m + geoid_sep_m;
            if (t->geometry_mode == ADSB_GEOMETRY_ECEF)
            {
                double ox, oy, oz, tx, ty, tz, east, north, up, az, el, rng;
                adsb_geodetic_to_ecef(t->own_lat, t->own_lon, own_h_m, &ox,
                                      &oy, &oz);
                adsb_geodetic_to_ecef(row->lat.value, row->lon.value,
                                      target_h_m, &tx, &ty, &tz);
                adsb_ecef_to_enu(tx - ox, ty - oy, tz - oz, t->own_lat,
                                 t->own_lon, &east, &north, &up);
                adsb_az_el_from_enu(east, north, up, &az, &el, &rng);
                adsb_update_motion_locked(row, now, east, north, up);
                row->range_km = rng / 1000.0;
                row->bearing_deg = az;
                row->pan_deg = az;
                row->tilt_deg = row->alt_ft.present ? el : 0.0;
            }
            else
            {
                double range_km = adsb_haversine_km(
                    t->own_lat, t->own_lon, row->lat.value, row->lon.value);
                double bearing = adsb_bearing_deg(
                    t->own_lat, t->own_lon, row->lat.value, row->lon.value);
                double dz = target_h_m - own_h_m;
                double horiz_m = py_max(1.0, range_km * 1000.0);
                double bearing_rad = adsb_radians(bearing);
                double east = horiz_m * sin(bearing_rad);
                double north = horiz_m * cos(bearing_rad);
                adsb_update_motion_locked(row, now, east, north, dz);
                row->range_km = range_km;
                row->bearing_deg = bearing;
                row->pan_deg = bearing;
                row->tilt_deg = row->alt_ft.present
                                    ? adsb_degrees(atan2(dz, horiz_m)) : 0.0;
            }
            row->in_range = row->range_km <= t->max_radius_km;
        }
        else if (!has_position)
            row->in_range = false;
    }
    adsb_update_slots_locked(t);
    return 1;
}

/* Decoded single line -> counters + ingest.  1 / 0 / -1 as above. */
static int adsb_ingest_text_locked(AdsbTrackerModule *t, const char *text,
                                   double now)
{
    AdsbParts parts;
    int rc;
    if (!adsb_coerce_parts(text, &parts))
    {
        adsb_set_error_locked(t, "out of memory parsing SBS line%s", NULL);
        return -1;
    }
    rc = adsb_ingest_parts_locked(t, &parts, now);
    adsb_parts_free(&parts);
    if (rc == 1)
        ++t->lines_parsed;
    else if (rc == 0)
        ++t->lines_rejected;
    else
        adsb_set_error_locked(t, "out of memory storing aircraft%s", NULL);
    return rc;
}

/* Python _purge_stale (now supplied). */
static void adsb_purge_locked(AdsbTrackerModule *t, double now)
{
    size_t i = 0U;
    while (i < t->aircraft_count)
    {
        if ((now - t->aircraft[i].last_update) > t->max_track_age_sec)
        {
            adsb_aircraft_clear(&t->aircraft[i]);
            if (i + 1U < t->aircraft_count)
                memmove(&t->aircraft[i], &t->aircraft[i + 1U],
                        (t->aircraft_count - i - 1U) * sizeof(*t->aircraft));
            --t->aircraft_count;
        }
        else
            ++i;
    }
    adsb_update_slots_locked(t);
}

/* Datagram handling: returns accepted line count. */
static size_t adsb_ingest_datagram_locked(AdsbTrackerModule *t,
                                          const unsigned char *data,
                                          size_t length, double now)
{
    size_t decoded_length = 0U;
    char *decoded = adsb_utf8_decode_ignore(data, length, &decoded_length);
    size_t start;
    size_t end;
    size_t accepted = 0U;
    size_t line_start;
    size_t i;
    if (decoded == NULL)
    {
        adsb_set_error_locked(t, "out of memory decoding datagram%s", NULL);
        return 0U;
    }
    py_strip_range(decoded, decoded_length, &start, &end);
    if (start == end)
    {
        free(decoded);
        return 0U;
    }
    ++t->datagrams_received;
    t->last_rx_time = now;
    t->has_last_rx_time = true;
    line_start = start;
    for (i = start; i <= end; ++i)
    {
        if (i == end || decoded[i] == '\n' || decoded[i] == '\r')
        {
            size_t s0;
            size_t e0;
            py_strip_range(decoded + line_start, i - line_start, &s0, &e0);
            if (e0 > s0)
            {
                const char *line = decoded + line_start + s0;
                size_t line_length = e0 - s0;
                if (memchr(line, '\0', line_length) != NULL)
                    ++t->lines_rejected; /* embedded NUL: garbage */
                else
                {
                    char saved = decoded[line_start + e0];
                    decoded[line_start + e0] = '\0';
                    if (adsb_ingest_text_locked(t, line, now) == 1)
                        ++accepted;
                    decoded[line_start + e0] = saved;
                }
            }
            line_start = i + 1U;
        }
    }
    free(decoded);
    adsb_purge_locked(t, now);
    return accepted;
}

/* ------------------------------------------------------------------ */
/* Socket / thread                                                     */
/* ------------------------------------------------------------------ */

static int adsb_open_socket(const char *host, int port, int *bound_port,
                            char *error, size_t error_capacity)
{
    struct addrinfo hints;
    struct addrinfo *result = NULL;
    char port_text[16];
    int fd;
    int one = 1;
    int rc;
    struct timeval timeout;
    struct sockaddr_in bound;
    socklen_t bound_length = sizeof(bound);
    char detail[128];
    if (port < 0 || port > 65535)
    {
        (void)snprintf(error, error_capacity, "invalid UDP port %d", port);
        return -1;
    }
    (void)snprintf(port_text, sizeof(port_text), "%d", port);
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_flags = AI_PASSIVE | AI_NUMERICSERV;
    rc = getaddrinfo(host[0] == '\0' ? NULL : host, port_text, &hints,
                     &result);
    if (rc != 0 || result == NULL)
    {
        (void)snprintf(error, error_capacity, "resolve '%s' failed: %s", host,
                       rc != 0 ? gai_strerror(rc) : "no address");
        if (result != NULL)
            freeaddrinfo(result);
        return -1;
    }
    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
    {
        adsb_errno_text(errno, detail, sizeof(detail));
        (void)snprintf(error, error_capacity, "socket() failed: %s", detail);
        freeaddrinfo(result);
        return -1;
    }
    (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
    (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    if (bind(fd, result->ai_addr, result->ai_addrlen) != 0)
    {
        adsb_errno_text(errno, detail, sizeof(detail));
        (void)snprintf(error, error_capacity, "bind %s:%d failed: %s", host,
                       port, detail);
        freeaddrinfo(result);
        (void)close(fd);
        return -1;
    }
    freeaddrinfo(result);
    timeout.tv_sec = (time_t)ADSB_RX_TIMEOUT_SEC;
    timeout.tv_usec = (suseconds_t)((ADSB_RX_TIMEOUT_SEC -
                                     (double)timeout.tv_sec) * 1e6);
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) !=
        0)
    {
        adsb_errno_text(errno, detail, sizeof(detail));
        (void)snprintf(error, error_capacity, "SO_RCVTIMEO failed: %s",
                       detail);
        (void)close(fd);
        return -1;
    }
    if (getsockname(fd, (struct sockaddr *)&bound, &bound_length) == 0)
        *bound_port = (int)ntohs(bound.sin_port);
    else
        *bound_port = port;
    return fd;
}

static void adsb_wait(AdsbTrackerModule *t, double seconds)
{
    struct timespec deadline;
    (void)clock_gettime(CLOCK_REALTIME, &deadline);
    deadline.tv_sec += (time_t)seconds;
    deadline.tv_nsec += (long)((seconds - floor(seconds)) * 1e9);
    if (deadline.tv_nsec >= 1000000000L)
    {
        ++deadline.tv_sec;
        deadline.tv_nsec -= 1000000000L;
    }
    (void)pthread_mutex_lock(&t->mutex);
    if (!t->stop_requested)
        (void)pthread_cond_timedwait(&t->stop_condition, &t->mutex,
                                     &deadline);
    (void)pthread_mutex_unlock(&t->mutex);
}

static void *adsb_rx_thread(void *context)
{
    AdsbTrackerModule *t = (AdsbTrackerModule *)context;
    unsigned char *buffer = (unsigned char *)malloc(ADSB_DATAGRAM_MAX + 1U);
    double last_rate_t = AdsbTrackerModule_now();
    uint64_t last_count;
    (void)pthread_mutex_lock(&t->mutex);
    last_count = t->datagrams_received;
    if (buffer == NULL)
        adsb_set_error_locked(t, "out of memory for receive buffer%s", NULL);
    (void)pthread_mutex_unlock(&t->mutex);
    while (buffer != NULL && atomic_load(&t->running))
    {
        double now = AdsbTrackerModule_now();
        ssize_t received;
        int saved_errno;
        (void)pthread_mutex_lock(&t->mutex);
        if (now - last_rate_t >= 1.0)
        {
            double interval = py_max(1e-6, now - last_rate_t);
            double inst = (double)(t->datagrams_received - last_count) /
                          interval;
            t->rx_rate_ema = (1.0 - ADSB_RX_RATE_EMA_ALPHA) * t->rx_rate_ema +
                             ADSB_RX_RATE_EMA_ALPHA * inst;
            last_rate_t = now;
            last_count = t->datagrams_received;
        }
        (void)pthread_mutex_unlock(&t->mutex);

        if (t->socket_fd < 0)
        {
            char error[ADSB_ERROR_CAPACITY];
            int bound_port = -1;
            int fd = adsb_open_socket(t->udp_host, t->udp_port, &bound_port,
                                      error, sizeof(error));
            (void)pthread_mutex_lock(&t->mutex);
            if (fd >= 0)
            {
                t->socket_fd = fd;
                t->socket_ok = true;
                t->bound_port = bound_port;
                (void)pthread_mutex_unlock(&t->mutex);
                continue;
            }
            ++t->socket_errors;
            (void)snprintf(t->last_error, sizeof(t->last_error), "%s", error);
            adsb_purge_locked(t, AdsbTrackerModule_now());
            (void)pthread_mutex_unlock(&t->mutex);
            adsb_wait(t, ADSB_REBIND_DELAY_SEC);
            continue;
        }

        received = recvfrom(t->socket_fd, buffer, ADSB_DATAGRAM_MAX, 0, NULL,
                            NULL);
        saved_errno = errno;
        if (!atomic_load(&t->running))
            break;
        if (received > 0)
        {
            (void)pthread_mutex_lock(&t->mutex);
            (void)adsb_ingest_datagram_locked(t, buffer, (size_t)received,
                                              AdsbTrackerModule_now());
            (void)pthread_mutex_unlock(&t->mutex);
        }
        else if (received == 0)
        {
            /* empty datagram: Python `if not line: continue` */
        }
        else if (saved_errno == EAGAIN || saved_errno == EWOULDBLOCK ||
                 saved_errno == EINTR)
        {
            (void)pthread_mutex_lock(&t->mutex);
            adsb_purge_locked(t, AdsbTrackerModule_now());
            (void)pthread_mutex_unlock(&t->mutex);
        }
        else
        {
            char detail[128];
            adsb_errno_text(saved_errno, detail, sizeof(detail));
            (void)pthread_mutex_lock(&t->mutex);
            ++t->socket_errors;
            adsb_set_error_locked(t, "recvfrom failed: %s", detail);
            (void)close(t->socket_fd);
            t->socket_fd = -1;
            t->socket_ok = false;
            t->bound_port = -1;
            adsb_purge_locked(t, AdsbTrackerModule_now());
            (void)pthread_mutex_unlock(&t->mutex);
        }
    }
    (void)pthread_mutex_lock(&t->mutex);
    if (t->socket_fd >= 0)
        (void)close(t->socket_fd);
    t->socket_fd = -1;
    t->socket_ok = false;
    t->bound_port = -1;
    (void)pthread_mutex_unlock(&t->mutex);
    if (buffer == NULL)
        atomic_store(&t->running, false);
    free(buffer);
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Public API                                                          */
/* ------------------------------------------------------------------ */

bool AdsbTrackerModule_init(AdsbTrackerModule *tracker, const char *host,
                            int port, double max_track_age_sec,
                            double max_radius_km)
{
    int written;
    if (tracker == NULL)
        return false;
    memset(tracker, 0, sizeof(*tracker));
    tracker->socket_fd = -1;
    tracker->bound_port = -1;
    written = snprintf(tracker->udp_host, sizeof(tracker->udp_host), "%s",
                       host == NULL ? "0.0.0.0" : host);
    if (written < 0 || (size_t)written >= sizeof(tracker->udp_host))
        return false;
    tracker->udp_port = port;
    tracker->max_track_age_sec = py_max(1.0, max_track_age_sec);
    tracker->max_radius_km = py_max(0.1, max_radius_km);
    tracker->geometry_mode = ADSB_GEOMETRY_ECEF;
    tracker->altitude_shim.enabled = true;
    tracker->altitude_shim.qnh_hpa = 1013.25;
    tracker->altitude_shim.baro_bias_ft = 0.0;
    tracker->altitude_shim.geoid_sep_m = 0.0;
    tracker->altitude_shim.clamp_ft_min = -2000.0;
    tracker->altitude_shim.clamp_ft_max = 60000.0;
    tracker->display.smoothing_sec = 0.35;
    tracker->display.prediction_hold_sec = 1.0;
    tracker->display.drop_after_sec = 2.0;
    tracker->ppi = AdsbPpiConfig_default();
    if (pthread_mutex_init(&tracker->mutex, NULL) != 0)
        return false;
    if (pthread_cond_init(&tracker->stop_condition, NULL) != 0)
    {
        (void)pthread_mutex_destroy(&tracker->mutex);
        return false;
    }
    tracker->mutex_initialized = true;
    atomic_init(&tracker->running, false);
    return true;
}

bool AdsbTrackerModule_init_default(AdsbTrackerModule *tracker)
{
    return AdsbTrackerModule_init(tracker, "0.0.0.0", 30003, 15.0, 20.0);
}

void AdsbTrackerModule_set_geometry_mode(AdsbTrackerModule *tracker,
                                         const char *mode)
{
    size_t start = 0U;
    size_t end = 0U;
    bool ecef;
    if (tracker == NULL || !tracker->mutex_initialized)
        return;
    if (mode != NULL)
        py_strip_range(mode, strlen(mode), &start, &end);
    ecef = mode != NULL && end > start &&
           (mode[start] == 'e' || mode[start] == 'E');
    (void)pthread_mutex_lock(&tracker->mutex);
    tracker->geometry_mode = ecef ? ADSB_GEOMETRY_ECEF
                                  : ADSB_GEOMETRY_SPHERICAL;
    (void)pthread_mutex_unlock(&tracker->mutex);
}

void AdsbTrackerModule_configure_altitude_shim(
    AdsbTrackerModule *tracker, bool set_enabled, bool enabled,
    bool set_qnh_hpa, double qnh_hpa, bool set_baro_bias_ft,
    double baro_bias_ft, bool set_geoid_sep_m, double geoid_sep_m,
    bool set_clamp_ft, double clamp_ft_low, double clamp_ft_high)
{
    if (tracker == NULL || !tracker->mutex_initialized)
        return;
    (void)pthread_mutex_lock(&tracker->mutex);
    if (set_enabled)
        tracker->altitude_shim.enabled = enabled;
    if (set_qnh_hpa)
        tracker->altitude_shim.qnh_hpa = qnh_hpa;
    if (set_baro_bias_ft)
        tracker->altitude_shim.baro_bias_ft = baro_bias_ft;
    if (set_geoid_sep_m)
        tracker->altitude_shim.geoid_sep_m = geoid_sep_m;
    if (set_clamp_ft)
    {
        tracker->altitude_shim.clamp_ft_min = py_min(clamp_ft_low,
                                                     clamp_ft_high);
        tracker->altitude_shim.clamp_ft_max = py_max(clamp_ft_low,
                                                     clamp_ft_high);
    }
    (void)pthread_mutex_unlock(&tracker->mutex);
}

void AdsbTrackerModule_configure_display_smoothing(
    AdsbTrackerModule *tracker, bool set_smoothing_sec, double smoothing_sec,
    bool set_prediction_hold_sec, double prediction_hold_sec,
    bool set_drop_after_sec, double drop_after_sec)
{
    if (tracker == NULL || !tracker->mutex_initialized)
        return;
    (void)pthread_mutex_lock(&tracker->mutex);
    if (set_smoothing_sec)
        tracker->display.smoothing_sec = py_max(0.0, smoothing_sec);
    if (set_prediction_hold_sec)
        tracker->display.prediction_hold_sec = py_max(0.0,
                                                      prediction_hold_sec);
    if (set_drop_after_sec)
        tracker->display.drop_after_sec = py_max(0.0, drop_after_sec);
    (void)pthread_mutex_unlock(&tracker->mutex);
}

void AdsbTrackerModule_set_own_gps(AdsbTrackerModule *tracker, bool has_lat,
                                   double lat, bool has_lon, double lon,
                                   bool has_alt_m, double alt_m,
                                   bool has_course_deg, double course_deg)
{
    if (tracker == NULL || !tracker->mutex_initialized)
        return;
    (void)pthread_mutex_lock(&tracker->mutex);
    tracker->has_own_lat = has_lat;
    tracker->own_lat = has_lat ? lat : 0.0;
    tracker->has_own_lon = has_lon;
    tracker->own_lon = has_lon ? lon : 0.0;
    tracker->has_own_alt_m = has_alt_m;
    tracker->own_alt_m = has_alt_m ? alt_m : 0.0;
    tracker->has_own_course_deg = has_course_deg;
    tracker->own_course_deg = has_course_deg ? course_deg : 0.0;
    (void)pthread_mutex_unlock(&tracker->mutex);
}

bool AdsbTrackerModule_start(AdsbTrackerModule *tracker)
{
    char error[ADSB_ERROR_CAPACITY];
    int bound_port = -1;
    int fd;
    if (tracker == NULL || !tracker->mutex_initialized)
        return false;
    if (atomic_load(&tracker->running))
        return true;
    if (tracker->rx_thread_started)
    {
        (void)pthread_join(tracker->rx_thread, NULL);
        tracker->rx_thread_started = false;
    }
    fd = adsb_open_socket(tracker->udp_host, tracker->udp_port, &bound_port,
                          error, sizeof(error));
    if (fd < 0)
    {
        (void)pthread_mutex_lock(&tracker->mutex);
        ++tracker->socket_errors;
        tracker->socket_ok = false;
        (void)snprintf(tracker->last_error, sizeof(tracker->last_error), "%s",
                       error);
        (void)pthread_mutex_unlock(&tracker->mutex);
        return false;
    }
    (void)pthread_mutex_lock(&tracker->mutex);
    tracker->socket_fd = fd;
    tracker->socket_ok = true;
    tracker->bound_port = bound_port;
    tracker->stop_requested = false;
    tracker->last_error[0] = '\0';
    (void)pthread_mutex_unlock(&tracker->mutex);
    atomic_store(&tracker->running, true);
    if (pthread_create(&tracker->rx_thread, NULL, adsb_rx_thread, tracker) !=
        0)
    {
        atomic_store(&tracker->running, false);
        (void)pthread_mutex_lock(&tracker->mutex);
        (void)close(tracker->socket_fd);
        tracker->socket_fd = -1;
        tracker->socket_ok = false;
        tracker->bound_port = -1;
        adsb_set_error_locked(tracker, "pthread_create failed%s", NULL);
        (void)pthread_mutex_unlock(&tracker->mutex);
        return false;
    }
    tracker->rx_thread_started = true;
    return true;
}

void AdsbTrackerModule_stop(AdsbTrackerModule *tracker)
{
    if (tracker == NULL || !tracker->mutex_initialized)
        return;
    atomic_store(&tracker->running, false);
    (void)pthread_mutex_lock(&tracker->mutex);
    tracker->stop_requested = true;
    (void)pthread_cond_broadcast(&tracker->stop_condition);
    /* Wake a blocked recvfrom() promptly (Linux); the receive timeout is
     * the fallback.  The fd is only closed by its owner under this mutex. */
    if (tracker->socket_fd >= 0)
        (void)shutdown(tracker->socket_fd, SHUT_RDWR);
    (void)pthread_mutex_unlock(&tracker->mutex);
    if (tracker->rx_thread_started)
    {
        (void)pthread_join(tracker->rx_thread, NULL);
        tracker->rx_thread_started = false;
    }
}

void AdsbTrackerModule_destroy(AdsbTrackerModule *tracker)
{
    size_t i;
    if (tracker == NULL || !tracker->mutex_initialized)
        return;
    AdsbTrackerModule_stop(tracker);
    for (i = 0U; i < tracker->aircraft_count; ++i)
        adsb_aircraft_clear(&tracker->aircraft[i]);
    free(tracker->aircraft);
    tracker->aircraft = NULL;
    tracker->aircraft_count = 0U;
    tracker->aircraft_capacity = 0U;
    (void)pthread_cond_destroy(&tracker->stop_condition);
    (void)pthread_mutex_destroy(&tracker->mutex);
    tracker->mutex_initialized = false;
}

bool AdsbTrackerModule_ingest_line(AdsbTrackerModule *tracker,
                                   const char *line, bool has_now, double now)
{
    size_t decoded_length = 0U;
    char *decoded;
    int rc;
    if (tracker == NULL || !tracker->mutex_initialized || line == NULL)
        return false;
    if (!has_now)
        now = AdsbTrackerModule_now();
    decoded = adsb_utf8_decode_ignore((const unsigned char *)line,
                                      strlen(line), &decoded_length);
    if (decoded == NULL)
        return false;
    (void)pthread_mutex_lock(&tracker->mutex);
    rc = adsb_ingest_text_locked(tracker, decoded, now);
    (void)pthread_mutex_unlock(&tracker->mutex);
    free(decoded);
    return rc == 1;
}

size_t AdsbTrackerModule_ingest_datagram(AdsbTrackerModule *tracker,
                                         const void *data, size_t length,
                                         bool has_now, double now)
{
    size_t accepted;
    if (tracker == NULL || !tracker->mutex_initialized ||
        (data == NULL && length != 0U))
        return 0U;
    if (!has_now)
        now = AdsbTrackerModule_now();
    (void)pthread_mutex_lock(&tracker->mutex);
    accepted = adsb_ingest_datagram_locked(
        tracker, (const unsigned char *)data, length, now);
    (void)pthread_mutex_unlock(&tracker->mutex);
    return accepted;
}

void AdsbTrackerModule_purge_stale(AdsbTrackerModule *tracker, bool has_now,
                                   double now)
{
    if (tracker == NULL || !tracker->mutex_initialized)
        return;
    if (!has_now)
        now = AdsbTrackerModule_now();
    (void)pthread_mutex_lock(&tracker->mutex);
    adsb_purge_locked(tracker, now);
    (void)pthread_mutex_unlock(&tracker->mutex);
}

static void adsb_fill_diag_locked(AdsbTrackerModule *t, double now,
                                  AdsbDiagnostics *d)
{
    memset(d, 0, sizeof(*d));
    (void)snprintf(d->udp_host, sizeof(d->udp_host), "%s", t->udp_host);
    d->udp_port = t->udp_port;
    d->bound_port = t->bound_port;
    d->running = atomic_load(&t->running);
    d->socket_ok = t->socket_ok;
    d->datagrams_received = t->datagrams_received;
    d->lines_parsed = t->lines_parsed;
    d->lines_rejected = t->lines_rejected;
    d->socket_errors = t->socket_errors;
    d->has_last_rx_age_sec = t->has_last_rx_time;
    if (t->has_last_rx_time)
        d->last_rx_age_sec = py_max(0.0, now - t->last_rx_time);
    d->rx_rate_hz_ema = t->rx_rate_ema;
    (void)snprintf(d->last_error, sizeof(d->last_error), "%s", t->last_error);
    d->aircraft_count = t->aircraft_count;
    d->timestamp = now;
    d->timestamp_wall = adsb_wall_now();
}

bool AdsbTrackerModule_get_diagnostics(AdsbTrackerModule *tracker,
                                       AdsbDiagnostics *diagnostics)
{
    double now;
    if (tracker == NULL || diagnostics == NULL ||
        !tracker->mutex_initialized)
        return false;
    now = AdsbTrackerModule_now();
    (void)pthread_mutex_lock(&tracker->mutex);
    adsb_fill_diag_locked(tracker, now, diagnostics);
    (void)pthread_mutex_unlock(&tracker->mutex);
    return true;
}

/* Python _predict_row_locked + _interpolate_display_row_locked for a row
 * whose stored _in_range is true.  Returns false when dropped. */
static bool adsb_display_row_locked(AdsbTrackerModule *t, AdsbAircraft *row,
                                    double now, AdsbAircraft *out)
{
    double east, north, up, az, el, rng, age;
    if (!row->has_geometry)
        return true; /* Python: returns predicted == row copy */
    {
        double hold = py_max(0.0, t->display.prediction_hold_sec);
        double dt = py_max(0.0, py_min(py_min(now - row->geometry_time,
                                              ADSB_MAX_PREDICTION_SEC),
                                       hold));
        east = row->east_smooth_m + row->vel_east_mps * dt;
        north = row->north_smooth_m + row->vel_north_mps * dt;
        up = row->up_smooth_m + row->vel_up_mps * dt;
        out->prediction_age_sec = dt;
    }
    age = py_max(0.0, now - row->last_update);
    {
        double drop_after = py_max(0.0, t->display.drop_after_sec);
        if (drop_after > 0.0 && age > drop_after)
            return false;
    }
    if (!row->has_display)
    {
        row->display_east_m = east;
        row->display_north_m = north;
        row->display_up_m = up;
    }
    else
    {
        double frame_dt = py_max(0.0, py_min(now - row->display_time, 1.0));
        double smoothing = py_max(0.0, t->display.smoothing_sec);
        double blend = smoothing <= 1e-6 ? 1.0
                                         : 1.0 - exp(-frame_dt / smoothing);
        row->display_east_m = row->display_east_m +
                              (east - row->display_east_m) * blend;
        row->display_north_m = row->display_north_m +
                               (north - row->display_north_m) * blend;
        row->display_up_m = row->display_up_m +
                            (up - row->display_up_m) * blend;
    }
    row->display_time = now;
    row->has_display = true;
    adsb_az_el_from_enu(row->display_east_m, row->display_north_m,
                        row->display_up_m, &az, &el, &rng);
    out->display_east_m = row->display_east_m;
    out->display_north_m = row->display_north_m;
    out->display_up_m = row->display_up_m;
    out->display_time = now;
    out->has_display = true;
    out->east_m = row->display_east_m;
    out->north_m = row->display_north_m;
    out->up_m = row->display_up_m;
    out->range_km = rng / 1000.0;
    out->bearing_deg = az;
    out->pan_deg = az;
    out->tilt_deg = row->alt_ft.present ? el : 0.0;
    out->in_range = out->range_km <= t->max_radius_km;
    return true;
}

static int adsb_compare_snapshot(const void *left, const void *right)
{
    const AdsbAircraft *a = (const AdsbAircraft *)left;
    const AdsbAircraft *b = (const AdsbAircraft *)right;
    double ra = a->has_geometry ? a->range_km : INFINITY;
    double rb = b->has_geometry ? b->range_km : INFINITY;
    if (a->listed != b->listed)
        return a->listed ? -1 : 1;
    if (ra < rb)
        return -1;
    if (ra > rb)
        return 1;
    return strcmp(a->hex, b->hex);
}

bool AdsbTrackerModule_get_snapshot_at(AdsbTrackerModule *tracker,
                                       bool has_now, double now,
                                       AdsbSnapshot *snapshot)
{
    size_t i;
    bool ok = true;
    if (snapshot != NULL)
        memset(snapshot, 0, sizeof(*snapshot));
    if (tracker == NULL || snapshot == NULL || !tracker->mutex_initialized)
        return false;
    if (!has_now)
        now = AdsbTrackerModule_now();
    (void)pthread_mutex_lock(&tracker->mutex);
    adsb_fill_diag_locked(tracker, now, &snapshot->diag);
    snapshot->geometry_mode = tracker->geometry_mode;
    snapshot->max_track_age_sec = tracker->max_track_age_sec;
    snapshot->max_radius_km = tracker->max_radius_km;
    snapshot->altitude_shim = tracker->altitude_shim;
    snapshot->display = tracker->display;
    snapshot->has_own_lat = tracker->has_own_lat;
    snapshot->own_lat = tracker->own_lat;
    snapshot->has_own_lon = tracker->has_own_lon;
    snapshot->own_lon = tracker->own_lon;
    snapshot->has_own_alt_m = tracker->has_own_alt_m;
    snapshot->own_alt_m = tracker->own_alt_m;
    snapshot->has_own_course_deg = tracker->has_own_course_deg;
    snapshot->own_course_deg = tracker->own_course_deg;
    if (tracker->aircraft_count != 0U)
    {
        snapshot->aircraft = (AdsbAircraft *)calloc(
            tracker->aircraft_count, sizeof(*snapshot->aircraft));
        if (snapshot->aircraft == NULL)
            ok = false;
    }
    for (i = 0U; ok && i < tracker->aircraft_count; ++i)
    {
        AdsbAircraft *row = &tracker->aircraft[i];
        AdsbAircraft *out = &snapshot->aircraft[snapshot->aircraft_count];
        double age;
        if (!adsb_aircraft_copy(out, row))
        {
            ok = false;
            break;
        }
        ++snapshot->aircraft_count;
        age = py_max(0.0, now - row->last_update);
        out->last_update_age_sec = age;
        out->stale = age > py_max(0.0, tracker->display.prediction_hold_sec);
        out->prediction_age_sec = 0.0;
        out->listed = false;
        out->range_available = row->has_geometry && tracker->has_own_lat &&
                               tracker->has_own_lon;
        if (row->in_range)
        {
            out->listed = adsb_display_row_locked(tracker, row, now, out);
            if (!out->listed)
                out->prediction_age_sec = 0.0;
            else
                ++snapshot->listed_count;
        }
    }
    (void)pthread_mutex_unlock(&tracker->mutex);
    if (!ok)
    {
        AdsbSnapshot_destroy(snapshot);
        return false;
    }
    if (snapshot->aircraft_count > 1U)
        qsort(snapshot->aircraft, snapshot->aircraft_count,
              sizeof(*snapshot->aircraft), adsb_compare_snapshot);
    return true;
}

bool AdsbTrackerModule_get_snapshot(AdsbTrackerModule *tracker,
                                    AdsbSnapshot *snapshot)
{
    return AdsbTrackerModule_get_snapshot_at(tracker, false, 0.0, snapshot);
}

void AdsbSnapshot_destroy(AdsbSnapshot *snapshot)
{
    size_t i;
    if (snapshot == NULL)
        return;
    for (i = 0U; i < snapshot->aircraft_count; ++i)
        adsb_aircraft_clear(&snapshot->aircraft[i]);
    free(snapshot->aircraft);
    memset(snapshot, 0, sizeof(*snapshot));
}

/* ------------------------------------------------------------------ */
/* PPI: configure_ppi / set_overlay_callback / render_ppi_overlay      */
/* ------------------------------------------------------------------ */

AdsbPpiConfig AdsbPpiConfig_default(void)
{
    AdsbPpiConfig config;
    memset(&config, 0, sizeof(config));
    config.enabled = true;
    config.north_up = true;
    config.opacity = 0.75;
    config.ring_count = 3;
    config.show_labels = true;
    return config;
}

void AdsbTrackerModule_configure_ppi(AdsbTrackerModule *tracker,
                                     const AdsbPpiConfig *config)
{
    AdsbPpiConfig normalised;
    if (tracker == NULL || !tracker->mutex_initialized || config == NULL)
        return;
    normalised = *config;
    if (normalised.has_radius_km)
        normalised.radius_km = py_max(0.1, normalised.radius_km);
    if (!(normalised.pixels_per_km > 0.0))
        normalised.pixels_per_km = 0.0;
    if (normalised.diameter_px < 0)
        normalised.diameter_px = 0;
    if (!(normalised.opacity >= 0.0))
        normalised.opacity = 0.0;
    if (normalised.opacity > 1.0)
        normalised.opacity = 1.0;
    if (normalised.ring_count < 0)
        normalised.ring_count = 0;
    (void)pthread_mutex_lock(&tracker->mutex);
    tracker->ppi = normalised;
    (void)pthread_mutex_unlock(&tracker->mutex);
}

bool AdsbTrackerModule_get_ppi_config(AdsbTrackerModule *tracker,
                                      AdsbPpiConfig *config)
{
    if (tracker == NULL || !tracker->mutex_initialized || config == NULL)
        return false;
    (void)pthread_mutex_lock(&tracker->mutex);
    *config = tracker->ppi;
    (void)pthread_mutex_unlock(&tracker->mutex);
    return true;
}

void AdsbTrackerModule_set_overlay_callback(AdsbTrackerModule *tracker,
                                            AdsbOverlayCallback callback,
                                            void *user_data)
{
    if (tracker == NULL || !tracker->mutex_initialized)
        return;
    (void)pthread_mutex_lock(&tracker->mutex);
    tracker->overlay_callback = callback;
    tracker->overlay_user_data = user_data;
    (void)pthread_mutex_unlock(&tracker->mutex);
}

void AdsbPpiScene_destroy(AdsbPpiScene *scene)
{
    if (scene == NULL)
        return;
    free(scene->blips);
    memset(scene, 0, sizeof(*scene));
}

/* Python _alt_color_bgr: blue at 0 ft, red at >= 40000 ft. */
static void adsb_alt_color_bgr(bool has_alt, double alt_ft, unsigned char out[3])
{
    double altitude = has_alt && isfinite(alt_ft) ? alt_ft : 0.0;
    double blend;
    if (altitude < 0.0)
        altitude = 0.0;
    if (altitude > 40000.0)
        altitude = 40000.0;
    blend = altitude / 40000.0;
    out[0] = (unsigned char)lround(255.0 * (1.0 - blend));
    out[1] = 0U;
    out[2] = (unsigned char)lround(255.0 * blend);
}

bool AdsbTrackerModule_build_ppi_scene(AdsbTrackerModule *tracker, int width,
                                       int height, const AdsbPpiOptions *options,
                                       const char *extra_info,
                                       AdsbPpiScene *scene)
{
    AdsbSnapshot snapshot;
    AdsbPpiConfig config;
    double max_radius_km;
    size_t i;

    if (scene != NULL)
        memset(scene, 0, sizeof(*scene));
    if (tracker == NULL || !tracker->mutex_initialized || scene == NULL ||
        width <= 0 || height <= 0)
        return false;
    /* Python takes the snapshot before checking `enabled`. */
    if (!AdsbTrackerModule_get_snapshot(tracker, &snapshot))
        return false;
    (void)pthread_mutex_lock(&tracker->mutex);
    config = tracker->ppi;
    max_radius_km = tracker->max_radius_km;
    (void)pthread_mutex_unlock(&tracker->mutex);

    scene->enabled = config.enabled;
    scene->north_up = options != NULL && options->has_north_up
                          ? options->north_up : config.north_up;
    if (options != NULL && options->has_radius_km)
        scene->radius_km = py_max(0.1, options->radius_km);
    else
        scene->radius_km = config.has_radius_km ? config.radius_km : max_radius_km;
    if (options != NULL && options->has_center)
    {
        scene->center_x = options->center_x;
        scene->center_y = options->center_y;
    }
    else if (config.has_center)
    {
        scene->center_x = config.center_x;
        scene->center_y = config.center_y;
    }
    else
    {
        scene->center_x = width / 2;
        scene->center_y = height / 2;
    }

    /* Scale: explicit diameter, else pixels/km, else 60 % of the short side. */
    {
        int diameter = options != NULL && options->has_diameter_px
                           ? options->diameter_px : config.diameter_px;
        if (diameter > 0)
        {
            scene->radius_px = (int)lround(diameter / 2.0);
            if (scene->radius_px < 4)
                scene->radius_px = 4;
            scene->px_per_km = scene->radius_px / scene->radius_km;
        }
        else
        {
            double px_per_km = options != NULL && options->has_pixels_per_km &&
                                       options->pixels_per_km > 0.0
                                   ? options->pixels_per_km : config.pixels_per_km;
            if (!(px_per_km > 0.0))
            {
                int short_side = width < height ? width : height;
                scene->radius_px = (int)(0.60 * short_side / 2.0);
                if (scene->radius_px < 4)
                    scene->radius_px = 4;
                scene->px_per_km = scene->radius_px / scene->radius_km;
            }
            else
            {
                scene->px_per_km = px_per_km;
                scene->radius_px = (int)lround(px_per_km * scene->radius_km);
                if (scene->radius_px < 4)
                    scene->radius_px = 4;
            }
        }
    }

    scene->ring_count = config.ring_count < ADSB_PPI_MAX_RINGS
                            ? config.ring_count : ADSB_PPI_MAX_RINGS;
    for (int ring = 1; ring <= scene->ring_count; ++ring)
        scene->ring_radius_px[ring - 1] = (int)lround(
            scene->radius_px * ((double)ring / (double)(scene->ring_count + 1)));
    scene->opacity = config.opacity;
    scene->show_labels = config.show_labels;
    scene->rotation_offset_deg =
        scene->north_up || !snapshot.has_own_course_deg ? 0.0
                                                        : snapshot.own_course_deg;
    scene->aircraft_count = snapshot.listed_count;
    scene->connected = snapshot.diag.socket_ok;
    scene->rx_rate_hz = snapshot.diag.rx_rate_hz_ema;

    if (snapshot.listed_count > 0U)
    {
        scene->blips = (AdsbPpiBlip *)calloc(snapshot.listed_count,
                                             sizeof(AdsbPpiBlip));
        if (scene->blips == NULL)
        {
            AdsbSnapshot_destroy(&snapshot);
            return false;
        }
    }
    for (i = 0U; i < snapshot.listed_count && i < snapshot.aircraft_count; ++i)
    {
        const AdsbAircraft *aircraft = &snapshot.aircraft[i];
        AdsbPpiBlip *blip;
        double theta, target_radius_px;
        if (!aircraft->has_geometry || !isfinite(aircraft->range_km) ||
            !isfinite(aircraft->bearing_deg) ||
            aircraft->range_km > scene->radius_km)
            continue;
        theta = fmod(aircraft->bearing_deg - scene->rotation_offset_deg, 360.0);
        if (theta < 0.0)
            theta += 360.0;
        theta *= ADSB_PI / 180.0;
        target_radius_px = aircraft->range_km * scene->px_per_km;
        blip = &scene->blips[scene->blip_count++];
        blip->x = (int)lround(scene->center_x + target_radius_px * sin(theta));
        blip->y = (int)lround(scene->center_y - target_radius_px * cos(theta));
        (void)snprintf(blip->hex, sizeof(blip->hex), "%s",
                       aircraft->hex != NULL ? aircraft->hex : "");
        if (aircraft->squawk != NULL)
        {
            size_t start = 0U, end = 0U;
            py_strip_range(aircraft->squawk, strlen(aircraft->squawk), &start, &end);
            (void)snprintf(blip->squawk, sizeof(blip->squawk), "%.*s",
                           (int)(end - start), aircraft->squawk + start);
        }
        blip->has_alt_ft = aircraft->alt_ft.present;
        blip->alt_ft = aircraft->alt_ft.value;
        adsb_alt_color_bgr(blip->has_alt_ft, blip->alt_ft, blip->color_bgr);
    }

    (void)snprintf(scene->info, sizeof(scene->info),
                   "ADSB %s R=%.1fkm TGT=%zu RX=%s %.2fHz%s%s",
                   scene->north_up ? "NORTH-UP" : "COURSE-UP", scene->radius_km,
                   scene->aircraft_count, scene->connected ? "YES" : "NO",
                   scene->rx_rate_hz,
                   extra_info != NULL && extra_info[0] != '\0' ? "  " : "",
                   extra_info != NULL ? extra_info : "");
    AdsbSnapshot_destroy(&snapshot);
    return true;
}

bool AdsbTrackerModule_render_ppi_overlay(AdsbTrackerModule *tracker,
                                          BgrCanvas *frame,
                                          const AdsbPpiOptions *options,
                                          const char *extra_info)
{
    static const unsigned char ring_outer[3] = {80U, 80U, 80U};
    static const unsigned char ring_inner[3] = {50U, 50U, 50U};
    static const unsigned char north_tick[3] = {90U, 90U, 90U};
    static const unsigned char north_text[3] = {120U, 120U, 120U};
    static const unsigned char cross[3] = {60U, 60U, 60U};
    static const unsigned char label_fill[3] = {0U, 0U, 0U};
    static const unsigned char label_halo[3] = {240U, 240U, 240U};
    static const unsigned char info_text[3] = {200U, 200U, 200U};
    AdsbPpiScene scene;
    AdsbOverlayCallback callback;
    void *user_data;
    BgrCanvas overlay;
    size_t row_bytes, i;

    if (tracker == NULL || !bgr_canvas_valid(frame))
        return false;
    if (!AdsbTrackerModule_build_ppi_scene(tracker, frame->width, frame->height,
                                           options, extra_info, &scene))
        return false;
    if (!scene.enabled)
    {
        AdsbPpiScene_destroy(&scene);
        return true;
    }

    /* overlay = copy of the frame; draw; blend into overlay; callback; copy. */
    row_bytes = (size_t)frame->width * 3U;
    overlay.width = frame->width;
    overlay.height = frame->height;
    overlay.stride = row_bytes;
    overlay.pixels = (unsigned char *)malloc(row_bytes * (size_t)frame->height);
    if (overlay.pixels == NULL)
    {
        AdsbPpiScene_destroy(&scene);
        return false;
    }
    for (int row = 0; row < frame->height; ++row)
        memcpy(overlay.pixels + (size_t)row * row_bytes,
               frame->pixels + (size_t)row * frame->stride, row_bytes);

    {
        const int cx = scene.center_x, cy = scene.center_y, r = scene.radius_px;
        bgr_circle(&overlay, cx, cy, r, ring_outer);
        for (int ring = 0; ring < scene.ring_count; ++ring)
            bgr_circle(&overlay, cx, cy, scene.ring_radius_px[ring], ring_inner);
        bgr_line(&overlay, cx, cy - r, cx, cy - r + 12, 2, north_tick);
        bgr_text(&overlay, "N", cx - 6, cy - r - 6 - BGR_GLYPH_H * 2, 2, north_text);
        bgr_line(&overlay, cx - r, cy, cx + r, cy, 1, cross);
        bgr_line(&overlay, cx, cy - r, cx, cy + r, 1, cross);
    }
    for (i = 0U; i < scene.blip_count; ++i)
    {
        const AdsbPpiBlip *blip = &scene.blips[i];
        bgr_fill_circle(&overlay, blip->x, blip->y, 6, blip->color_bgr);
        if (scene.show_labels && blip->squawk[0] != '\0')
            /* Python: text baseline at (x + 9, y + 5). */
            bgr_text_outlined(&overlay, blip->squawk, blip->x + 9,
                              blip->y + 5 - BGR_GLYPH_H * 2, 2, label_fill,
                              label_halo);
    }
    bgr_text(&overlay, scene.info, 10, frame->height - 12 - BGR_GLYPH_H * 2, 2,
             info_text);

    /* Python: if alpha < 1: overlay = alpha*overlay + (1-alpha)*base. */
    if (scene.opacity < 1.0)
    {
        BgrCanvas base = *frame;
        for (int row = 0; row < overlay.height; ++row)
        {
            unsigned char *o = overlay.pixels + (size_t)row * row_bytes;
            const unsigned char *b = base.pixels + (size_t)row * base.stride;
            for (size_t k = 0U; k < row_bytes; ++k)
                o[k] = (unsigned char)lround(scene.opacity * o[k] +
                                             (1.0 - scene.opacity) * b[k]);
        }
    }

    (void)pthread_mutex_lock(&tracker->mutex);
    callback = tracker->overlay_callback;
    user_data = tracker->overlay_user_data;
    (void)pthread_mutex_unlock(&tracker->mutex);
    if (callback != NULL)
        callback(&overlay, user_data);

    for (int row = 0; row < frame->height; ++row)
        memcpy(frame->pixels + (size_t)row * frame->stride,
               overlay.pixels + (size_t)row * row_bytes, row_bytes);
    free(overlay.pixels);
    AdsbPpiScene_destroy(&scene);
    return true;
}

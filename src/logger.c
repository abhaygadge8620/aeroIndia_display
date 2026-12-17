
/*
 * File: logger.c
 * Purpose: C implementation of the functionality in logger.py.
 *
 * Features:
 *   1. Timestamped log messages.
 *   2. Shared log file: logs/owl_camera.log.
 *   3. Module-specific log file: logs/<module_name>.log.
 *   4. Optional console debugging configured through config.ini.
 *   5. Append mode to preserve existing log records.
 *   6. Thread safety: one process-wide mutex serialises formatting and
 *      writes for every Logger, so concurrent records never interleave.
 *   7. Configurable log directory with a fallback when it is unwritable.
 *
 * Note:
 *   This implementation uses standard C and POSIX directory creation
 *   for Linux systems.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdbool.h>
#include <stdarg.h>
#include <ctype.h>
#include <errno.h>
#include <pthread.h>
#include <sys/stat.h>

#include <sys/types.h>
#include <unistd.h>

#include "logger.h"
#include "config_loader.h"

#define DEFAULT_LOG_FILE_NAME "owl_camera.log"
#define LOG_DIR          "logs"
#define FALLBACK_LOG_SUBDIR "main_display_logs"
#define MAX_LOG_NAME     128
#define MAX_PATH_LENGTH  LOGGER_MAX_PATH
#define MAX_CONFIG_LINE  512

/* Serialises formatting, writes, level changes and close for all loggers. */
static pthread_mutex_t g_logger_mutex = PTHREAD_MUTEX_INITIALIZER;
/* Protects the console_debug cache (taken after g_logger_mutex if both). */
static pthread_mutex_t g_console_mutex = PTHREAD_MUTEX_INITIALIZER;

/* Cache for console_debug_enabled(), analogous to lru_cache(maxsize=1). */
static bool g_console_debug_cached = false;
static bool g_console_debug_value = false;

/* Directory selection (protected by g_logger_mutex). */
static char g_default_dir[MAX_PATH_LENGTH] = LOG_DIR;
static char g_fallback_dir[MAX_PATH_LENGTH] = "";

/* -----------------------------------------------------------
 * Internal utility: trim whitespace from both ends of a string.
 * ----------------------------------------------------------- */
static char *trim_whitespace(char *text)
{
    char *end;

    if (text == NULL)
    {
        return NULL;
    }

    while (isspace((unsigned char)*text))
    {
        text++;
    }

    if (*text == '\0')
    {
        return text;
    }

    end = text + strlen(text) - 1;

    while (end > text && isspace((unsigned char)*end))
    {
        *end = '\0';
        end--;
    }

    return text;
}

/* -----------------------------------------------------------
 * Internal utility: case-insensitive comparison.
 * ----------------------------------------------------------- */
static bool equals_ignore_case(const char *left, const char *right)
{
    if (left == NULL || right == NULL)
    {
        return false;
    }

    while (*left != '\0' && *right != '\0')
    {
        if (tolower((unsigned char)*left) !=
            tolower((unsigned char)*right))
        {
            return false;
        }

        left++;
        right++;
    }

    return (*left == '\0' && *right == '\0');
}

/* Thread-safe strerror for either the XSI or the GNU strerror_r flavour. */
static void errno_text(int error_number, char *buffer, size_t capacity)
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

/* -----------------------------------------------------------
 * Read the [app] console_debug option from config.ini.
 *
 * Expected configuration:
 *
 * [app]
 * console_debug = true
 *
 * Missing file or missing option defaults to false.
 * ----------------------------------------------------------- */
static bool read_console_debug_config(void)
{
    FILE *config_file;
    char line[MAX_CONFIG_LINE];
    bool in_app_section = false;

    config_file = fopen(app_config_path(), "r");

    if (config_file == NULL)
    {
        return false;
    }

    while (fgets(line, sizeof(line), config_file) != NULL)
    {
        char *entry = trim_whitespace(line);
        char *equals;

        /* Ignore blank lines and full-line comments. */
        if (*entry == '\0' || *entry == '#' || *entry == ';')
        {
            continue;
        }

        /* Detect section headers. */
        if (*entry == '[')
        {
            char *closing_bracket = strchr(entry, ']');

            in_app_section = false;

            if (closing_bracket != NULL)
            {
                *closing_bracket = '\0';

                if (strcmp(trim_whitespace(entry + 1), "app") == 0)
                {
                    in_app_section = true;
                }
            }

            continue;
        }

        if (!in_app_section)
        {
            continue;
        }

        equals = strpbrk(entry, "=:");

        if (equals == NULL)
        {
            continue;
        }

        *equals = '\0';

        {
            char *key = trim_whitespace(entry);
            char *value = trim_whitespace(equals + 1);
            char *comment;

            /*
             * Support inline # and ; comments, as in the
             * Python ConfigParser(inline_comment_prefixes=("#", ";")).
             */
            for (comment = value; *comment != '\0'; ++comment)
            {
                if ((*comment == '#' || *comment == ';') &&
                    (comment == value ||
                     isspace((unsigned char)comment[-1])))
                {
                    *comment = '\0';
                    break;
                }
            }
            value = trim_whitespace(value);

            if (equals_ignore_case(key, "console_debug"))
            {
                bool enabled =
                    equals_ignore_case(value, "true") ||
                    equals_ignore_case(value, "yes") ||
                    equals_ignore_case(value, "on") ||
                    strcmp(value, "1") == 0;

                bool disabled =
                    equals_ignore_case(value, "false") ||
                    equals_ignore_case(value, "no") ||
                    equals_ignore_case(value, "off") ||
                    strcmp(value, "0") == 0;

                fclose(config_file);

                if (enabled)
                {
                    return true;
                }

                if (disabled)
                {
                    return false;
                }

                fprintf(stderr,
                        "Logger warning: invalid [app] console_debug value '%s'; using false\n",
                        value);
                return false;
            }
        }
    }

    fclose(config_file);
    return false;
}

/* -----------------------------------------------------------
 * Public equivalent of Python console_debug_enabled().
 *
 * Reads the configuration once and caches the result.
 * ----------------------------------------------------------- */
bool console_debug_enabled(void)
{
    bool value;

    (void)pthread_mutex_lock(&g_console_mutex);
    if (!g_console_debug_cached)
    {
        g_console_debug_value = read_console_debug_config();
        g_console_debug_cached = true;
    }
    value = g_console_debug_value;
    (void)pthread_mutex_unlock(&g_console_mutex);

    return value;
}

/* -----------------------------------------------------------
 * Public equivalent of Python console_debug_print(*args, **kwargs).
 *
 * C does not support Python-style arbitrary arguments and keyword
 * arguments. This function accepts a printf-style format string.
 *
 * Example:
 *   console_debug_print("Camera index: %d\n", 1);
 * ----------------------------------------------------------- */
void console_debug_print(const char *format, ...)
{
    va_list arguments;

    if (!console_debug_enabled() || format == NULL)
    {
        return;
    }

    va_start(arguments, format);
    vprintf(format, arguments);
    va_end(arguments);

    fflush(stdout);
}

/* -----------------------------------------------------------
 * Create a directory and its parents (mkdir -p).  Returns true when
 * the directory exists afterwards.
 * ----------------------------------------------------------- */
static bool ensure_directory(const char *directory)
{
    char path[MAX_PATH_LENGTH];
    struct stat information;
    size_t length;
    size_t index;

    if (directory == NULL || directory[0] == '\0')
        return false;
    length = strlen(directory);
    if (length >= sizeof(path))
        return false;
    memcpy(path, directory, length + 1U);
    while (length > 1U && path[length - 1U] == '/')
        path[--length] = '\0';

    for (index = 1U; index <= length; ++index)
    {
        if (path[index] == '/' || path[index] == '\0')
        {
            char saved = path[index];
            path[index] = '\0';
            if (stat(path, &information) != 0)
            {
                /*
                 * Another process may create the directory between
                 * the check and mkdir; EEXIST is verified below.
                 */
                if (mkdir(path, 0755) != 0 && errno != EEXIST)
                    return false;
            }
            path[index] = saved;
        }
    }
    return stat(path, &information) == 0 && S_ISDIR(information.st_mode);
}

/* -----------------------------------------------------------
 * Open a log file in append mode.  Errors are reported by the caller.
 * ----------------------------------------------------------- */
static FILE *open_log_file(const char *path, int *error_number)
{
    FILE *file = fopen(path, "a");

    if (file == NULL && error_number != NULL)
        *error_number = errno;

    return file;
}

/* Try to open both files of `logger` inside `directory`. */
static bool open_logger_files(Logger *logger, const char *directory,
                              const char *name, int *error_number)
{
    char shared_path[MAX_PATH_LENGTH];
    char module_path[MAX_PATH_LENGTH];
    int written;

    *error_number = 0;
    if (!ensure_directory(directory))
    {
        *error_number = errno != 0 ? errno : ENOTDIR;
        return false;
    }
    if (access(directory, W_OK | X_OK) != 0)
    {
        *error_number = errno;
        return false;
    }

    written = snprintf(shared_path, sizeof(shared_path), "%s/%s",
                       directory, DEFAULT_LOG_FILE_NAME);
    if (written < 0 || (size_t)written >= sizeof(shared_path))
    {
        *error_number = ENAMETOOLONG;
        return false;
    }
    written = snprintf(module_path, sizeof(module_path), "%s/%s.log",
                       directory, name);
    if (written < 0 || (size_t)written >= sizeof(module_path))
    {
        *error_number = ENAMETOOLONG;
        return false;
    }

    logger->shared_file = open_log_file(shared_path, error_number);
    if (logger->shared_file == NULL)
        return false;

    logger->module_file = open_log_file(module_path, error_number);
    if (logger->module_file == NULL)
    {
        fclose(logger->shared_file);
        logger->shared_file = NULL;
        return false;
    }

    (void)snprintf(logger->log_dir, sizeof(logger->log_dir), "%s",
                   directory);
    return true;
}

/* Caller holds g_logger_mutex. */
static void fallback_directory_locked(char *output, size_t capacity)
{
    const char *base;

    if (g_fallback_dir[0] != '\0')
    {
        (void)snprintf(output, capacity, "%s", g_fallback_dir);
        return;
    }
    base = getenv("TMPDIR");
    if (base == NULL || base[0] != '/')
        base = "/tmp";
    (void)snprintf(output, capacity, "%s/%s", base, FALLBACK_LOG_SUBDIR);
}

static bool set_directory(char *target, const char *directory,
                          const char *default_value)
{
    bool ok = true;

    (void)pthread_mutex_lock(&g_logger_mutex);
    if (directory == NULL || directory[0] == '\0')
        (void)snprintf(target, MAX_PATH_LENGTH, "%s", default_value);
    else if (strlen(directory) >= MAX_PATH_LENGTH)
        ok = false;
    else
        (void)snprintf(target, MAX_PATH_LENGTH, "%s", directory);
    (void)pthread_mutex_unlock(&g_logger_mutex);
    return ok;
}

bool logger_set_default_dir(const char *directory)
{
    return set_directory(g_default_dir, directory, LOG_DIR);
}

bool logger_set_fallback_dir(const char *directory)
{
    return set_directory(g_fallback_dir, directory, "");
}

bool logger_get_default_dir(char *buffer, size_t capacity)
{
    int written;

    if (buffer == NULL || capacity == 0U)
        return false;
    (void)pthread_mutex_lock(&g_logger_mutex);
    written = snprintf(buffer, capacity, "%s", g_default_dir);
    (void)pthread_mutex_unlock(&g_logger_mutex);
    return written >= 0 && (size_t)written < capacity;
}

/* -----------------------------------------------------------
 * Initialize a logger.
 *
 * Returns true on success and false on failure.
 * Call logger_close() when the logger is no longer needed.
 *
 * The preferred directory (logger_set_default_dir, default "logs") is
 * tried first; when it cannot be created or written the fallback
 * directory is used and a warning is printed on stderr.
 * ----------------------------------------------------------- */
bool logger_init(Logger *logger,
                 const char *name,
                 LogLevel level)
{
    char preferred[MAX_PATH_LENGTH];
    char fallback[MAX_PATH_LENGTH];
    char reason[128];
    int error_number = 0;

    if (logger == NULL)
    {
        return false;
    }

    memset(logger, 0, sizeof(*logger));

    if (name == NULL)
    {
        name = "owl_camera";
    }

    if (strlen(name) >= sizeof(logger->name))
    {
        fprintf(stderr, "Logger error: logger name is too long\n");
        return false;
    }

    (void)pthread_mutex_lock(&g_logger_mutex);
    (void)snprintf(preferred, sizeof(preferred), "%s", g_default_dir);
    fallback_directory_locked(fallback, sizeof(fallback));
    (void)pthread_mutex_unlock(&g_logger_mutex);

    (void)snprintf(logger->name, sizeof(logger->name), "%s", name);
    logger->level = level;

    if (!open_logger_files(logger, preferred, name, &error_number))
    {
        errno_text(error_number, reason, sizeof(reason));
        if (strcmp(preferred, fallback) == 0 ||
            !open_logger_files(logger, fallback, name, &error_number))
        {
            char fallback_reason[128];
            errno_text(error_number, fallback_reason,
                       sizeof(fallback_reason));
            fprintf(stderr,
                    "Logger error: cannot open logs in '%s' (%s) or "
                    "fallback '%s' (%s)\n",
                    preferred, reason, fallback, fallback_reason);
            memset(logger, 0, sizeof(*logger));
            return false;
        }
        logger->using_fallback_dir = true;
        fprintf(stderr,
                "Logger warning: log directory '%s' unusable (%s); "
                "using fallback '%s'\n",
                preferred, reason, fallback);
    }

    logger->initialized = true;
    return true;
}

/* -----------------------------------------------------------
 * Convert a log level into its displayed name.
 * ----------------------------------------------------------- */
static const char *logger_level_name(LogLevel level)
{
    switch (level)
    {
        case LOGGER_DEBUG:
            return "DEBUG";

        case LOGGER_INFO:
            return "INFO";

        case LOGGER_WARN:
            return "WARNING";

        case LOGGER_ERROR:
            return "ERROR";

        case LOGGER_CRITICAL:
            return "CRITICAL";

        default:
            return "INFO";
    }
}

const char *logger_level_name_of(LogLevel level)
{
    return logger_level_name(level);
}

bool logger_level_from_string(const char *text, LogLevel *level)
{
    static const struct
    {
        const char *name;
        LogLevel level;
    } names[] = {
        {"DEBUG", LOGGER_DEBUG},     {"INFO", LOGGER_INFO},
        {"WARNING", LOGGER_WARN},    {"WARN", LOGGER_WARN},
        {"ERROR", LOGGER_ERROR},     {"CRITICAL", LOGGER_CRITICAL},
    };
    char buffer[32];
    char *trimmed;
    size_t index;

    if (text == NULL || level == NULL || strlen(text) >= sizeof(buffer))
        return false;
    memcpy(buffer, text, strlen(text) + 1U);
    trimmed = trim_whitespace(buffer);
    for (index = 0U; index < sizeof(names) / sizeof(names[0]); ++index)
    {
        if (equals_ignore_case(trimmed, names[index].name))
        {
            *level = names[index].level;
            return true;
        }
    }
    return false;
}

/* Write one record to a stream; caller holds g_logger_mutex. */
static void write_record_locked(FILE *stream, const char *record,
                                const char *what)
{
    if (stream == NULL)
        return;
    /* Every record is flushed, as Python's FileHandler does; this
     * guarantees WARNING+ records reach the disk before returning. */
    if (fputs(record, stream) == EOF || fflush(stream) == EOF)
        fprintf(stderr, "Logger error: cannot write %s\n", what);
}

/* -----------------------------------------------------------
 * Write one formatted log record.
 *
 * Format:
 *   [timestamp] [level] message
 *
 * Each message is written to both files. If console debugging
 * is enabled, the message is also written to stderr, matching
 * Python's default logging.StreamHandler stream.
 *
 * Formatting and all writes happen under g_logger_mutex.
 * ----------------------------------------------------------- */
static void logger_vlog(Logger *logger,
                        LogLevel level,
                        const char *format,
                        va_list arguments)
{
    char *message;
    char timestamp[32];
    char *record;
    time_t current_time;
    struct tm local_time;
    va_list measure_arguments;
    va_list format_arguments;
    int message_length;
    int record_length;
    int written;

    if (logger == NULL || format == NULL)
    {
        return;
    }

    (void)pthread_mutex_lock(&g_logger_mutex);

    if (!logger->initialized || level < logger->level)
    {
        (void)pthread_mutex_unlock(&g_logger_mutex);
        return;
    }

    va_copy(measure_arguments, arguments);
    message_length = vsnprintf(NULL, 0U, format, measure_arguments);
    va_end(measure_arguments);
    if (message_length < 0) {
        (void)pthread_mutex_unlock(&g_logger_mutex);
        fprintf(stderr, "Logger error: cannot format log message\n");
        return;
    }
    message = (char *)malloc((size_t)message_length + 1U);
    if (message == NULL) {
        (void)pthread_mutex_unlock(&g_logger_mutex);
        fprintf(stderr, "Logger error: cannot allocate log message\n");
        return;
    }
    va_copy(format_arguments, arguments);
    written = vsnprintf(message, (size_t)message_length + 1U,
                        format, format_arguments);
    va_end(format_arguments);
    if (written < 0 || written > message_length) {
        (void)pthread_mutex_unlock(&g_logger_mutex);
        free(message);
        fprintf(stderr, "Logger error: cannot format log message\n");
        return;
    }

    current_time = time(NULL);

    /* localtime_r: localtime() is not thread-safe. */
    if (localtime_r(&current_time, &local_time) != NULL)
    {
        (void)strftime(timestamp,
                       sizeof(timestamp),
                       "%Y-%m-%d %H:%M:%S",
                       &local_time);
    }
    else
    {
        (void)strcpy(timestamp, "unknown-time");
    }

    record_length = snprintf(NULL, 0U, "[%s] [%s] %s\n",
                             timestamp, logger_level_name(level), message);
    if (record_length < 0) {
        (void)pthread_mutex_unlock(&g_logger_mutex);
        free(message);
        fprintf(stderr, "Logger error: cannot format log record\n");
        return;
    }
    record = (char *)malloc((size_t)record_length + 1U);
    if (record == NULL) {
        (void)pthread_mutex_unlock(&g_logger_mutex);
        free(message);
        fprintf(stderr, "Logger error: cannot allocate log record\n");
        return;
    }
    written = snprintf(record, (size_t)record_length + 1U,
                       "[%s] [%s] %s\n",
                       timestamp, logger_level_name(level), message);
    free(message);
    if (written < 0 || written > record_length) {
        (void)pthread_mutex_unlock(&g_logger_mutex);
        free(record);
        fprintf(stderr, "Logger error: cannot format log record\n");
        return;
    }

    write_record_locked(logger->shared_file, record, "shared log file");
    write_record_locked(logger->module_file, record, "module log file");

    if (console_debug_enabled())
    {
        write_record_locked(stderr, record, "console log record");
    }

    (void)pthread_mutex_unlock(&g_logger_mutex);
    free(record);
}

void logger_vlogf(Logger *logger, LogLevel level, const char *format,
                  va_list arguments)
{
    va_list copy;
    va_copy(copy, arguments);
    logger_vlog(logger, level, format, copy);
    va_end(copy);
}

void logger_log(Logger *logger,
                LogLevel level,
                const char *format,
                ...)
{
    va_list arguments;
    va_start(arguments, format);
    logger_vlog(logger, level, format, arguments);
    va_end(arguments);
}

/* Convenience functions corresponding to Python log levels. */

void logger_debug(Logger *logger, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    logger_vlog(logger, LOGGER_DEBUG, format, arguments);
    va_end(arguments);
}

void logger_info(Logger *logger, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    logger_vlog(logger, LOGGER_INFO, format, arguments);
    va_end(arguments);
}

void logger_warning(Logger *logger, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    logger_vlog(logger, LOGGER_WARN, format, arguments);
    va_end(arguments);
}

void logger_error(Logger *logger, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    logger_vlog(logger, LOGGER_ERROR, format, arguments);
    va_end(arguments);
}

void logger_critical(Logger *logger, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    logger_vlog(logger, LOGGER_CRITICAL, format, arguments);
    va_end(arguments);
}

void logger_errno(Logger *logger, LogLevel level, int error_number,
                  const char *format, ...)
{
    char reason[128];
    char *message;
    va_list arguments;
    va_list measure;
    int length;

    if (logger == NULL || format == NULL)
        return;
    va_start(arguments, format);
    va_copy(measure, arguments);
    length = vsnprintf(NULL, 0U, format, measure);
    va_end(measure);
    if (length < 0)
    {
        va_end(arguments);
        return;
    }
    message = (char *)malloc((size_t)length + 1U);
    if (message == NULL)
    {
        va_end(arguments);
        return;
    }
    (void)vsnprintf(message, (size_t)length + 1U, format, arguments);
    va_end(arguments);
    errno_text(error_number, reason, sizeof(reason));
    logger_log(logger, level, "%s: %s (errno=%d)", message, reason,
               error_number);
    free(message);
}

/* Append `text` to `output` as a single-line, quote-safe token. */
static void sanitize_into(char *output, size_t capacity, const char *text)
{
    size_t used = 0U;
    const unsigned char *cursor =
        (const unsigned char *)(text == NULL ? "" : text);

    if (capacity == 0U)
        return;
    for (; *cursor != '\0' && used + 1U < capacity; ++cursor)
    {
        unsigned char character = *cursor;
        if (character == '"' || character == '\\')
        {
            if (used + 2U >= capacity)
                break;
            output[used++] = '\\';
            output[used++] = (char)character;
        }
        else if (character < 0x20U || character == 0x7fU)
            output[used++] = ' ';
        else
            output[used++] = (char)character;
    }
    output[used] = '\0';
}

void logger_lifecycle_level(Logger *logger, LogLevel level,
                            const char *component, const char *event,
                            const char *detail)
{
    char safe_component[128];
    char safe_event[128];
    char safe_detail[1024];
    size_t index;

    if (logger == NULL)
        return;
    sanitize_into(safe_component, sizeof(safe_component),
                  component == NULL || component[0] == '\0' ? "unknown"
                                                            : component);
    sanitize_into(safe_event, sizeof(safe_event),
                  event == NULL || event[0] == '\0' ? "unknown" : event);
    sanitize_into(safe_detail, sizeof(safe_detail), detail);
    /* component/event are bare tokens: no spaces or '=' inside them. */
    for (index = 0U; safe_component[index] != '\0'; ++index)
        if (safe_component[index] == ' ' || safe_component[index] == '=')
            safe_component[index] = '_';
    for (index = 0U; safe_event[index] != '\0'; ++index)
        if (safe_event[index] == ' ' || safe_event[index] == '=')
            safe_event[index] = '_';
    logger_log(logger, level, "LIFECYCLE component=%s event=%s detail=\"%s\"",
               safe_component, safe_event, safe_detail);
}

void logger_lifecycle(Logger *logger, const char *component,
                      const char *event, const char *detail)
{
    logger_lifecycle_level(logger, LOGGER_INFO, component, event, detail);
}

void logger_set_level(Logger *logger, LogLevel level)
{
    if (logger == NULL)
        return;
    (void)pthread_mutex_lock(&g_logger_mutex);
    logger->level = level;
    (void)pthread_mutex_unlock(&g_logger_mutex);
}

LogLevel logger_get_level(Logger *logger)
{
    LogLevel level;

    if (logger == NULL)
        return LOGGER_INFO;
    (void)pthread_mutex_lock(&g_logger_mutex);
    level = logger->level;
    (void)pthread_mutex_unlock(&g_logger_mutex);
    return level;
}

bool logger_is_enabled_for(Logger *logger, LogLevel level)
{
    bool enabled;

    if (logger == NULL)
        return false;
    (void)pthread_mutex_lock(&g_logger_mutex);
    enabled = logger->initialized && level >= logger->level;
    (void)pthread_mutex_unlock(&g_logger_mutex);
    return enabled;
}

void logger_flush(Logger *logger)
{
    if (logger == NULL)
        return;
    (void)pthread_mutex_lock(&g_logger_mutex);
    if (logger->shared_file != NULL)
        (void)fflush(logger->shared_file);
    if (logger->module_file != NULL)
        (void)fflush(logger->module_file);
    (void)pthread_mutex_unlock(&g_logger_mutex);
}

/* -----------------------------------------------------------
 * Close the logger's file handles.
 * ----------------------------------------------------------- */
void logger_close(Logger *logger)
{
    if (logger == NULL)
    {
        return;
    }

    (void)pthread_mutex_lock(&g_logger_mutex);

    if (logger->shared_file != NULL)
    {
        fclose(logger->shared_file);
        logger->shared_file = NULL;
    }

    if (logger->module_file != NULL)
    {
        fclose(logger->module_file);
        logger->module_file = NULL;
    }

    logger->initialized = false;

    (void)pthread_mutex_unlock(&g_logger_mutex);
}

/* -----------------------------------------------------------
 * Reset the cached configuration.
 *
 * Python's lru_cache also offers cache_clear(). This function
 * provides a similar way to re-read config.ini after changes.
 * ----------------------------------------------------------- */
void console_debug_cache_clear(void)
{
    (void)pthread_mutex_lock(&g_console_mutex);
    g_console_debug_cached = false;
    g_console_debug_value = false;
    (void)pthread_mutex_unlock(&g_console_mutex);
}

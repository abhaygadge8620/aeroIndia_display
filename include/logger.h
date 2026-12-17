#ifndef LOGGER_H
#define LOGGER_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
typedef enum
{
    LOGGER_DEBUG = 10,
    LOGGER_INFO = 20,
    LOGGER_WARN = 30,
    LOGGER_ERROR = 40,
    LOGGER_CRITICAL = 50
} LogLevel;

#define LOGGER_MAX_PATH 1024

typedef struct
{
    char name[128];
    LogLevel level;
    FILE *shared_file;
    FILE *module_file;
    bool initialized;
    /* Directory actually used for this logger's files. */
    char log_dir[LOGGER_MAX_PATH];
    /* True when the preferred directory was unusable and the fallback
     * directory was selected instead. */
    bool using_fallback_dir;
} Logger;

#ifdef __cplusplus
extern "C" {
#endif

bool console_debug_enabled(void);
void console_debug_print(const char *format, ...);
void console_debug_cache_clear(void);

bool logger_init(Logger *logger, const char *name, LogLevel level);
void logger_log(Logger *logger, LogLevel level, const char *format, ...);

void logger_debug(Logger *logger, const char *format, ...);
void logger_info(Logger *logger, const char *format, ...);
void logger_warning(Logger *logger, const char *format, ...);
void logger_error(Logger *logger, const char *format, ...);
void logger_critical(Logger *logger, const char *format, ...);

void logger_close(Logger *logger);

/*
 * Additions.  All logging, level changes and close() are serialised by one
 * process-wide mutex, so records from any number of threads and Logger
 * instances are written as whole lines.
 */

/* Set the preferred log directory used by subsequent logger_init() calls
 * (default "logs", as in logger.py).  NULL or "" restores the default.
 * Returns false when the path does not fit LOGGER_MAX_PATH. */
bool logger_set_default_dir(const char *directory);

/* Set the fallback directory used when the preferred one cannot be
 * created or written.  NULL or "" restores the default
 * ($TMPDIR or /tmp)/main_display_logs. */
bool logger_set_fallback_dir(const char *directory);

/* Copy the currently configured preferred directory into buffer. */
bool logger_get_default_dir(char *buffer, size_t capacity);

/* Change / query the minimum level of a logger (thread-safe). */
void logger_set_level(Logger *logger, LogLevel level);
LogLevel logger_get_level(Logger *logger);
bool logger_is_enabled_for(Logger *logger, LogLevel level);

/* "DEBUG", "INFO", "WARNING", "ERROR", "CRITICAL". */
const char *logger_level_name_of(LogLevel level);
/* Case-insensitive parse of the names above (also "WARN"); false if unknown. */
bool logger_level_from_string(const char *text, LogLevel *level);

/* va_list variant of logger_log(). */
void logger_vlogf(Logger *logger, LogLevel level, const char *format,
                  va_list arguments);

/* Log "<message>: <strerror(error_number)> (errno=N)" at the given level. */
void logger_errno(Logger *logger, LogLevel level, int error_number,
                  const char *format, ...);

/* Single-line lifecycle record at INFO:
 *   LIFECYCLE component=<c> event=<e> detail="<d>"
 * Control characters are replaced and quotes/backslashes escaped so the
 * record always occupies exactly one line. */
void logger_lifecycle(Logger *logger, const char *component,
                      const char *event, const char *detail);

/* Same as logger_lifecycle() with an explicit level. */
void logger_lifecycle_level(Logger *logger, LogLevel level,
                            const char *component, const char *event,
                            const char *detail);

/* Flush both log files of this logger. */
void logger_flush(Logger *logger);

#ifdef __cplusplus
}
#endif

#endif

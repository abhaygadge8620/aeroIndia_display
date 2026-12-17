/*
 * Standalone test for src/logger.c.
 *
 * Build (logger.c reads [app] console_debug via app_config_path()):
 *   gcc -std=c11 -Wall -Wextra -pthread -Iinclude -D_DEFAULT_SOURCE \
 *       -D_POSIX_C_SOURCE=200809L tests/test_logger.c src/logger.c \
 *       src/config_loader.c -lm -o /tmp/test_logger
 */
#include "logger.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, \
                    #condition);                                            \
            ++failures;                                                     \
        }                                                                   \
    } while (0)

#define THREADS 4
#define LINES_PER_THREAD 2000

static char g_root[256];

static void write_text(const char *path, const char *text)
{
    FILE *file = fopen(path, "w");
    if (file == NULL)
        return;
    fputs(text, file);
    fclose(file);
}

static int file_contains(const char *path, const char *needle)
{
    char line[4096];
    int found = 0;
    FILE *file = fopen(path, "r");
    if (file == NULL)
        return 0;
    while (!found && fgets(line, sizeof(line), file) != NULL)
        found = strstr(line, needle) != NULL;
    fclose(file);
    return found;
}

static int all_lines_are_records(const char *path)
{
    char line[4096];
    int ok = 1;
    FILE *file = fopen(path, "r");
    if (file == NULL)
        return 0;
    while (fgets(line, sizeof(line), file) != NULL)
        if (line[0] != '[')
            ok = 0;
    fclose(file);
    return ok;
}

typedef struct
{
    Logger *logger;
    int thread_index;
} WriterArgs;

static void *writer(void *opaque)
{
    WriterArgs *args = (WriterArgs *)opaque;
    int n;
    for (n = 0; n < LINES_PER_THREAD; ++n)
    {
        /* Long payload makes torn writes visible. */
        logger_info(args->logger,
                    "T%d N%d %s %s END", args->thread_index, n,
                    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
                    "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");
        if (n % 500 == 0)
            logger_set_level(args->logger, LOGGER_DEBUG);
    }
    return NULL;
}

/* Verify every line is a complete record and per-thread order holds. */
static void verify_log(const char *path, int first_thread, int thread_count)
{
    char line[4096];
    int next[THREADS];
    int total = 0;
    int bad = 0;
    int index;
    FILE *file = fopen(path, "r");
    CHECK(file != NULL);
    if (file == NULL)
        return;
    for (index = 0; index < THREADS; ++index)
        next[index] = 0;
    while (fgets(line, sizeof(line), file) != NULL)
    {
        int thread = -1;
        int n = -1;
        char tail[16] = "";
        const char *body;
        size_t length = strlen(line);
        if (length < 30 || line[0] != '[' || line[20] != ']' ||
            line[length - 1] != '\n')
        {
            ++bad;
            continue;
        }
        body = strstr(line, "] [INFO] T");
        if (body == NULL ||
            sscanf(body, "] [INFO] T%d N%d %*s %*s %15s", &thread, &n, tail) != 3 ||
            strcmp(tail, "END") != 0 || thread < first_thread ||
            thread >= first_thread + thread_count)
        {
            ++bad;
            continue;
        }
        if (next[thread] != n)
            ++bad;
        next[thread] = n + 1;
        ++total;
    }
    fclose(file);
    CHECK(bad == 0);
    CHECK(total == thread_count * LINES_PER_THREAD);
    for (index = first_thread; index < first_thread + thread_count; ++index)
        CHECK(next[index] == LINES_PER_THREAD);
}

static void test_concurrent_writers(void)
{
    char directory[512];
    char path[600];
    Logger alpha;
    Logger beta;
    pthread_t threads[THREADS];
    WriterArgs args[THREADS];
    int index;

    snprintf(directory, sizeof(directory), "%s/nested/logs", g_root);
    CHECK(logger_set_default_dir(directory));
    {
        char current[512];
        CHECK(logger_get_default_dir(current, sizeof(current)));
        CHECK(strcmp(current, directory) == 0);
    }
    CHECK(logger_init(&alpha, "alpha", LOGGER_INFO));
    CHECK(logger_init(&beta, "beta", LOGGER_INFO));
    CHECK(!alpha.using_fallback_dir);
    CHECK(strcmp(alpha.log_dir, directory) == 0);

    for (index = 0; index < THREADS; ++index)
    {
        args[index].logger = index < 2 ? &alpha : &beta;
        args[index].thread_index = index;
        CHECK(pthread_create(&threads[index], NULL, writer, &args[index]) == 0);
    }
    for (index = 0; index < THREADS; ++index)
        pthread_join(threads[index], NULL);
    logger_close(&alpha);
    logger_close(&beta);
    logger_close(&beta); /* idempotent */

    snprintf(path, sizeof(path), "%s/alpha.log", directory);
    verify_log(path, 0, 2);
    snprintf(path, sizeof(path), "%s/beta.log", directory);
    verify_log(path, 2, 2);
    snprintf(path, sizeof(path), "%s/owl_camera.log", directory);
    verify_log(path, 0, 4);
}

static void test_levels_and_helpers(void)
{
    char directory[512];
    char path[600];
    Logger logger;
    LogLevel level;

    snprintf(directory, sizeof(directory), "%s/levels", g_root);
    CHECK(logger_set_default_dir(directory));
    CHECK(logger_init(&logger, "lvl", LOGGER_WARN));
    CHECK(logger_get_level(&logger) == LOGGER_WARN);
    CHECK(!logger_is_enabled_for(&logger, LOGGER_INFO));
    CHECK(logger_is_enabled_for(&logger, LOGGER_ERROR));
    logger_info(&logger, "hidden-info");
    logger_warning(&logger, "visible-warning %d", 7);
    logger_set_level(&logger, LOGGER_DEBUG);
    logger_debug(&logger, "visible-debug");
    logger_errno(&logger, LOGGER_ERROR, ENOENT, "open %s", "/nope");
    logger_lifecycle(&logger, "panel io", "start", "group=\"x\"\nline2\\");
    logger_lifecycle(&logger, NULL, NULL, NULL);
    logger_lifecycle_level(&logger, LOGGER_CRITICAL, "video", "stopped", "ok");
    logger_log(&logger, LOGGER_ERROR, NULL); /* ignored, no crash */
    logger_flush(&logger);

    snprintf(path, sizeof(path), "%s/lvl.log", directory);
    CHECK(!file_contains(path, "hidden-info"));
    CHECK(file_contains(path, "[WARNING] visible-warning 7"));
    CHECK(file_contains(path, "[DEBUG] visible-debug"));
    CHECK(file_contains(path, "[ERROR] open /nope: "));
    CHECK(file_contains(path, "(errno=2)"));
    CHECK(file_contains(path,
        "[INFO] LIFECYCLE component=panel_io event=start "
        "detail=\"group=\\\"x\\\" line2\\\\\""));
    CHECK(file_contains(path,
        "LIFECYCLE component=unknown event=unknown detail=\"\""));
    CHECK(file_contains(path,
        "[CRITICAL] LIFECYCLE component=video event=stopped detail=\"ok\""));
    /* The lifecycle detail had an embedded newline: still one record/line. */
    CHECK(all_lines_are_records(path));
    logger_close(&logger);
    logger_info(&logger, "after close: ignored");
    CHECK(!logger_is_enabled_for(&logger, LOGGER_CRITICAL));

    CHECK(logger_level_from_string(" warn ", &level) && level == LOGGER_WARN);
    CHECK(logger_level_from_string("Critical", &level) &&
          level == LOGGER_CRITICAL);
    CHECK(!logger_level_from_string("verbose", &level));
    CHECK(strcmp(logger_level_name_of(LOGGER_WARN), "WARNING") == 0);
}

static void test_fallback(void)
{
    char blocker[512];
    char preferred[600];
    char fallback[512];
    char path[700];
    Logger logger;

    snprintf(blocker, sizeof(blocker), "%s/blocker", g_root);
    write_text(blocker, "not a directory\n");
    snprintf(preferred, sizeof(preferred), "%s/logs", blocker);
    snprintf(fallback, sizeof(fallback), "%s/fallback", g_root);

    CHECK(logger_set_default_dir(preferred));
    CHECK(logger_set_fallback_dir(fallback));
    CHECK(logger_init(&logger, "fb", LOGGER_INFO));
    CHECK(logger.initialized);
    CHECK(logger.using_fallback_dir);
    CHECK(strcmp(logger.log_dir, fallback) == 0);
    logger_error(&logger, "written to fallback");
    logger_close(&logger);
    snprintf(path, sizeof(path), "%s/fb.log", fallback);
    CHECK(file_contains(path, "[ERROR] written to fallback"));
    snprintf(path, sizeof(path), "%s/owl_camera.log", fallback);
    CHECK(file_contains(path, "written to fallback"));

    /* Both unusable: clean failure, logger left inert. */
    CHECK(logger_set_fallback_dir(preferred));
    CHECK(!logger_init(&logger, "fb2", LOGGER_INFO));
    CHECK(!logger.initialized);
    CHECK(logger.shared_file == NULL && logger.module_file == NULL);
    logger_info(&logger, "ignored");
    logger_close(&logger);

    {
        char huge[2048];
        memset(huge, 'x', sizeof(huge) - 1);
        huge[sizeof(huge) - 1] = '\0';
        CHECK(!logger_set_default_dir(huge));
    }
    {
        char name[200];
        memset(name, 'n', sizeof(name) - 1);
        name[sizeof(name) - 1] = '\0';
        CHECK(!logger_init(&logger, name, LOGGER_INFO));
    }
    CHECK(!logger_init(NULL, "x", LOGGER_INFO));

    CHECK(logger_set_default_dir(NULL));
    CHECK(logger_set_fallback_dir(NULL));
    {
        char current[64];
        CHECK(logger_get_default_dir(current, sizeof(current)));
        CHECK(strcmp(current, "logs") == 0);
    }
}

static void test_console_debug(void)
{
    char ini[512];
    snprintf(ini, sizeof(ini), "%s/console.ini", g_root);
    write_text(ini, "[app]\nconsole_debug = off ; comment\n");
    setenv("MAIN_DISPLAY_CONFIG", ini, 1);
    console_debug_cache_clear();
    CHECK(!console_debug_enabled());
    write_text(ini, "[other]\nconsole_debug = true\n[app]\nconsole_debug : YES\n");
    CHECK(!console_debug_enabled()); /* cached */
    console_debug_cache_clear();
    CHECK(console_debug_enabled());
    console_debug_print("console_debug_print visible: %d\n", 1);
    write_text(ini, "[app]\nversion = 1\n");
    console_debug_cache_clear();
    CHECK(!console_debug_enabled());
    unsetenv("MAIN_DISPLAY_CONFIG");
    console_debug_cache_clear();
}

int main(void)
{
    char command[400];
    snprintf(g_root, sizeof(g_root), "/tmp/test_logger_%ld", (long)getpid());
    snprintf(command, sizeof(command), "rm -rf '%s'", g_root);
    if (system(command) != 0)
        return 2;
    if (mkdir(g_root, 0755) != 0)
        return 2;

    /* Keep console output quiet during the threaded test. */
    {
        char ini[512];
        snprintf(ini, sizeof(ini), "%s/quiet.ini", g_root);
        write_text(ini, "[app]\nconsole_debug = false\n");
        setenv("MAIN_DISPLAY_CONFIG", ini, 1);
        console_debug_cache_clear();
    }
    test_concurrent_writers();
    test_levels_and_helpers();
    test_fallback();
    test_console_debug();

    if (system(command) != 0)
        fprintf(stderr, "warning: cleanup failed\n");
    if (failures != 0)
    {
        fprintf(stderr, "test_logger: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_logger: PASS\n");
    return 0;
}

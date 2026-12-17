/* [logging], [diagnostics] and [video] auto_fallback: shipped values,
 * defaults when absent, and validation of invalid values. */
#include "config_loader.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int failures;
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
    ++failures; } } while (0)

static const char *temp_ini(const char *body)
{
    static char path[64];
    snprintf(path, sizeof(path), "/tmp/md_cfg_diag_%d.ini", (int)getpid());
    FILE *file = fopen(path, "w");
    if (file == NULL)
        return NULL;
    fputs(body, file);
    fclose(file);
    return path;
}

/* Load `body` and run validation; returns true when both succeed. */
static bool load_valid(const char *body, AppConfig *out, char *error, size_t capacity)
{
    loadconfig loaded = load_app_config(temp_ini(body));
    if (!loaded.success)
    {
        snprintf(error, capacity, "%s", loaded.error);
        return false;
    }
    *out = loaded.config;
    return app_config_validate(out, error, capacity);
}

int main(void)
{
    AppConfig config;
    char error[256];

    /* Shipped configuration. */
    loadconfig shipped = load_app_config("config/config.ini");
    CHECK(shipped.success);
    CHECK(app_config_validate(&shipped.config, error, sizeof(error)));
    CHECK(strcmp(shipped.config.logging.directory, "logs") == 0);
    CHECK(strcmp(shipped.config.logging.level, "info") == 0);
    CHECK(shipped.config.diagnostics.enabled);
    CHECK(shipped.config.diagnostics.imu_staleness_ms == 1000);
    CHECK(shipped.config.diagnostics.drive_staleness_ms == 2000);
    CHECK(shipped.config.diagnostics.video_poll_interval_ms == 15);
    CHECK(strcmp(shipped.config.diagnostics.default_view, "off") == 0);
    CHECK(shipped.config.video.auto_fallback);
    CHECK(strcmp(shipped.config.gui.menu_style, "canvas") == 0);
    CHECK(!shipped.config.diagnostics.show_status_band);
    /* Existing meanings unchanged. */
    CHECK(shipped.config.video.source_count == 4);
    CHECK(shipped.config.video.source_labels[0][0] != '\0');   /* SDI or a test source */
    CHECK(shipped.config.panel_io.staleness_ms == 1500);

    /* Sections absent: documented defaults. */
    CHECK(load_valid("[app]\nversion = t\n", &config, error, sizeof(error)));
    CHECK(strcmp(config.logging.directory, "logs") == 0);
    CHECK(config.logging.fallback_directory[0] == '\0');
    CHECK(strcmp(config.logging.level, "info") == 0);
    CHECK(config.diagnostics.enabled && config.video.auto_fallback);
    CHECK(config.diagnostics.radar_staleness_sec == 0.0);
    CHECK(config.diagnostics.adsb_staleness_sec == 0.0);
    CHECK(config.diagnostics.source_notice_sec == 2.0);

    /* Explicit values, case-insensitive enums, empty directory -> default. */
    CHECK(load_valid("[logging]\ndirectory =\nlevel = WARNING\n"
                     "[diagnostics]\nenabled = false\nimu_staleness_ms = 250\n"
                     "default_view = ADSB\nradar_staleness_sec = 4.5\n"
                     "[video]\nauto_fallback = false\n", &config, error, sizeof(error)));
    CHECK(strcmp(config.logging.directory, "logs") == 0);
    CHECK(strcmp(config.logging.level, "warning") == 0);
    CHECK(!config.diagnostics.enabled && !config.video.auto_fallback);
    CHECK(config.diagnostics.imu_staleness_ms == 250);
    CHECK(strcmp(config.diagnostics.default_view, "adsb") == 0);
    CHECK(config.diagnostics.radar_staleness_sec == 4.5);

    /* Invalid values: parse errors or validation errors naming the key. */
    static const struct { const char *body; const char *key; } bad[] = {
        {"[logging]\nlevel = verbose\n", "level"},
        {"[diagnostics]\nimu_staleness_ms = 0\n", "imu_staleness_ms"},
        {"[diagnostics]\ndrive_staleness_ms = -5\n", "drive_staleness_ms"},
        {"[diagnostics]\nvideo_poll_interval_ms = 1\n", "video_poll_interval_ms"},
        {"[diagnostics]\nvideo_poll_interval_ms = 5000\n", "video_poll_interval_ms"},
        {"[diagnostics]\nradar_staleness_sec = -1\n", "radar_staleness_sec"},
        {"[diagnostics]\nsource_notice_sec = nan\n", "source_notice_sec"},
        {"[diagnostics]\ndefault_view = targets\n", "default_view"},
        {"[diagnostics]\nimu_staleness_ms = fast\n", "imu_staleness_ms"},
        {"[diagnostics]\nenabled = maybe\n", "enabled"},
        {"[video]\nauto_fallback = 2\n", "auto_fallback"},
        {"[gui]\nmenu_style = popup\n", "menu_style"},
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i)
    {
        error[0] = '\0';
        bool accepted = load_valid(bad[i].body, &config, error, sizeof(error));
        CHECK(!accepted);
        if (accepted || strstr(error, bad[i].key) == NULL)
            fprintf(stderr, "  case %zu (%s): error was '%s'\n", i, bad[i].key, error);
        CHECK(strstr(error, bad[i].key) != NULL);
    }
    unlink(temp_ini(""));
    if (failures == 0)
        printf("test_config_diagnostics: PASS\n");
    return failures == 0 ? 0 : 1;
}

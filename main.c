#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "config_loader.h"
#include "gui.h"
#include "main.h"

#include <signal.h>

int main(int argc, char **argv)
{
    const char *path = NULL;
    bool check_only = false;
    bool services_enabled = true;
    const char *render_path = NULL;
    unsigned int frame_limit = 0;
    char error[256];
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0) {
            puts("Usage: main_display [--config PATH] [--check-config] [--frames COUNT] [--render PNG] [--no-services]");
            return 0;
        } else if (strcmp(argv[i], "--check-config") == 0) {
            check_only = true;
        } else if (strcmp(argv[i], "--no-services") == 0) {
            services_enabled = false;
        } else if (strcmp(argv[i], "--config") == 0 && i + 1 < argc) {
            path = argv[++i];
        } else if (strcmp(argv[i], "--render") == 0 && i + 1 < argc) {
            render_path = argv[++i];
        } else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            char *end;
            errno = 0;
            unsigned long count = strtoul(argv[++i], &end, 10);
            if (errno != 0 || *end != '\0' || count == 0 || count > UINT_MAX || argv[i][0] == '-') {
                fputs("Invalid frame count.\n", stderr);
                return 2;
            }
            frame_limit = (unsigned int)count;
        } else {
            fprintf(stderr, "Unknown or incomplete argument: %s\n", argv[i]);
            return 2;
        }
    }
    if (path != NULL && setenv("MAIN_DISPLAY_CONFIG", path, 1) != 0) {
        fputs("Cannot select configuration path.\n", stderr);
        return 1;
    }
    /* 1. Configuration. */
    loadconfig loaded = load_app_config(path);
    if (!loaded.success) {
        fprintf(stderr, "Configuration error: %s\n", loaded.error);
        return 1;
    }
    printf("Main Display %s; configuration: %s\n", loaded.config.app.version, app_config_path());
    if (!app_config_validate(&loaded.config, error, sizeof(error))) {
        fprintf(stderr, "Configuration error: %s\n", error);
        return 1;
    }
    if (check_only) return 0;
    if (render_path != NULL) {
        int result = gui_render_preview(&loaded.config, render_path, error, sizeof(error));
        if (result != 0) fprintf(stderr, "GUI error: %s\n", error);
        return result;
    }
    if (!services_enabled || !loaded.config.diagnostics.enabled) {
        int result = gui_run(&loaded.config, frame_limit, error, sizeof(error));
        if (result != 0) fprintf(stderr, "GUI error: %s\n", error);
        return result;
    }

    /* A peer closing a socket must not terminate the display. */
    (void)signal(SIGPIPE, SIG_IGN);
    /* 2. Logging and services (workers only; GTK stays on this thread). */
    MainServices *services = main_services_create(&loaded.config, error, sizeof(error));
    if (services == NULL) {
        fprintf(stderr, "Startup error: %s\n", error);
        return 1;
    }
    if (!main_services_start(services, error, sizeof(error))) {
        fprintf(stderr, "Startup error: %s\n", error);
        main_services_destroy(services);
        return 1;
    }
    /* 3. GUI (single GTK main loop). */
    int result = gui_run_with_services(&loaded.config, services, frame_limit, error, sizeof(error));
    if (result != 0) fprintf(stderr, "GUI error: %s\n", error);
    /* 4. Reverse order: workers stop before their snapshots' consumers vanish. */
    main_services_stop(services);
    main_services_destroy(services);
    return result;
}

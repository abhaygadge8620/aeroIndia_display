#ifndef MAIN_DISPLAY_GUI_H
#define MAIN_DISPLAY_GUI_H

#include "config_loader.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct GuiApp GuiApp;

/* Display-only GTK reference UI. No device/control backend is started. */
int gui_run(const AppConfig *config, unsigned int frame_limit,
            char *error, size_t error_capacity);
int gui_render_preview(const AppConfig *config, const char *output_path,
                       char *error, size_t error_capacity);

/* Same window as gui_run(), additionally presenting live video and read-only
 * diagnostics from already-started services (main.h).  services may be NULL,
 * which is exactly gui_run().  The caller keeps ownership of services. */
struct MainServices;
int gui_run_with_services(const AppConfig *config,
                          struct MainServices *services,
                          unsigned int frame_limit,
                          char *error, size_t error_capacity);
#ifdef __cplusplus
}
#endif
#endif

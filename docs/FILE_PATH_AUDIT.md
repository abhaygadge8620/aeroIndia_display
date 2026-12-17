# File path audit

Checked against the current project layout on 2026-10-21.

Checked 32 C sources and 33 headers, including exact filename case.

## Source files and local includes

| Source | Resolved project includes |
|---|---|
| `main.c` | `include/config_loader.h`, `include/gui.h` |
| `src/camera_Selecter.c` | `include/camera_selector.h` |
| `src/config_loader.c` | `include/config_loader.h` |
| `src/context_menu.c` | `include/context_menu.h`, `include/config_loader.h` |
| `src/drive_motion_estimator.c` | `include/drive_motion_estimator.h` |
| `src/external_track_sender.c` | `include/external_track_sender.h` |
| `src/fence_monitor.c` | `include/fence_monitor.h` |
| `src/gui.c` | `include/gui.h`, `include/hud.h` |
| `src/hud.c` | `include/hud.h` |
| `src/ipc_Channels.c` | `include/ipc_Channels.h` |
| `src/joystick_drop_listener.c` | `include/joystick_drop_listener.h` |
| `src/local_tracker.c` | `include/local_tracker.h` |
| `src/logger.c` | `include/logger.h`, `include/config_loader.h` |
| `src/main_port_test.c` | `include/main_port_test.h`, `src/main_runtime.c` |
| `src/main_runtime.c` | `include/main.h`, `include/config_loader.h` |
| `src/missile_manager.c` | `include/missile_manager.h` |
| `src/multicast_telemetry.c` | `include/multicast_telemetry.h` |
| `src/owl_md860_interface.c` | `include/owl_md860_interface.h` |
| `src/panel_io.c` | `include/panel_io.h` |
| `src/radar_tracker.c` | `include/radar_tracker.h` |
| `src/star_field.c` | `include/star_field.h` |
| `src/target_speed_estimator.c` | `include/target_speed_estimator.h` |
| `src/target_velocity_estimator.c` | `include/target_velocity_estimator.h` |
| `src/telemetry_structs.c` | `include/telemetry_structs.h` |
| `src/tracker_angle_viewer_model.c` | `include/tracker_angle_viewer_model.h` |
| `src/tracker_control.c` | `include/tracker_control.h` |
| `src/tracker_measurement.c` | `include/tracker_measurement.h` |
| `src/tracker_motion_estimator.c` | `include/tracker_motion_estimator.h` |
| `src/tracker_telemetry_publisher.c` | `include/tracker_telemetry_publisher.h` |
| `src/video_manager.c` | `include/video_manager.h` |
| `src/video_sources.c` | `include/video_sources.h` |
| `src/window_manager.c` | `include/window_manager.h` |

## Headers

- `include/camera_Selecter.h`: present; project includes resolve.
- `include/camera_selector.h`: present; project includes resolve.
- `include/config_loader.h`: present; project includes resolve.
- `include/context_menu.h`: present; project includes resolve.
- `include/drive_motion_estimator.h`: present; project includes resolve.
- `include/external_track_sender.h`: present; project includes resolve.
- `include/fence_monitor.h`: present; project includes resolve.
- `include/gui.h`: present; project includes resolve.
- `include/gui_runtime.h`: present; project includes resolve.
- `include/hud.h`: present; project includes resolve.
- `include/ipc_Channels.h`: present; project includes resolve.
- `include/joystick_drop_listener.h`: present; project includes resolve.
- `include/local_tracker.h`: present; project includes resolve.
- `include/logger.h`: present; project includes resolve.
- `include/main.h`: present; project includes resolve.
- `include/main_port_test.h`: present; project includes resolve.
- `include/missile_manager.h`: present; project includes resolve.
- `include/multicast_telemetry.h`: present; project includes resolve.
- `include/owl_md860_interface.h`: present; project includes resolve.
- `include/panel_io.h`: present; project includes resolve.
- `include/radar_tracker.h`: present; project includes resolve.
- `include/star_field.h`: present; project includes resolve.
- `include/target_speed_estimator.h`: present; project includes resolve.
- `include/target_velocity_estimator.h`: present; project includes resolve.
- `include/telemetry_structs.h`: present; project includes resolve.
- `include/tracker_angle_viewer_model.h`: present; project includes resolve.
- `include/tracker_control.h`: present; project includes resolve.
- `include/tracker_measurement.h`: present; project includes resolve.
- `include/tracker_motion_estimator.h`: present; project includes resolve.
- `include/tracker_telemetry_publisher.h`: present; project includes resolve.
- `include/video_manager.h`: present; project includes resolve.
- `include/video_sources.h`: present; project includes resolve.
- `include/window_manager.h`: present; project includes resolve.

## Configured artwork and fonts

- `assets/background.png`: present.
- `assets/mockup.png`: present.
- `assets/fonts`: present.
- `assets/fonts/Inter/static/Inter_18pt-Medium.ttf`: present.
- `assets/fonts/Inter/static/Inter_18pt-Regular.ttf`: present.

## Build and runtime paths

- Entry point: `main.c`.
- GUI source files: `src/gui.c`, `src/hud.c`.
- Executable: `build/main_display`.
- Archive: `build/libmain-display.a`.
- Configuration: `config/config.ini`; explicit `--config` and `MAIN_DISPLAY_CONFIG` override it.
- Config discovery checks the working directory, executable-relative project root, then installed data directory.
- GUI assets resolve from the working directory, selected config root, or installed data directory.
- Installed executable: `<PREFIX>/bin/main_display`.
- Installed assets/configuration: `<PREFIX>/share/main-display/`.
- `logs/` paths are generated runtime outputs, not missing input files.
- `/dev/video*` and RTSP source addresses are deployment resources; their availability is not a repository path check.

## Corrections

- Updated Makefile and README after GUI files moved from `src/gui/` to `src/`.
- Corrected context-menu font paths to the existing `assets/fonts/Inter/static/` directory.
- Added executable-relative configuration lookup for launches outside the repository.

## Result

No missing or case-mismatched project include or configured artwork/font paths found.

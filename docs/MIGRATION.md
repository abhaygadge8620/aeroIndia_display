# Python to C migration: inventory, mapping and status

Python reference: `Main_display_Spacex/` (`main.py`, `modules/*.py`).
`Main_display_Spacex.zip` in this directory contains the same files (51
source/config files compared, 0 differences).
C application: this directory. Build with `make`; the executable is
`build/main_display`.

Scope: general-purpose video viewing and read-only telemetry diagnostics.
Weapon, launcher, engagement, target-designation, tracking-control and
interception functionality is excluded (see "Excluded modules").

## 1. Module inventory

Action key:
- **Reuse**: existing C kept as it was.
- **Complete**: existing C fixed or extended.
- **Port**: new C written from the Python.
- **Integrate**: wired into the running application.
- **Exclude**: kept unchanged in the library, never linked or started.

| Python module | Python behaviour | C implementation | Action | Validation |
|---|---|---|---|---|
| main.py (startup, loop, helpers) | Config, services start, video open attempts and switching, HUD data, shutdown | `main.c`, `src/main_runtime.c` (`main_services_*` plus the existing `main_*` helpers) | Complete + Integrate | test_runtime_services, main_port_test, live run |
| config_loader.py | INI parsing with dataclass defaults | `src/config_loader.c` | Complete (defaults, fallback rules, `app_config_validate`, `[logging]`, `[diagnostics]`) | test_config_loader, test_config_diagnostics |
| logger.py | Per-module file logs plus console_debug | `src/logger.c` | Complete (thread-safe, directory fallback, lifecycle records) | test_logger |
| video_manager.py | cv2.VideoCapture, FreshFrame reader thread, timeouts, frozen detection | `src/video_manager.c` (VideoManager reused; VideoSession added), `src/video_capture_opencv.cpp` (new backend) | Complete + Port + Integrate | test_video_session, test_video_opencv, live run |
| video_sources.py | Configured and local sources, scanner, merge, default index | `src/video_sources.c` | Complete (named enumeration, path+backend fix, metadata/validation) | test_video_sources, test_video_opencv |
| camera_selector.py | Standalone camera picker (HighGUI) | `src/camera_Selecter.c` | Exclude from app: depends on the stubbed OpenCV 4 C capture API and HighGUI. Replaced by the Video Source menu | — |
| multicast_telemetry.py (camera, IMU, drive) | Multicast JSON/UMC/transport receivers and snapshots | `src/multicast_telemetry.c` | Complete + Integrate | test_multicast_telemetry, test_runtime_services |
| multicast_telemetry.py (WCS, CCE) | Weapon-system status links | same file | Exclude (not started) | check_exclusions.sh |
| telemetry_structs.py | Telemetry record definitions | `src/telemetry_structs.c` | Complete (structures, validate, JSON) | test_telemetry_structs |
| panel_io.py | Panel input snapshot receiver; LED output | `src/panel_io.c` | Complete; receive side integrated, LED output never called | test_panel_io, check_exclusions.sh |
| radar_tracker.py | HTTP JSON polling, record table | `src/radar_tracker.c` | Complete + Integrate (independent list only) | test_radar_tracker, test_runtime_services |
| adsb_tracker.py | SBS-1 UDP receiver, aircraft table, PPI | `src/adsb_tracker.c` (new) | Port without PPI or cue projection + Integrate (independent list only) | test_adsb_tracker, test_runtime_services |
| window_manager.py | OpenCV HUD window | `src/window_manager.c`, `src/hud.c`, `src/gui.c` (GTK3); `src/legacy/window_manager.c` | Integrate in GTK; legacy kept | test_gui_render, live run, pixel regression |
| context_menu.py | In-frame menu: MENU button bottom-right, root column, submenu to the left | `src/context_menu.c`: `gtk_context_menu_canvas_*`, a port of the in-frame menu and the default; the GTK popup menu is still available with `[gui] menu_style = gtk`. `src/legacy/context_menu.c` | Port + Integrate (Video Source live; Tracking items shown but unavailable) | test_gui_menu, menu snapshots |
| star_field.py, ahrs_onject_renderer.py | Sky and AHRS overlays | `src/star_field.c`; renderer absent | Not integrated: the overlays are not part of the GTK reference HUD | — |
| drive_motion_estimator.py, tracker_motion_estimator.py, tracker_angle_viewer_model.py | Estimators | existing C | Reuse (library only) | — |
| target_speed_estimator.py, target_velocity_estimator.py, fence_monitor.py | Feed interception-zone logic | existing C | Exclude | check_exclusions.sh |
| missile_manager.py | Missile states and LEDs | `src/missile_manager.c` | Exclude | check_exclusions.sh |
| tracker_control.py, tracker_measurement.py, tracker_telemetry_publisher.py, external_track_sender.py, local_tracker.py, joystick_drop_listener.py, owl_md860_interface.py | Tracking control, command output, camera/LRF control | existing C | Exclude | check_exclusions.sh |
| ipc_channels.py | ZeroMQ channels | `src/ipc_Channels.c` | Reuse (library only, dlopen libzmq) | — |

## 2. Reused C functions (unchanged behaviour)

- **VideoManager.** `video_manager_init`, `video_manager_read_frame`, `video_manager_read_frame_with_metadata`, `video_manager_release`, `video_manager_get_resolution`, `video_frame_result_destroy`, `video_manager_last_error`. The reader thread, the frame signature and frozen detection, V4L2 mode selection, and the RTSP FFmpeg options are used as they were. One change: draining now skips only already-buffered frames (section 3).
- **Video sources.** `video_sources_load_configured`, `video_sources_normalize_config_target`, `video_sources_merge_local`, `video_sources_resolve_default_index`, `video_sources_default_prefers_internal` and `video_sources_scanner_*`.
- **Telemetry receivers.** `mt_camera_*`, `mt_imu_*`, `mt_drive_*`, `PanelIoController_*` (receive side), `RadarTrackerModule_*`. The existing APIs were extended, not replaced.
- **Configuration and logging.** `load_app_config`, `app_config_path`, `app_resource_path`, `logger_init`, `logger_info`, `logger_warning` and `logger_close`.
- **GUI.** `hud_draw`, `hud_draw_scene`, `gui_render_preview`, `gui_run`, `gtk_window_manager_run` and every `gtk_context_menu_*` function. All existing signatures are unchanged.
- **Runtime helpers.** The existing `main_*` helpers in `main_runtime.c` (e.g. `main_source_retry_backoff_sec`, `main_is_rtsp_source`).

## 3. New C functions

| Area | Functions |
|---|---|
| Capture backend (`video_capture_opencv.cpp`) | `video_manager_opencv_backend`, `video_sources_opencv_backend`. Wraps cv::VideoCapture with open/read timeouts, BGR normalisation, `v4l2-ctl` mode probe with a timeout, sysfs camera enumeration and timed probes |
| Video session (`video_manager.c`) | `video_session_options_init`, `video_session_init`, `video_session_set_sources`, `video_session_start`, `video_session_select`, `video_session_acquire_frame`, `video_session_get_status`, `video_session_state_name`, `video_session_stop`, `video_session_destroy`, `vm_shared_frame_ref`, `vm_shared_frame_unref` |
| Video sources | `video_sources_describe`, `video_sources_validate`, `video_sources_kind_name` |
| Runtime (`main_runtime.c`) | `main_services_create`, `main_services_start`, `main_services_poll`, `main_services_snapshot`, `main_services_select_video_source`, `main_services_acquire_frame`, `main_services_video_sources`, `main_services_stop`, `main_services_destroy`, `main_link_state_name` |
| GUI | `gui_run_with_services`, `gui_refresh_services`, `gui_release_frame`, `gtk_context_menu_refresh_sources`, `gtk_context_menu_set_diagnostics_view`, `hud_diagnostics_view_name` |
| ADS-B (`adsb_tracker.c`) | `AdsbTrackerModule_*` (init, configure, start/stop/destroy, ingest_line/datagram, purge, snapshot, diagnostics), `AdsbSnapshot_destroy`, `AdsbTracker_baro_to_geo_height_m` |
| Telemetry | `mt_now_ms`, `mt_updated_ms_is_fresh`, `mt_{camera,imu,drive}_is_fresh`, `mt_{camera,imu,drive}_get_stats`, `mt_imu_get_snapshot_ex`, `mt_json_object_get`, `mt_json_as_double` |
| Radar | `RadarTrackerModule_get_snapshot_at`, `_get_rx_stats`, `_is_fresh`, `_purge_stale` |
| Panel | `PanelIoController_now_ms`, `_ingest_datagram`, `_age_ms`, `_is_connected`, `_get_stats`, `_reset_stats`, `_last_error` |
| Logger | `logger_set_default_dir`, `logger_set_fallback_dir`, `logger_get_default_dir`, `logger_set_level`, `logger_get_level`, `logger_is_enabled_for`, `logger_level_name_of`, `logger_level_from_string`, `logger_vlogf`, `logger_errno`, `logger_lifecycle`, `logger_lifecycle_level`, `logger_flush` |
| Config | `app_config_validate`, `gui_settings_init`, `logging_settings_init`, `diagnostics_settings_init` |
| Telemetry structs | `*_init`, `*_validate`, `*_to_json`, `*_from_json` for TelemetryData and the IMU/GPS/drive/DIO structures; `telemetry_transport_header_encode` and `telemetry_transport_header_decode`; `telemetry_drive_continuous_angle_deg` |

## 4. Defects fixed in existing C

| Module | Defect |
|---|---|
| video (whole project) | OpenCV 4.6's legacy C capture API (`cvCreateFileCapture*`/`cvCreateCameraCapture`) returns NULL, so no C code could capture video. Added the cv::VideoCapture backend |
| video_manager | Draining 4 grabs on live non-V4L2 streams reduced 30 fps to 6 fps. Now only buffered frames are drained |
| video_sources | Local `/dev/videoN` probes with a backend lost their path (became index 0) |
| video_sources | `internal_source_name` was ignored. Now matched against V4L2 device names |
| multicast_telemetry | start() after stop() silently received nothing; IMU and drive reassembly ran outside the mutex; stop() blocked up to 500 ms per receiver; dispose twice was unsafe; gethostname could leave the buffer unterminated |
| radar_tracker | Chunked responses were misread when Transfer-Encoding was the last header; no SIGPIPE protection; per-call timeouts only; relative redirects resolved wrongly; double free on destroy |
| panel_io | stop() on a failed init used an uninitialised mutex; unlocked writes from the receive thread; slow stop() |
| logger | Not thread-safe; `localtime` was not reentrant |
| config_loader | Every key was mandatory and every `*_init()` returned zeros; video sources capped at 4 |
| freshness (all receivers) | Python and the original C measured data age with the wall clock. On the test host the wall clock stepped back about 0.9 s every 31 s (measured), which made stale data briefly look fresh. Multicast and panel receivers now also record CLOCK_MONOTONIC stamps (`last_*_monotonic_ms`, `age_monotonic_ms`), and every link age and OK/STALE decision in the services uses them. Radar and ADS-B were already monotonic. The wall-clock fields are unchanged for compatibility |

## 5. Removed duplicate functions

None. No working code was deleted. One known hazard is documented and left
in place: `tracker_output_settings_init` is defined in `config_loader.c`,
`tracker_control.c` and `tracker_measurement.c` with different signatures. It
is harmless today because the excluded tracker objects are never linked, which
`tests/check_exclusions.sh` enforces. Resolving it means changing excluded
tracking-control modules, which is out of scope.

## 6. Excluded modules and how activation is prevented

Excluded: `missile_manager`, `fence_monitor`, `target_speed_estimator`,
`target_velocity_estimator`, `tracker_control`, `tracker_measurement`,
`tracker_telemetry_publisher`, `external_track_sender`, `local_tracker`,
`joystick_drop_listener`, `owl_md860_interface`, `camera_Selecter`, the
WCS/CCE receivers, panel LED output, and the ADS-B cue/projection helpers.

Activation is prevented in four ways:
- **Nothing calls them.** No code path in `main.c`, `main_runtime.c` or the
  GUI calls them, and no configuration key starts them.
- **Link check.** `tests/check_exclusions.sh` (run by `make check`) fails if
  any symbol of an excluded object appears in `build/main_display`. It also
  fails if the integration objects reference `mt_wcs_*`, `mt_cce_*`, panel LED
  output, or the ADS-B cue/projection helpers.
- **No tracker callback.** The camera receiver is created with a NULL
  tracker-control callback.
- **Menus stay inactive.** The Tracking menu actions stay disabled, and the
  Overlays items for ADS-B/radar boxes only change their menu label.

## 7. Not migrated, with reasons

| Feature | Reason |
|---|---|
| OpenCV HUD overlays: artificial horizon, star field, PPI, IMU HUD rows, spotlight | The GTK GUI reproduces the supplied reference HUD artwork, which does not contain them. Adding them would redesign the GUI. Values are shown in the diagnostics views instead |
| ADS-B/radar cue boxes, projection onto video, PPI | Excluded by scope (target cueing) |
| Parallel open attempts across all sources (Python launches several at once) | The C session opens one source at a time on a helper thread. Switching stays non-blocking, and a hung attempt is abandoned, not waited for |
| Windows camera enumeration (`cv2_enumerate_cameras`) | Linux-only target. sysfs V4L2 names replace it |

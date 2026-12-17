# config.ini parameter reference

`config/config.ini` is the only runtime configuration file. It is parsed once at
startup by `load_app_config()` and checked by `app_config_validate()`, both in
`src/config_loader.c` / `include/config_loader.h`. That module is the
centralized configuration module; no other module parses the INI.

## How values are resolved

| Situation | Behavior |
|---|---|
| Section or key missing | The default in the tables below is used (the Python dataclass default, or for C-only keys the shipped value). |
| Value cannot be parsed (e.g. `port = abc`, `enabled = maybe`) | Startup stops with `Configuration error: [section] key: invalid ... value`. Exit status 1. |
| Value parses but is out of range | `app_config_validate()` stops startup with `Configuration error: [section] key: reason`. `--check-config` reports the same error. |
| Configuration file missing | Startup stops with an error. Python silently used defaults here; C does not. |
| More than 16 video sources | Load error. Fixed array capacity. |
| String longer than its buffer | Load error. Values are never truncated silently. |

Booleans accept `true/false`, `yes/no`, `on/off` and `1/0`, case-insensitive.
Inline `#` and `;` comments are allowed. Video lists are comma-separated, so
paths cannot contain commas.

## Parameters used by the application

Module abbreviations: **cfg** config_loader, **rt** main_runtime services,
**vm** video_manager (VideoSession), **vs** video_sources, **mt**
multicast_telemetry, **pio** panel_io, **rdr** radar_tracker, **adsb**
adsb_tracker, **gui** gui/hud/context_menu/window_manager, **log** logger.

### [app]
| Key | Purpose | Default | Type | Valid | Module |
|---|---|---|---|---|---|
| version | Version string printed at startup and in logs | unknown | string | any | cfg, rt |
| console_debug | Verbose console output. Does not change file logging | false | bool | | log |

### [logging] (new)
| Key | Purpose | Default | Type | Valid | Module |
|---|---|---|---|---|---|
| directory | Log file directory. Created if missing. Empty means `logs` | logs | path | writable dir | log, rt |
| fallback_directory | Used if `directory` is unusable. Empty means `$TMPDIR/main_display_logs` | (empty) | path | | log |
| level | Minimum file log level | info | enum | debug, info, warning, error, critical | log |

If neither directory can be used, the application runs without log files and
prints one warning.

### [gui]
| Key | Purpose | Default | Type | Valid | Module |
|---|---|---|---|---|---|
| display_mode | `hud` (live display) or `mockup` (static PNG) | hud | enum | hud, mockup | gui |
| background_image | Video-unavailable splash artwork | assets/background.png | path | readable PNG | gui |
| mockup_image | Mockup artwork | assets/mockup.png | path | readable PNG | gui |
| font_directory | Bundled fonts registered with fontconfig | assets/fonts | path | | gui |
| fullscreen | Start fullscreen on the monitor under the pointer | false | bool | | gui |
| menu_style (new) | `canvas`: MENU button and menus drawn in the frame (main.py layout: button bottom-right, submenu left of the root column). `gtk`: the previous GTK popup menus | canvas | enum | canvas, gtk | gui |

The `background_*`, `text_*`, `font_scale`, `font_thickness` and
`startup_message` keys in `[gui]` are parsed and validated (`font_scale` > 0)
but have no effect in the GTK GUI.

### [window]
| Key | Purpose | Default | Type | Valid | Module |
|---|---|---|---|---|---|
| frame_width, frame_height | Window size when not fullscreen; size of `--render` output | 1920, 1080 | int | > 0 | gui |
| branding_text | Window title | CROSSHAIR | string | | gui |
| graticule_modes, default_graticule_mode | Grid Select entries and the startup grid | Horizontal..Blank, Blank | list, string | 1..8 modes | gui |
| ui_poll_interval_sec | Redraw and diagnostics refresh period | 0.10 | float s | > 0 | gui |
| artificial_horizon_enabled, star_field_enabled, adsb_overlay_enabled, adsb_cue_overlay_enabled, radar_cue_overlay_enabled | Initial state of the Overlays menu items. These items only change their menu label | see file | bool | | gui |

### [video]
| Key | Purpose | Default | Type | Valid | Module |
|---|---|---|---|---|---|
| source_labels, source_paths | Video sources. Paths may be `/dev/videoN`, a camera index, `rtsp://`, another FFmpeg URL (`tcp://`, `udp://`), a file, or a GStreamer pipeline without commas | SDI + 3 RTSP | lists | 1..16 entries, equal length, non-empty | vs, vm |
| default_source | Startup source label, or `internal` to wait for a local camera | (empty) | string | label or internal | vs, rt |
| default_source_index | Startup source when `default_source` is empty or unknown | 0 | int | 0..count-1 | vs |
| internal_source_index, internal_source_name | Preferred local camera. The name is matched case-insensitively against the V4L2 device name | -1, (empty) | int, string | | vs |
| internal_enumeration_wait_sec | How long to wait for a local camera before falling back | 5.0 | float s | >= 0 | rt |
| open_timeout_sec | Open attempt limit. A hung attempt is abandoned after this plus 2 s grace | 10.0 | float s | > 0 | vm |
| frame_timeout_sec | No new frame for this long counts as a stream failure | 2.0 | float s | > 0 | vm |
| frozen_frame_timeout_sec | Unchanged V4L2 content for this long counts as a failure. 0 disables | 3.0 | float s | >= 0 | vm |
| retry_interval_sec | Backoff before retrying a failed source | 5.0 | float s | > 0 | vm |
| v4l2_width, v4l2_height, v4l2_fourcc | Requested V4L2 mode. 0x0 selects the largest advertised mode (`v4l2-ctl`) | 0, 0, (empty) | int, string | >= 0 | vm |
| sdi_canvas_width, sdi_canvas_height | SDI mode when the v4l2 size is 0 | 2048, 1080 | int | >= 0 | vm |
| auto_fallback (new) | After a stream failure on a non-RTSP, non-SDI source, switch to the next ready source | true | bool | | vm |

### [camera_telemetry], [drive_telemetry], [imu_telemetry], [panel_io]
| Key | Purpose | Default (camera / drive / IMU / panel) | Type | Valid | Module |
|---|---|---|---|---|---|
| group_ip | Multicast group | 239.255.2.4 / 239.255.0.1 / 239.255.0.2 / 239.255.2.3 | IPv4 | multicast address | mt, pio |
| port | UDP port | 50104 / 50100 / 50000 / 50103 | int | 1..65535 | mt, pio |
| iface | Local address used to join the group. Empty means the default interface | (empty) | IPv4 | IPv4 or empty | mt, pio |
| staleness_ms (`[panel_io]` only) | Panel link freshness window | 1500 | int ms | > 0 | pio |

If joining the group on `iface` fails (for example, the address is not present
on this host), the receivers join on INADDR_ANY and report the reason in the
diagnostics view.

Camera freshness uses `[tracker_output] stale_after_ms` (default 300), matching
Python. No other `[tracker_output]` key is used.

### [adsb]
| Key | Purpose | Default | Type | Valid | Module |
|---|---|---|---|---|---|
| enabled | Start the ADS-B receiver | false | bool | | rt |
| udp_host, udp_port | SBS-1 (BaseStation) UDP bind address | 0.0.0.0, 30003 | IPv4, int | IPv4, 1..65535 | adsb |
| max_track_age_sec | Remove an aircraft after this long without messages | 15.0 | float s | > 0 | adsb |
| max_radius_km | Range limit (needs a configured own position) | 20.0 | float km | > 0 | adsb |
| display_smoothing_sec, display_prediction_hold_sec, display_drop_after_sec | List smoothing and stale/drop thresholds | 0.35, 10, 10 | float s | >= 0 | adsb |
| geometry_mode | Range/bearing model | ecef | enum | ecef, spherical | adsb |
| altitude_shim_enabled, qnh_hpa, baro_bias_ft, geoid_sep_m, clamp_ft_min, clamp_ft_max | Barometric-to-geometric altitude conversion | true, 1013.25, 0, 0, -2000, 60000 | mixed | qnh 800..1100; min < max | adsb |

The `ppi_*` keys configure the ADS-B PPI scope (`AdsbTrackerModule_configure_ppi`),
shown with MENU > Overlays > PPI Overlay: `ppi_north_up`, `ppi_center_x`/`ppi_center_y`
(used only when both are >= 0; otherwise the scope is centred), `ppi_radius_km`,
`ppi_pixels_per_km` / `ppi_diameter_px` (used when > 0; otherwise the radius is
60 % of the shorter side / 2), `ppi_opacity`, `ppi_ring_count` and
`ppi_show_labels` (squawk labels). The scope shows ADS-B aircraft only. The
`cue_*` keys are parsed for compatibility only: there are no cue boxes.

### [radar]
| Key | Purpose | Default | Type | Valid | Module |
|---|---|---|---|---|---|
| enabled | Start the radar poller | false | bool | | rt |
| host, port, path | HTTP JSON endpoint | 127.0.0.1, 8080, /tracks | string, int, string | bare host; 1..65535; path starts with / | rdr |
| poll_interval_sec, request_timeout_sec | Poll period and whole-request deadline | 0.5, 1.0 | float s | > 0 | rdr |
| max_track_age_sec, max_radius_km | Record expiry and range limit | 5.0, 100.0 | float | > 0 | rdr |
| altitude_reference | Altitude datum of incoming records | agl | enum | agl, msl | rdr |
| display_smoothing_sec, display_prediction_hold_sec, display_drop_after_sec | List smoothing and stale/drop thresholds | 0.35, 3, 3 | float s | >= 0 | rdr |

### [nav_override]
| Key | Purpose | Default | Type | Valid | Module |
|---|---|---|---|---|---|
| gps_override_enabled, lat, lon, alt_m | Static own position used for radar and ADS-B range/bearing in the diagnostic lists. Live IMU GPS is not used for this | false, 0, 0, 0 | bool, float | lat -90..90, lon -180..180 | rt |

### [diagnostics] (new)
| Key | Purpose | Default | Type | Valid | Module |
|---|---|---|---|---|---|
| enabled | Start live services with the GUI. `false` gives the static reference display, same as `--no-services` | true | bool | | main |
| imu_staleness_ms | IMU link freshness window | 1000 | int ms | 1..600000 | rt |
| drive_staleness_ms | Drive link freshness window (Python: 2000) | 2000 | int ms | 1..600000 | rt |
| radar_staleness_sec | Radar link freshness window. 0 means max(2 s, 2 × request_timeout_sec) | 0 | float s | 0..3600 | rt |
| adsb_staleness_sec | ADS-B link freshness window. 0 means `[adsb] max_track_age_sec` | 0 | float s | 0..3600 | rt |
| video_poll_interval_ms | How often the GUI checks for a newer frame | 15 | int ms | 5..1000 | gui |
| source_notice_sec | How long the source name stays in the banner after streaming starts (Python `SOURCE_NOTICE_SEC`) | 2.0 | float s | 0..60 | gui |
| default_view | Detail view shown at startup | off | enum | off, sensors, radar, adsb | gui |
| show_status_band | Show WCS/LCS/CAM labels on the link badges and live values in the bottom band. `false` keeps the reference look: unlabelled badges whose dots still show link state, and empty cells | false | bool | | gui |

## Parsed for compatibility, not used by this application

These keys are still parsed (and some are range-checked) so existing files
keep loading. Nothing in `build/main_display` reads them.
`tests/check_exclusions.sh` verifies that the modules which would read them
are not linked.

| Sections / keys | Reason |
|---|---|
| `[missile]`, `[spot_light]`, `[ULM]`, `[cce_status_receive]`, `[wcs_status_receive]` | Weapon, launcher and engagement status. Excluded |
| `[external_track]`, `[tracker_telemetry_publish]`, `[manual_track]`, `[tracker_output]` (except `stale_after_ms`), `[tracker]` | Tracking-control and command output. Excluded |
| `[camera_geometry]`, `[imu_hud]`, `[astropy]`, the `[adsb]` `cue_*` keys, `[window]` `fov_*`, `linux_opencv_ui_backend`, `highgui_mouse_bindings`, `show_*`, `hud_*`, `status_blink_hz`, `branding_Slogan` | Belong to OpenCV HUD overlays and projections that were not carried into the GTK display |

## Fixed in code (not configurable)

| Constant | Value | Where | Why |
|---|---|---|---|
| UDP receive buffer | 65535 bytes | multicast_telemetry, panel_io, adsb_tracker | Largest possible UDP payload. Receives never truncate |
| Receiver poll timeout | 0.25–0.5 s | receivers | Shutdown backstop only. `stop()` wakes receivers immediately with `shutdown()` |
| Transport/UMC header sizes and magic | 24/26 bytes | multicast_telemetry | Protocol definition |
| Radar HTTP size limit | 16 MiB | radar_tracker | Protection against oversized responses |
| Open-attempt grace | 2 s | video_manager | Allows for V4L2 mode probing (`v4l2-ctl`, 1.5 s) |
| SDI reinitialise delay | 0.5 s | video_manager | Avoids a tight loop when the device is missing |
| Buffered-frame threshold | 4 ms | video_manager | A grab faster than this came from a buffer and may be drained |

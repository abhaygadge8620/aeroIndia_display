# Python ZIP versus C: API implementation inventory

Checked on 23 October 2026 against `Main_display_Spacex.zip` in the workspace
and the current `src/` / `include/` folders. No C implementation was changed.
Python was parsed with `ast`; C function bodies, declarations and existing
macro-generated wrappers were inventoried from source. Renamed/combined
counterparts are identified explicitly. No Python modules were imported or
executed, and no build, equivalence tests or device tests were run.

ZIP SHA-256: `0d894fdd762e7065ac8c1fc24a07ab296c27bd5577d56a7bd2b0d1f222cec453`.

[Spreadsheet/CSV version](PYTHON_C_API_COMPARISON.csv) · [README](../README.md)

## What the statuses mean

| Status | Meaning |
|---|---|
| C BODY FOUND | A corresponding source implementation exists, sometimes renamed/private or shared. This is code-presence evidence, not a claim that the full Python contract is implemented correctly. |
| PARTIAL / REPLACED | Related C behavior exists but is combined, structurally different, delegated to an injected backend, or demonstrably incomplete. Read the note. |
| NO DIRECT C API | No direct counterpart was identified in the corresponding C module(s). It can be missing or represented by inlined/GTK replacement behavior; this is not proof that every related visual effect is absent. |
| SHADOWED PYTHON DEFINITION | A later Python definition overrides this occurrence; it is not an additional active API. |
| PYTHON TEST ONLY | Test/harness function; tracked separately from product APIs. No one-to-one C test parity claim. |

**Implementation and integration differ.** Retained library bodies do not
imply that the application links or starts them. No runtime-integration
guidance is provided here. Header links indicate declared C APIs; a body
without a header link can be an internal helper, not externally callable.
Python dataclasses/classes are listed separately because type presence does
not establish field/layout parity or all generated Python methods. Imported
third-party APIs are not project implementations and are outside this inventory.

## Summary

All **43 Python files** in the ZIP were parsed: **808 product function/method occurrences**,
**87 test/harness functions**, **108 class declarations** (including test classes),
and **51 nested/conditional helper definitions**. Private Python methods are included.

| Product function/method status | Occurrences |
|---|---|
| C BODY FOUND | 677 |
| PARTIAL / REPLACED | 21 |
| NO DIRECT C API | 107 |
| SHADOWED PYTHON DEFINITION | 3 |

## Product module summary

| Python file | C bodies found | Partial/replaced | No direct C API | Shadowed |
|---|---|---|---|---|
| `debug_telemetry.py` | 0 | 0 | 9 | 0 |
| `main.py` | 53 | 3 | 0 | 0 |
| `modules/adsb_tracker.py` | 24 | 0 | 4 | 0 |
| `modules/ahrs_onject_renderer.py` | 0 | 0 | 5 | 0 |
| `modules/camera_selector.py` | 4 | 1 | 0 | 0 |
| `modules/config_loader.py` | 5 | 0 | 0 | 0 |
| `modules/context_menu.py` | 16 | 1 | 2 | 0 |
| `modules/drive_motion_estimator.py` | 10 | 0 | 0 | 0 |
| `modules/external_track_sender.py` | 5 | 0 | 0 | 0 |
| `modules/fence_monitor.py` | 9 | 0 | 0 | 0 |
| `modules/ipc_channels.py` | 7 | 0 | 0 | 0 |
| `modules/joystick_drop_listener.py` | 8 | 1 | 0 | 0 |
| `modules/local_tracker.py` | 31 | 1 | 0 | 0 |
| `modules/logger.py` | 2 | 1 | 0 | 0 |
| `modules/missile_manager.py` | 7 | 0 | 0 | 0 |
| `modules/multicast_telemetry.py` | 48 | 5 | 0 | 0 |
| `modules/owl_md860_interface.py` | 206 | 3 | 0 | 1 |
| `modules/panel_io.py` | 10 | 0 | 0 | 0 |
| `modules/radar_tracker.py` | 7 | 0 | 0 | 0 |
| `modules/star_field.py` | 16 | 1 | 5 | 0 |
| `modules/target_speed_estimator.py` | 10 | 0 | 0 | 0 |
| `modules/target_velocity_estimator.py` | 6 | 0 | 0 | 0 |
| `modules/telemetry_structs.py` | 1 | 0 | 0 | 0 |
| `modules/tracker_angle_viewer_model.py` | 13 | 0 | 0 | 0 |
| `modules/tracker_control.py` | 14 | 0 | 0 | 0 |
| `modules/tracker_measurement.py` | 9 | 0 | 0 | 0 |
| `modules/tracker_motion_estimator.py` | 16 | 0 | 0 | 0 |
| `modules/tracker_telemetry_publisher.py` | 6 | 0 | 0 | 0 |
| `modules/video_manager.py` | 14 | 1 | 1 | 0 |
| `modules/video_sources.py` | 17 | 0 | 0 | 0 |
| `modules/window_manager.py` | 103 | 3 | 53 | 2 |
| `tracker_angle_viewer.py` | 0 | 0 | 28 | 0 |

## Missing or unmatched direct APIs

This is the complete no-direct-counterpart list from this source mapping.
A missing private helper does not necessarily require a separate C function;
the full table shows partial/inlined replacements separately.

### debug_telemetry.py

9 unmatched direct API(s):

- `_format_age_ms()` (Python line 30).
- `_camera_name_from_id()` (Python line 37).
- `ValueGrid.__init__()` (Python line 48).
- `ValueGrid.set_value()` (Python line 66).
- `TelemetryDebugWindow.__init__()` (Python line 73).
- `TelemetryDebugWindow._make_text_box()` (Python line 141).
- `TelemetryDebugWindow.refresh_view()` (Python line 153).
- `TelemetryDebugWindow.closeEvent()` (Python line 232).
- `main()` (Python line 239).

### modules/adsb_tracker.py

4 unmatched direct API(s):

- `_alt_color_bgr()` (Python line 91).
- `ADSBTrackerModule.configure_ppi()` (Python line 210).
- `ADSBTrackerModule.set_overlay_callback()` (Python line 272).
- `ADSBTrackerModule.render_ppi_overlay()` (Python line 334).

### modules/ahrs_onject_renderer.py

5 unmatched direct API(s):

- `_rotate_keep_bounds_rgba()` (Python line 5).
- `_fit_rgba_to_wh()` (Python line 17).
- `_alpha_blit()` (Python line 30).
- `RollPitchOverlay.__init__()` (Python line 54).
- `RollPitchOverlay.draw()` (Python line 72).

### modules/context_menu.py

2 unmatched direct API(s):

- `ContextMenuManager._get_text_bitmap()` (Python line 117).
- `ContextMenuManager._alpha_blit()` (Python line 153).

### modules/star_field.py

5 unmatched direct API(s):

- `_location()` (Python line 174).
- `_boresight_az_alt()` (Python line 178).
- `_project_intrinsics()` (Python line 214).
- `_build_altaz_frame()` (Python line 265).
- `_star_radius_for_mag()` (Python line 390).

### modules/video_manager.py

1 unmatched direct API(s):

- `VideoManager._format_requested_mode()` (Python line 352).

### modules/window_manager.py

53 unmatched direct API(s):

- `WindowManager.log_perf_sample()` (Python line 711).
- `WindowManager._load_hud_font()` (Python line 906).
- `WindowManager._anchor_origin()` (Python line 945).
- `WindowManager._measure_text()` (Python line 968).
- `WindowManager._compute_mean_luma()` (Python line 976).
- `WindowManager._background_prefers_dark_text()` (Python line 985).
- `WindowManager._resolve_text_render_colors()` (Python line 996).
- `WindowManager._outline_width_for_font_size()` (Python line 1017).
- `WindowManager._make_roi_patch()` (Python line 1020).
- `WindowManager._make_split_roi_patches()` (Python line 1061).
- `WindowManager.apply_patches()` (Python line 1089).
- `WindowManager._alpha_blit_rgba()` (Python line 1142).
- `WindowManager._get_text_bitmap()` (Python line 1150).
- `WindowManager._build_text_patch()` (Python line 1197).
- `WindowManager._draw_ulm_centered_text()` (Python line 1306).
- `WindowManager._build_ulm_tile_rgba()` (Python line 1321).
- `WindowManager._build_ulm_section_patch()` (Python line 1425).
- `WindowManager._measure_cv2_text()` (Python line 1653).
- `WindowManager._draw_cv2_fallback_text()` (Python line 1669).
- `WindowManager._composite_rgba_layer()` (Python line 1731).
- `WindowManager._draw_cv_text_with_outline()` (Python line 1816).
- `WindowManager._make_rotated_text_sprite()` (Python line 1869).
- `WindowManager._get_status_pill_size()` (Python line 2086).
- `WindowManager.draw_gap_status_indicators()` (Python line 2096).
- `WindowManager._get_branding_layout()` (Python line 2137).
- `WindowManager._overlay_bounds_from_alpha()` (Python line 2171).
- `WindowManager._merge_bounds()` (Python line 2184).
- `WindowManager._overlay_bounds_from_elements()` (Python line 2200).
- `WindowManager._blend_overlay_roi()` (Python line 2257).
- `WindowManager._render_cached_overlay()` (Python line 2294).
- `WindowManager._apply_cached_overlay()` (Python line 2375).
- `WindowManager.draw_branding()` (Python line 2393).
- `WindowManager.draw_hud_panels()` (Python line 2425).
- `WindowManager._draw_combat_glyph()` (Python line 3039).
- `WindowManager._get_combat_glyph_sprite()` (Python line 3079).
- `WindowManager._draw_combat_sprite()` (Python line 3124).
- `WindowManager._draw_igla_s_glyph()` (Python line 3150).
- `WindowManager._stroke_polyline()` (Python line 3264).
- `WindowManager._draw_aircraft_target_glyph()` (Python line 3278).
- `WindowManager._draw_drone_target_glyph()` (Python line 3346).
- `WindowManager._draw_target_flares()` (Python line 3425).
- `WindowManager.draw_spotlight_overlay()` (Python line 3953).
- `WindowManager.draw_article_activation_reticle()` (Python line 4037).
- `WindowManager.draw_manual_track_selection()` (Python line 4086).
- `WindowManager.draw_point_designation_overlay()` (Python line 4154).
- `WindowManager._draw_tracker_debug_panel()` (Python line 4374).
- `WindowManager.show_fps()` (Python line 4995).
- `WindowManager.draw_static_tracking_box_helper()` (Python line 5158).
- `WindowManager.draw_lrf_readout()` (Python line 5281).
- `WindowManager.draw_hover_pan_tilt_tooltip()` (Python line 5335).
- `WindowManager.draw_pan_graticule()` (Python line 5429).
- `WindowManager.draw_tilt_graticule()` (Python line 5473).
- `WindowManager.show_pip_zoom()` (Python line 5945).

### tracker_angle_viewer.py

28 unmatched direct API(s):

- `_format_angle()` (Python line 42).
- `_age_text()` (Python line 48).
- `AnglePlotWidget.__init__()` (Python line 56).
- `AnglePlotWidget.set_series()` (Python line 77).
- `AnglePlotWidget.clear_measurements()` (Python line 94).
- `AnglePlotWidget.paintEvent()` (Python line 100).
- `AnglePlotWidget._draw_series()` (Python line 180).
- `AnglePlotWidget._draw_interactions()` (Python line 221).
- `AnglePlotWidget._draw_cursor()` (Python line 262).
- `AnglePlotWidget._cursor_from_pos()` (Python line 284).
- `AnglePlotWidget._point_for_sample()` (Python line 294).
- `AnglePlotWidget._time_from_x()` (Python line 304).
- `AnglePlotWidget._value_from_y()` (Python line 312).
- `AnglePlotWidget.mouseMoveEvent()` (Python line 319).
- `AnglePlotWidget.leaveEvent()` (Python line 324).
- `AnglePlotWidget.mousePressEvent()` (Python line 329).
- `TrackerAngleViewerWindow.__init__()` (Python line 349).
- `TrackerAngleViewerWindow._build_ui()` (Python line 381).
- `TrackerAngleViewerWindow._make_stat_title()` (Python line 459).
- `TrackerAngleViewerWindow._make_stat_label()` (Python line 464).
- `TrackerAngleViewerWindow._make_button()` (Python line 469).
- `TrackerAngleViewerWindow._pause_plot()` (Python line 479).
- `TrackerAngleViewerWindow._resume_plot()` (Python line 485).
- `TrackerAngleViewerWindow._reset_plot()` (Python line 491).
- `TrackerAngleViewerWindow._refresh()` (Python line 501).
- `TrackerAngleViewerWindow.closeEvent()` (Python line 537).
- `parse_args()` (Python line 547).
- `main()` (Python line 563).

## Partial or structurally replaced APIs

| Python API | Related C implementation | Difference |
|---|---|---|
| `main.py::_load_video_unavailable_background()` | [src/gui.c:15](../src/gui.c#L15) | GUI artwork loading exists, but no equivalent standalone background loader. |
| `main.py::build_video_unavailable_frame()` | [src/main_runtime.c:1751](../src/main_runtime.c#L1751) | C body ignores title/detail-line text; not complete Python frame-rendering parity. |
| `main.py::main()` | [src/main_runtime.c:2156](../src/main_runtime.c#L2156)<br>[src/main_runtime.c:2364](../src/main_runtime.c#L2364)<br>[src/gui.c:184](../src/gui.c#L184) | GTK diagnostic runtime replaces the Python application; not full Python main behavior. |
| `modules/camera_selector.py::CameraSelector.update_preview()` | [src/camera_Selecter.c:423](../src/camera_Selecter.c#L423) | Preview is performed inside the selection loop, not an independently callable update API. |
| `modules/context_menu.py::ContextMenuManager._root_order()` | [src/legacy/context_menu.c:247](../src/legacy/context_menu.c#L247) | Ordering is represented by C menu definitions, not a tuple-returning function. |
| `modules/joystick_drop_listener.py::JoystickDropListener._connection_state_locked()` | [src/joystick_drop_listener.c:1171](../src/joystick_drop_listener.c#L1171)<br>[src/joystick_drop_listener.c:1201](../src/joystick_drop_listener.c#L1201) | Connection state/description are combined in C snapshot processing, not a matching standalone helper. |
| `modules/local_tracker.py::_create_csrt_tracker()` | [src/local_tracker.c:546](../src/local_tracker.c#L546) | Only an injected backend callback is required; no concrete CSRT factory implementation found. |
| `modules/logger.py::get_logger()` | [src/logger.c:476](../src/logger.c#L476) | Caller-owned C logger initialization differs from Python logger registry/handler reuse. |
| `modules/multicast_telemetry.py::_resolve_iface_name_and_ip()` | [src/multicast_telemetry.c:689](../src/multicast_telemetry.c#L689)<br>[src/multicast_telemetry.c:714](../src/multicast_telemetry.c#L714) | Interface resolution/join candidate work is combined in socket helpers; no separate same-contract API. |
| `modules/multicast_telemetry.py::_ipv4_membership_candidates()` | [src/multicast_telemetry.c:689](../src/multicast_telemetry.c#L689)<br>[src/multicast_telemetry.c:714](../src/multicast_telemetry.c#L714) | Interface resolution/join candidate work is combined in socket helpers; no separate same-contract API. |
| `modules/multicast_telemetry.py::DriveMulticastTelemetryReceiver._continuous_rules_for_schema()` | [src/multicast_telemetry.c:1183](../src/multicast_telemetry.c#L1183) | Existing C segment helper combines schema rules/inference/completed-bundle storage; no separate same-contract API. |
| `modules/multicast_telemetry.py::DriveMulticastTelemetryReceiver._infer_continuous_schema_version()` | [src/multicast_telemetry.c:1183](../src/multicast_telemetry.c#L1183) | Existing C segment helper combines schema rules/inference/completed-bundle storage; no separate same-contract API. |
| `modules/multicast_telemetry.py::DriveMulticastTelemetryReceiver._store_completed_continuous_bundle()` | [src/multicast_telemetry.c:1183](../src/multicast_telemetry.c#L1183) | Existing C segment helper combines schema rules/inference/completed-bundle storage; no separate same-contract API. |
| `modules/owl_md860_interface.py::SerialComm.__del__()` | [src/owl_md860_interface.c:561](../src/owl_md860_interface.c#L561) | Explicit C close exists; Python automatic destructor behavior is not provided by C. |
| `modules/owl_md860_interface.py::TCPComm.__del__()` | [src/owl_md860_interface.c:561](../src/owl_md860_interface.c#L561) | Explicit C close exists; Python automatic destructor behavior is not provided by C. |
| `modules/owl_md860_interface.py::UDPComm.__del__()` | [src/owl_md860_interface.c:561](../src/owl_md860_interface.c#L561) | Explicit C close exists; Python automatic destructor behavior is not provided by C. |
| `modules/star_field.py::set_astropy_config()` | [src/star_field.c:430](../src/star_field.c#L430) | Independent C astronomy code accepts settings; it does not reproduce the Astropy runtime. |
| `modules/video_manager.py::FreshFrame.detach_capture()` | [src/video_manager.c:1119](../src/video_manager.c#L1119) | No capture-detach/ownership-transfer API; releasing capture is a different operation. |
| `modules/window_manager.py::WindowManager._set_fullscreen_state()` | [src/legacy/window_manager.c:2489](../src/legacy/window_manager.c#L2489) | Toggle exists; not the same explicit-state setter contract. |
| `modules/window_manager.py::WindowManager.get_active_monitor_geometry()` | [src/window_manager.c:132](../src/window_manager.c#L132) | GTK selects monitor geometry internally; no corresponding standalone query API. |
| `modules/window_manager.py::WindowManager._content_rect_for_source()` | [src/legacy/window_manager.c:750](../src/legacy/window_manager.c#L750) | Related content geometry is available under a different interface; no matching helper API. |

## Known limitations when interpreting matches

- The retained camera selector uses OpenCV legacy capture calls. A body exists, but that alone does not demonstrate usable capture with OpenCV 4.
- The local tracker requires supplied backend callbacks. The C tree does not provide the Python OpenCV CSRT factory implementation.
- GTK/Pango/Cairo rendering is not a one-for-one implementation of the Python PIL/OpenCV text caches, ROI patches, sprites or Qt widgets.
- The C astronomy code is a separate implementation, not an Astropy-backed behavioral parity claim.
- Multi-segment telemetry, numeric coercion, serialization, threading and lifecycle behavior need equivalence tests before any parity claim.
- Existing matching declarations/struct names do not prove binary compatibility or matching dataclass fields.
- Product counts include private helpers and alternative/overridden Python definitions; they must not be read as a count of exported C APIs.

## Every Python function and method

Each row below has its source-presence decision. “C declarations” links are
shown only when corresponding declarations were found; none means no public
declaration was identified, not that the body is necessarily absent.

### debug_telemetry.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_format_age_ms()` :30 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `_camera_name_from_id()` :37 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `ValueGrid.__init__()` :48 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `ValueGrid.set_value()` :66 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `TelemetryDebugWindow.__init__()` :73 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `TelemetryDebugWindow._make_text_box()` :141 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `TelemetryDebugWindow.refresh_view()` :153 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `TelemetryDebugWindow.closeEvent()` :232 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `main()` :239 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |

### main.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_configure_opencv_ui_backend()` :18 | C BODY FOUND | `main_configure_opencv_ui_backend`<br>[src/main_runtime.c:561](../src/main_runtime.c#L561) | [include/main.h:507](../include/main.h#L507) | Matching/renamed source body found; no equivalence test executed. |
| `resolve_active_camera_key()` :166 | C BODY FOUND | `main_resolve_active_camera_key`<br>[src/main_runtime.c:148](../src/main_runtime.c#L148) | [include/main.h:397](../include/main.h#L397) | Matching/renamed source body found; no equivalence test executed. |
| `resolve_effective_camera_key()` :182 | C BODY FOUND | `main_resolve_effective_camera_key`<br>[src/main_runtime.c:204](../src/main_runtime.c#L204) | [include/main.h:418](../include/main.h#L418) | Matching/renamed source body found; no equivalence test executed. |
| `get_active_camera_fov_deg()` :198 | C BODY FOUND | `main_get_active_camera_fov_deg`<br>[src/main_runtime.c:275](../src/main_runtime.c#L275) | [include/main.h:439](../include/main.h#L439) | Matching/renamed source body found; no equivalence test executed. |
| `_build_cce_article_statuses()` :208 | C BODY FOUND | `main_build_cce_statuses`<br>[src/main_runtime.c:1316](../src/main_runtime.c#L1316) | [include/main.h:588](../include/main.h#L588) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_build_cce_bcu_statuses()` :224 | C BODY FOUND | `main_build_cce_statuses`<br>[src/main_runtime.c:1316](../src/main_runtime.c#L1316) | [include/main.h:588](../include/main.h#L588) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_should_start_bcu_puncture_timer()` :239 | C BODY FOUND | `main_should_start_bcu_puncture_timer`<br>[src/main_runtime.c:1404](../src/main_runtime.c#L1404) | [include/main.h:594](../include/main.h#L594) | Matching/renamed source body found; no equivalence test executed. |
| `_articles_activated_from_avl()` :259 | C BODY FOUND | `main_articles_activated_from_avl`<br>[src/main_runtime.c:1427](../src/main_runtime.c#L1427) | [include/main.h:602](../include/main.h#L602) | Matching/renamed source body found; no equivalence test executed. |
| `get_selected_article_reticle_offset_mm()` :275 | C BODY FOUND | `main_get_selected_article_reticle_offset_mm`<br>[src/main_runtime.c:1517](../src/main_runtime.c#L1517) | [include/main.h:620](../include/main.h#L620) | Matching/renamed source body found; no equivalence test executed. |
| `format_tracker_mode()` :284 | C BODY FOUND | `main_format_tracker_mode`<br>[src/main_runtime.c:745](../src/main_runtime.c#L745) | [include/main.h:547](../include/main.h#L547) | Matching/renamed source body found; no equivalence test executed. |
| `format_tracker_type()` :294 | C BODY FOUND | `main_format_tracker_type`<br>[src/main_runtime.c:750](../src/main_runtime.c#L750) | [include/main.h:552](../include/main.h#L552) | Matching/renamed source body found; no equivalence test executed. |
| `format_detection_mode()` :302 | C BODY FOUND | `main_format_detection_mode`<br>[src/main_runtime.c:1893](../src/main_runtime.c#L1893) | [include/main.h:711](../include/main.h#L711) | Matching/renamed source body found; no equivalence test executed. |
| `get_display_fov_deg()` :310 | C BODY FOUND | `main_get_display_fov_deg`<br>[src/main_runtime.c:292](../src/main_runtime.c#L292) | [include/main.h:445](../include/main.h#L445) | Matching/renamed source body found; no equivalence test executed. |
| `_first_numeric()` :325 | C BODY FOUND | `main_value_as_double`<br>[src/main_runtime.c:826](../src/main_runtime.c#L826) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_resolve_mapping_path()` :339 | C BODY FOUND | `main_resolve_mapping_path`<br>[src/main_runtime.c:780](../src/main_runtime.c#L780) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_first_numeric_path()` :370 | C BODY FOUND | `main_first_numeric_path`<br>[src/main_runtime.c:853](../src/main_runtime.c#L853) | [include/main.h:557](../include/main.h#L557) | Matching/renamed source body found; no equivalence test executed. |
| `_apply_nav_override()` :382 | C BODY FOUND | `main_apply_nav_override`<br>[src/main_runtime.c:1142](../src/main_runtime.c#L1142) | [include/main.h:569](../include/main.h#L569) | Matching/renamed source body found; no equivalence test executed. |
| `_format_imu_hud_value()` :417 | C BODY FOUND | `main_format_imu_hud_value`<br>[src/main_runtime.c:1186](../src/main_runtime.c#L1186) | [include/main.h:576](../include/main.h#L576) | Matching/renamed source body found; no equivalence test executed. |
| `_build_imu_hud_section()` :448 | C BODY FOUND | `main_build_imu_hud_section`<br>[src/main_runtime.c:1259](../src/main_runtime.c#L1259) | [include/main.h:582](../include/main.h#L582) | Matching/renamed source body found; no equivalence test executed. |
| `_wrap_angle_delta_deg()` :464 | C BODY FOUND | `main_wrap_angle_delta`<br>[src/main_runtime.c:629](../src/main_runtime.c#L629) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_horizontal_to_vertical_fov_deg()` :468 | C BODY FOUND | `main_horizontal_to_vertical_fov_deg`<br>[src/main_runtime.c:637](../src/main_runtime.c#L637) | [include/main.h:520](../include/main.h#L520) | Matching/renamed source body found; no equivalence test executed. |
| `_project_adsb_target_to_frame()` :478 | C BODY FOUND | `main_project_adsb_target_to_frame`<br>[src/main_runtime.c:648](../src/main_runtime.c#L648) | [include/main.h:526](../include/main.h#L526) | Matching/renamed source body found; no equivalence test executed. |
| `_build_adsb_cues()` :509 | C BODY FOUND | `main_build_adsb_cues`<br>[src/main_runtime.c:688](../src/main_runtime.c#L688) | [include/main.h:537](../include/main.h#L537) | Matching/renamed source body found; no equivalence test executed. |
| `_wcs_link_state_ok()` :567 | C BODY FOUND | `main_wcs_link_state_ok`<br>[src/main_runtime.c:1644](../src/main_runtime.c#L1644) | [include/main.h:664](../include/main.h#L664) | Matching/renamed source body found; no equivalence test executed. |
| `_tracking_status_from_wcs()` :586 | C BODY FOUND | `main_tracking_status_from_wcs`<br>[src/main_runtime.c:1658](../src/main_runtime.c#L1658) | [include/main.h:670](../include/main.h#L670) | Matching/renamed source body found; no equivalence test executed. |
| `_resolved_tracking_status_from_wcs()` :595 | C BODY FOUND | `main_resolved_tracking_status_from_wcs`<br>[src/main_runtime.c:1678](../src/main_runtime.c#L1678) | [include/main.h:676](../include/main.h#L676) | Matching/renamed source body found; no equivalence test executed. |
| `_wcs_status_link_ok()` :616 | C BODY FOUND | `main_wcs_status_link_ok`<br>[src/main_runtime.c:1709](../src/main_runtime.c#L1709) | [include/main.h:682](../include/main.h#L682) | Matching/renamed source body found; no equivalence test executed. |
| `_wcs_drive_tracking_active()` :620 | C BODY FOUND | `main_wcs_drive_tracking_active`<br>[src/main_runtime.c:1714](../src/main_runtime.c#L1714) | [include/main.h:687](../include/main.h#L687) | Matching/renamed source body found; no equivalence test executed. |
| `_panel_input_active()` :635 | C BODY FOUND | `main_panel_input_active`<br>[src/main_runtime.c:1561](../src/main_runtime.c#L1561) | [include/main.h:627](../include/main.h#L627) | Matching/renamed source body found; no equivalence test executed. |
| `_panel_skr_tgt_spd()` :645 | C BODY FOUND | `main_panel_skr_tgt_spd`<br>[src/main_runtime.c:1569](../src/main_runtime.c#L1569) | [include/main.h:633](../include/main.h#L633) | Matching/renamed source body found; no equivalence test executed. |
| `_panel_skr_chase()` :653 | C BODY FOUND | `main_panel_skr_chase`<br>[src/main_runtime.c:1578](../src/main_runtime.c#L1578) | [include/main.h:638](../include/main.h#L638) | Matching/renamed source body found; no equivalence test executed. |
| `_panel_skr_heat_fil()` :661 | C BODY FOUND | `main_panel_skr_heat_fil`<br>[src/main_runtime.c:1587](../src/main_runtime.c#L1587) | [include/main.h:643](../include/main.h#L643) | Matching/renamed source body found; no equivalence test executed. |
| `_panel_engagement_status()` :665 | C BODY FOUND | `main_panel_engagement_status`<br>[src/main_runtime.c:1592](../src/main_runtime.c#L1592) | [include/main.h:648](../include/main.h#L648) | Matching/renamed source body found; no equivalence test executed. |
| `_engagement_status_from_cce()` :669 | C BODY FOUND | `main_engagement_status_from_cce`<br>[src/main_runtime.c:1602](../src/main_runtime.c#L1602) | [include/main.h:658](../include/main.h#L658) | Matching/renamed source body found; no equivalence test executed. |
| `_panel_launch_status()` :687 | C BODY FOUND | `main_panel_launch_status`<br>[src/main_runtime.c:1597](../src/main_runtime.c#L1597) | [include/main.h:653](../include/main.h#L653) | Matching/renamed source body found; no equivalence test executed. |
| `track_cam_id_to_camera_key()` :691 | C BODY FOUND | `main_track_cam_id_to_camera_key`<br>[src/main_runtime.c:174](../src/main_runtime.c#L174) | [include/main.h:403](../include/main.h#L403) | Matching/renamed source body found; no equivalence test executed. |
| `camera_key_to_track_cam_id()` :701 | C BODY FOUND | `main_camera_key_to_track_cam_id`<br>[src/main_runtime.c:185](../src/main_runtime.c#L185) | [include/main.h:408](../include/main.h#L408) | Matching/renamed source body found; no equivalence test executed. |
| `resolve_manual_track_cam_id()` :711 | C BODY FOUND | `main_resolve_manual_track_cam_id`<br>[src/main_runtime.c:198](../src/main_runtime.c#L198) | [include/main.h:413](../include/main.h#L413) | Matching/renamed source body found; no equivalence test executed. |
| `get_reticle_center_for_camera()` :718 | C BODY FOUND | `main_get_reticle_center_for_camera`<br>[src/main_runtime.c:310](../src/main_runtime.c#L310) | [include/main.h:452](../include/main.h#L452) | Matching/renamed source body found; no equivalence test executed. |
| `is_sdi_source()` :728 | C BODY FOUND | `main_is_sdi`<br>[src/main_runtime.c:136](../src/main_runtime.c#L136) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `camera_key_to_display_name()` :738 | C BODY FOUND | `main_camera_key_to_display_name`<br>[src/main_runtime.c:419](../src/main_runtime.c#L419) | [include/main.h:482](../include/main.h#L482) | Matching/renamed source body found; no equivalence test executed. |
| `resolve_coordinate_camera_key()` :748 | C BODY FOUND | `main_resolve_coordinate_camera_key`<br>[src/main_runtime.c:225](../src/main_runtime.c#L225) | [include/main.h:425](../include/main.h#L425) | Matching/renamed source body found; no equivalence test executed. |
| `resolve_tracker_camera_key_for_source()` :766 | C BODY FOUND | `main_resolve_tracker_camera_key_for_source`<br>[src/main_runtime.c:246](../src/main_runtime.c#L246) | [include/main.h:432](../include/main.h#L432) | Matching/renamed source body found; no equivalence test executed. |
| `_snap_nearby_dimension()` :785 | C BODY FOUND | `tracker_snap_dimension`<br>[src/tracker_control.c:141](../src/tracker_control.c#L141) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `get_remote_resolution_from_reticle()` :793 | C BODY FOUND | `main_get_remote_resolution_from_reticle`<br>[src/main_runtime.c:338](../src/main_runtime.c#L338) | [include/main.h:458](../include/main.h#L458) | Matching/renamed source body found; no equivalence test executed. |
| `get_coordinate_resolution()` :800 | C BODY FOUND | `main_get_coordinate_resolution`<br>[src/main_runtime.c:430](../src/main_runtime.c#L430) | [include/main.h:487](../include/main.h#L487) | Matching/renamed source body found; no equivalence test executed. |
| `get_display_source_resolution()` :811 | C BODY FOUND | `main_get_display_source_resolution`<br>[src/main_runtime.c:372](../src/main_runtime.c#L372) | [include/main.h:464](../include/main.h#L464) | Matching/renamed source body found; no equivalence test executed. |
| `get_display_source_label()` :817 | C BODY FOUND | `main_get_display_source_label`<br>[src/main_runtime.c:386](../src/main_runtime.c#L386) | [include/main.h:470](../include/main.h#L470) | Matching/renamed source body found; no equivalence test executed. |
| `get_camera_offset_mm()` :833 | C BODY FOUND | `main_get_camera_offset_mm`<br>[src/main_runtime.c:1457](../src/main_runtime.c#L1457) | [include/main.h:608](../include/main.h#L608) | Matching/renamed source body found; no equivalence test executed. |
| `get_spotlight_offsets_mm()` :843 | C BODY FOUND | `main_get_spotlight_offset_mm`<br>[src/main_runtime.c:1485](../src/main_runtime.c#L1485) | [include/main.h:614](../include/main.h#L614) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `is_rtsp_source()` :852 | C BODY FOUND | `main_is_rtsp_source`<br>[src/main_runtime.c:413](../src/main_runtime.c#L413) | [include/main.h:477](../include/main.h#L477) | Matching/renamed source body found; no equivalence test executed. |
| `open_video_source()` :857 | C BODY FOUND | `main_open_video_source`<br>[src/main_runtime.c:604](../src/main_runtime.c#L604) | [include/main.h:513](../include/main.h#L513) | Matching/renamed source body found; no equivalence test executed. |
| `make_source_key()` :873 | C BODY FOUND | `main_make_source_key`<br>[src/main_runtime.c:463](../src/main_runtime.c#L463) | [include/main.h:495](../include/main.h#L495) | Matching/renamed source body found; no equivalence test executed. |
| `_load_video_unavailable_background()` :881 | PARTIAL / REPLACED | `load_artwork`<br>[src/gui.c:15](../src/gui.c#L15) | — | GUI artwork loading exists, but no equivalent standalone background loader. |
| `build_video_unavailable_frame()` :900 | PARTIAL / REPLACED | `main_build_video_unavailable_frame`<br>[src/main_runtime.c:1751](../src/main_runtime.c#L1751) | [include/main.h:698](../include/main.h#L698) | C body ignores title/detail-line text; not complete Python frame-rendering parity. |
| `main()` :927 | PARTIAL / REPLACED | `main_services_create` `main_services_start` `gui_run_with_services`<br>[src/main_runtime.c:2156](../src/main_runtime.c#L2156)<br>[src/main_runtime.c:2364](../src/main_runtime.c#L2364)<br>[src/gui.c:184](../src/gui.c#L184) | [include/main.h:810](../include/main.h#L810)<br>[include/main.h:818](../include/main.h#L818)<br>[include/gui.h:20](../include/gui.h#L20) | GTK diagnostic runtime replaces the Python application; not full Python main behavior. |

### modules/adsb_tracker.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_geodetic_to_ecef()` :19 | C BODY FOUND | `adsb_geodetic_to_ecef`<br>[src/adsb_tracker.c:880](../src/adsb_tracker.c#L880) | — | Matching/renamed source body found; no equivalence test executed. |
| `_ecef_to_enu()` :31 | C BODY FOUND | `adsb_ecef_to_enu`<br>[src/adsb_tracker.c:893](../src/adsb_tracker.c#L893) | — | Matching/renamed source body found; no equivalence test executed. |
| `_az_el_from_enu()` :44 | C BODY FOUND | `adsb_az_el_from_enu`<br>[src/adsb_tracker.c:908](../src/adsb_tracker.c#L908) | — | Matching/renamed source body found; no equivalence test executed. |
| `_haversine_km()` :51 | C BODY FOUND | `adsb_haversine_km`<br>[src/adsb_tracker.c:917](../src/adsb_tracker.c#L917) | — | Matching/renamed source body found; no equivalence test executed. |
| `_bearing_deg()` :62 | C BODY FOUND | `adsb_bearing_deg`<br>[src/adsb_tracker.c:929](../src/adsb_tracker.c#L929) | — | Matching/renamed source body found; no equivalence test executed. |
| `_horizontal_velocity_from_track()` :71 | C BODY FOUND | `adsb_velocity_from_track`<br>[src/adsb_tracker.c:941](../src/adsb_tracker.c#L941) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_baro_to_geo_height_m()` :79 | C BODY FOUND | `AdsbTracker_baro_to_geo_height_m`<br>[src/adsb_tracker.c:950](../src/adsb_tracker.c#L950) | [include/adsb_tracker.h:234](../include/adsb_tracker.h#L234) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_alt_color_bgr()` :91 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `_safe_float()` :97 | C BODY FOUND | `py_safe_float`<br>[src/adsb_tracker.c:306](../src/adsb_tracker.c#L306) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_coerce_parts()` :106 | C BODY FOUND | `adsb_coerce_parts`<br>[src/adsb_tracker.c:833](../src/adsb_tracker.c#L833) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `ADSBTrackerModule.__init__()` :132 | C BODY FOUND | `AdsbTrackerModule_init`<br>[src/adsb_tracker.c:1615](../src/adsb_tracker.c#L1615) | [include/adsb_tracker.h:241](../include/adsb_tracker.h#L241) | Matching/renamed source body found; no equivalence test executed. |
| `ADSBTrackerModule.set_geometry_mode()` :185 | C BODY FOUND | `AdsbTrackerModule_set_geometry_mode`<br>[src/adsb_tracker.c:1659](../src/adsb_tracker.c#L1659) | [include/adsb_tracker.h:249](../include/adsb_tracker.h#L249) | Matching/renamed source body found; no equivalence test executed. |
| `ADSBTrackerModule.configure_altitude_shim()` :188 | C BODY FOUND | `AdsbTrackerModule_configure_altitude_shim`<br>[src/adsb_tracker.c:1677](../src/adsb_tracker.c#L1677) | [include/adsb_tracker.h:252](../include/adsb_tracker.h#L252) | Matching/renamed source body found; no equivalence test executed. |
| `ADSBTrackerModule.configure_ppi()` :210 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `ADSBTrackerModule.configure_display_smoothing()` :243 | C BODY FOUND | `AdsbTrackerModule_configure_display_smoothing`<br>[src/adsb_tracker.c:1704](../src/adsb_tracker.c#L1704) | [include/adsb_tracker.h:260](../include/adsb_tracker.h#L260) | Matching/renamed source body found; no equivalence test executed. |
| `ADSBTrackerModule.set_own_gps()` :258 | C BODY FOUND | `AdsbTrackerModule_set_own_gps`<br>[src/adsb_tracker.c:1722](../src/adsb_tracker.c#L1722) | [include/adsb_tracker.h:267](../include/adsb_tracker.h#L267) | Matching/renamed source body found; no equivalence test executed. |
| `ADSBTrackerModule.set_overlay_callback()` :272 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `ADSBTrackerModule.start()` :275 | C BODY FOUND | `AdsbTrackerModule_start`<br>[src/adsb_tracker.c:1741](../src/adsb_tracker.c#L1741) | [include/adsb_tracker.h:276](../include/adsb_tracker.h#L276) | Matching/renamed source body found; no equivalence test executed. |
| `ADSBTrackerModule.stop()` :282 | C BODY FOUND | `AdsbTrackerModule_stop`<br>[src/adsb_tracker.c:1792](../src/adsb_tracker.c#L1792) | [include/adsb_tracker.h:279](../include/adsb_tracker.h#L279) | Matching/renamed source body found; no equivalence test executed. |
| `ADSBTrackerModule.get_snapshot()` :294 | C BODY FOUND | `AdsbTrackerModule_get_snapshot`<br>[src/adsb_tracker.c:2067](../src/adsb_tracker.c#L2067) | [include/adsb_tracker.h:305](../include/adsb_tracker.h#L305) | Matching/renamed source body found; no equivalence test executed. |
| `ADSBTrackerModule.render_ppi_overlay()` :334 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `ADSBTrackerModule._update_slot_assignments_locked()` :447 | C BODY FOUND | `adsb_update_slots_locked`<br>[src/adsb_tracker.c:1004](../src/adsb_tracker.c#L1004) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `ADSBTrackerModule._predict_row_locked()` :469 | C BODY FOUND | `adsb_display_row_locked`<br>[src/adsb_tracker.c:1918](../src/adsb_tracker.c#L1918) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `ADSBTrackerModule._interpolate_display_row_locked()` :495 | C BODY FOUND | `adsb_display_row_locked`<br>[src/adsb_tracker.c:1918](../src/adsb_tracker.c#L1918) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `ADSBTrackerModule._update_motion_state_locked()` :554 | C BODY FOUND | `adsb_update_motion_locked`<br>[src/adsb_tracker.c:1065](../src/adsb_tracker.c#L1065) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `ADSBTrackerModule._purge_stale()` :617 | C BODY FOUND | `AdsbTrackerModule_purge_stale`<br>[src/adsb_tracker.c:1867](../src/adsb_tracker.c#L1867) | [include/adsb_tracker.h:300](../include/adsb_tracker.h#L300) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `ADSBTrackerModule._rx_loop()` :632 | C BODY FOUND | `adsb_rx_thread`<br>[src/adsb_tracker.c:1508](../src/adsb_tracker.c#L1508) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `ADSBTrackerModule._ingest_basesation_line()` :676 | C BODY FOUND | `AdsbTrackerModule_ingest_line`<br>[src/adsb_tracker.c:1829](../src/adsb_tracker.c#L1829) | [include/adsb_tracker.h:287](../include/adsb_tracker.h#L287) | Renamed/combined source counterpart; full behavioral equivalence is not established. |

### modules/ahrs_onject_renderer.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_rotate_keep_bounds_rgba()` :5 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `_fit_rgba_to_wh()` :17 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `_alpha_blit()` :30 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `RollPitchOverlay.__init__()` :54 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `RollPitchOverlay.draw()` :72 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |

### modules/camera_selector.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `CameraSelector.__init__()` :6 | C BODY FOUND | `camera_selector_init`<br>[src/camera_Selecter.c:382](../src/camera_Selecter.c#L382) | [include/camera_selector.h:38](../include/camera_selector.h#L38) | Matching/renamed source body found; no equivalence test executed. |
| `CameraSelector.scan_cameras()` :13 | C BODY FOUND | `scan_cameras`<br>[src/camera_Selecter.c:77](../src/camera_Selecter.c#L77) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `CameraSelector.update_preview()` :31 | PARTIAL / REPLACED | `camera_selector_select`<br>[src/camera_Selecter.c:423](../src/camera_Selecter.c#L423) | [include/camera_selector.h:54](../include/camera_selector.h#L54) | Preview is performed inside the selection loop, not an independently callable update API. |
| `CameraSelector.draw_osd()` :47 | C BODY FOUND | `draw_osd`<br>[src/camera_Selecter.c:203](../src/camera_Selecter.c#L203) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `CameraSelector.select_camera()` :82 | C BODY FOUND | `camera_selector_select`<br>[src/camera_Selecter.c:423](../src/camera_Selecter.c#L423) | [include/camera_selector.h:54](../include/camera_selector.h#L54) | Renamed/combined source counterpart; full behavioral equivalence is not established. |

### modules/config_loader.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_parse_tuple()` :14 | C BODY FOUND | `parse_int_list` `ini_read_two_floats`<br>[src/config_loader.c:939](../src/config_loader.c#L939)<br>[src/config_loader.c:1028](../src/config_loader.c#L1028) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_get()` :19 | C BODY FOUND | `ini_find`<br>[src/config_loader.c:803](../src/config_loader.c#L803) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_parse_optional_float()` :334 | C BODY FOUND | `parse_optional_float`<br>[src/config_loader.c:549](../src/config_loader.c#L549) | [include/config_loader.h:583](../include/config_loader.h#L583) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_parse_imu_hud_rows()` :348 | C BODY FOUND | `ini_read_imu_hud_rows`<br>[src/config_loader.c:1074](../src/config_loader.c#L1074) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `load_app_config()` :370 | C BODY FOUND | `load_app_config`<br>[src/config_loader.c:1164](../src/config_loader.c#L1164) | [include/config_loader.h:588](../include/config_loader.h#L588) | Matching/renamed source body found; no equivalence test executed. |

### modules/context_menu.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `ContextMenuManager.__init__()` :39 | C BODY FOUND | `context_menu_manager_init`<br>[src/legacy/context_menu.c:189](../src/legacy/context_menu.c#L189) | [include/legacy/context_menu.h:127](../include/legacy/context_menu.h#L127) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `ContextMenuManager._root_order()` :69 | PARTIAL / REPLACED | `root_label`<br>[src/legacy/context_menu.c:247](../src/legacy/context_menu.c#L247) | — | Ordering is represented by C menu definitions, not a tuple-returning function. |
| `ContextMenuManager._root_label()` :78 | C BODY FOUND | `root_label`<br>[src/legacy/context_menu.c:247](../src/legacy/context_menu.c#L247) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `ContextMenuManager._load_font()` :89 | C BODY FOUND | `load_font`<br>[src/legacy/context_menu.c:260](../src/legacy/context_menu.c#L260) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `ContextMenuManager._measure_text()` :108 | C BODY FOUND | `measure_text`<br>[src/legacy/context_menu.c:299](../src/legacy/context_menu.c#L299) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `ContextMenuManager._get_text_bitmap()` :117 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `ContextMenuManager._alpha_blit()` :153 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `ContextMenuManager._draw_text()` :183 | C BODY FOUND | `draw_text`<br>[src/legacy/context_menu.c:518](../src/legacy/context_menu.c#L518) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `ContextMenuManager._draw_text_in_rect()` :219 | C BODY FOUND | `draw_text_in_rect`<br>[src/legacy/context_menu.c:547](../src/legacy/context_menu.c#L547) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `ContextMenuManager.show_menu()` :239 | C BODY FOUND | `context_menu_show_menu`<br>[src/legacy/context_menu.c:571](../src/legacy/context_menu.c#L571) | [include/legacy/context_menu.h:137](../include/legacy/context_menu.h#L137) | Matching/renamed source body found; no equivalence test executed. |
| `ContextMenuManager.hide()` :265 | C BODY FOUND | `context_menu_hide`<br>[src/legacy/context_menu.c:688](../src/legacy/context_menu.c#L688) | [include/legacy/context_menu.h:146](../include/legacy/context_menu.h#L146) | Matching/renamed source body found; no equivalence test executed. |
| `ContextMenuManager.menu_button_rect()` :270 | C BODY FOUND | `context_menu_menu_button_rect`<br>[src/legacy/context_menu.c:696](../src/legacy/context_menu.c#L696) | [include/legacy/context_menu.h:151](../include/legacy/context_menu.h#L151) | Matching/renamed source body found; no equivalence test executed. |
| `ContextMenuManager.menu_anchor_for_frame()` :283 | C BODY FOUND | `context_menu_menu_anchor_for_frame`<br>[src/legacy/context_menu.c:745](../src/legacy/context_menu.c#L745) | [include/legacy/context_menu.h:159](../include/legacy/context_menu.h#L159) | Matching/renamed source body found; no equivalence test executed. |
| `ContextMenuManager.toggle_menu()` :288 | C BODY FOUND | `context_menu_toggle_menu`<br>[src/legacy/context_menu.c:760](../src/legacy/context_menu.c#L760) | [include/legacy/context_menu.h:169](../include/legacy/context_menu.h#L169) | Matching/renamed source body found; no equivalence test executed. |
| `ContextMenuManager.handle_mouse()` :317 | C BODY FOUND | `context_menu_handle_mouse`<br>[src/legacy/context_menu.c:792](../src/legacy/context_menu.c#L792) | [include/legacy/context_menu.h:178](../include/legacy/context_menu.h#L178) | Matching/renamed source body found; no equivalence test executed. |
| `ContextMenuManager.draw()` :413 | C BODY FOUND | `context_menu_draw`<br>[src/legacy/context_menu.c:1219](../src/legacy/context_menu.c#L1219) | [include/legacy/context_menu.h:189](../include/legacy/context_menu.h#L189) | Matching/renamed source body found; no equivalence test executed. |
| `ContextMenuManager._build_layout()` :535 | C BODY FOUND | `build_layout`<br>[src/legacy/context_menu.c:1028](../src/legacy/context_menu.c#L1028) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `ContextMenuManager._clamp_anchor()` :655 | C BODY FOUND | `clamp_anchor`<br>[src/legacy/context_menu.c:977](../src/legacy/context_menu.c#L977) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `ContextMenuManager._point_in_rect()` :664 | C BODY FOUND | `point_in_rect`<br>[src/legacy/context_menu.c:776](../src/legacy/context_menu.c#L776) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |

### modules/drive_motion_estimator.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_normalize_signed_angle_deg()` :8 | C BODY FOUND | `normalize_signed_angle_deg`<br>[src/drive_motion_estimator.c:49](../src/drive_motion_estimator.c#L49) | — | Matching/renamed source body found; no equivalence test executed. |
| `_AxisFilter.reset()` :27 | C BODY FOUND | `axis_filter_reset`<br>[src/drive_motion_estimator.c:94](../src/drive_motion_estimator.c#L94) | — | Matching/renamed source body found; no equivalence test executed. |
| `_AxisFilter._clamp_dt()` :35 | C BODY FOUND | `clamp_dt`<br>[src/drive_motion_estimator.c:122](../src/drive_motion_estimator.c#L122) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_AxisFilter._unwrap_measurement()` :38 | C BODY FOUND | `unwrap_measurement`<br>[src/drive_motion_estimator.c:141](../src/drive_motion_estimator.c#L141) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_AxisFilter._predict()` :48 | C BODY FOUND | `axis_filter_predict`<br>[src/drive_motion_estimator.c:171](../src/drive_motion_estimator.c#L171) | — | Matching/renamed source body found; no equivalence test executed. |
| `_AxisFilter.update()` :56 | C BODY FOUND | `axis_filter_update`<br>[src/drive_motion_estimator.c:226](../src/drive_motion_estimator.c#L226) | — | Matching/renamed source body found; no equivalence test executed. |
| `_AxisFilter.output()` :90 | C BODY FOUND | `axis_filter_output`<br>[src/drive_motion_estimator.c:207](../src/drive_motion_estimator.c#L207) | — | Matching/renamed source body found; no equivalence test executed. |
| `DriveMotionEstimator.__init__()` :97 | C BODY FOUND | `drive_motion_estimator_init`<br>[src/drive_motion_estimator.c:328](../src/drive_motion_estimator.c#L328) | [include/drive_motion_estimator.h:47](../include/drive_motion_estimator.h#L47) | Matching/renamed source body found; no equivalence test executed. |
| `DriveMotionEstimator.reset()` :110 | C BODY FOUND | `drive_motion_estimator_reset`<br>[src/drive_motion_estimator.c:347](../src/drive_motion_estimator.c#L347) | [include/drive_motion_estimator.h:52](../include/drive_motion_estimator.h#L52) | Matching/renamed source body found; no equivalence test executed. |
| `DriveMotionEstimator.update()` :114 | C BODY FOUND | `drive_motion_estimator_update`<br>[src/drive_motion_estimator.c:373](../src/drive_motion_estimator.c#L373) | [include/drive_motion_estimator.h:57](../include/drive_motion_estimator.h#L57) | Matching/renamed source body found; no equivalence test executed. |

### modules/external_track_sender.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `ExternalTrackCommandSender.__post_init__()` :16 | C BODY FOUND | `ExternalTrackCommandSender_init`<br>[src/external_track_sender.c:38](../src/external_track_sender.c#L38) | [include/external_track_sender.h:51](../include/external_track_sender.h#L51) | Matching/renamed source body found; no equivalence test executed. |
| `ExternalTrackCommandSender.close()` :29 | C BODY FOUND | `ExternalTrackCommandSender_close`<br>[src/external_track_sender.c:118](../src/external_track_sender.c#L118) | [include/external_track_sender.h:62](../include/external_track_sender.h#L62) | Matching/renamed source body found; no equivalence test executed. |
| `ExternalTrackCommandSender.send_start()` :35 | C BODY FOUND | `ExternalTrackCommandSender_send_start`<br>[src/external_track_sender.c:171](../src/external_track_sender.c#L171) | [include/external_track_sender.h:67](../include/external_track_sender.h#L67) | Matching/renamed source body found; no equivalence test executed. |
| `ExternalTrackCommandSender.send_drop()` :58 | C BODY FOUND | `ExternalTrackCommandSender_send_drop`<br>[src/external_track_sender.c:198](../src/external_track_sender.c#L198) | [include/external_track_sender.h:77](../include/external_track_sender.h#L77) | Matching/renamed source body found; no equivalence test executed. |
| `ExternalTrackCommandSender._send_payload()` :66 | C BODY FOUND | `ets_send_payload`<br>[src/external_track_sender.c:132](../src/external_track_sender.c#L132) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |

### modules/fence_monitor.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_spherical_to_cartesian()` :100 | C BODY FOUND | `fence_spherical_to_cartesian`<br>[src/fence_monitor.c:119](../src/fence_monitor.c#L119) | [include/fence_monitor.h:165](../include/fence_monitor.h#L165) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_velocity_to_cartesian()` :112 | C BODY FOUND | `fence_velocity_to_cartesian`<br>[src/fence_monitor.c:136](../src/fence_monitor.c#L136) | [include/fence_monitor.h:173](../include/fence_monitor.h#L173) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_solve_intercept_time_s()` :140 | C BODY FOUND | `fence_solve_intercept_time_s`<br>[src/fence_monitor.c:167](../src/fence_monitor.c#L167) | [include/fence_monitor.h:184](../include/fence_monitor.h#L184) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `assess_interception()` :171 | C BODY FOUND | `fence_assess_interception`<br>[src/fence_monitor.c:219](../src/fence_monitor.c#L219) | [include/fence_monitor.h:196](../include/fence_monitor.h#L196) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `compute_fence_metrics()` :203 | C BODY FOUND | `fence_compute_metrics`<br>[src/fence_monitor.c:243](../src/fence_monitor.c#L243) | [include/fence_monitor.h:208](../include/fence_monitor.h#L208) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `FenceMonitor.__init__()` :284 | C BODY FOUND | `fence_monitor_init`<br>[src/fence_monitor.c:395](../src/fence_monitor.c#L395) | [include/fence_monitor.h:226](../include/fence_monitor.h#L226) | Matching/renamed source body found; no equivalence test executed. |
| `FenceMonitor.reset()` :306 | C BODY FOUND | `fence_monitor_reset`<br>[src/fence_monitor.c:381](../src/fence_monitor.c#L381) | [include/fence_monitor.h:221](../include/fence_monitor.h#L221) | Matching/renamed source body found; no equivalence test executed. |
| `FenceMonitor._classify_raw()` :316 | C BODY FOUND | `classify_raw`<br>[src/fence_monitor.c:317](../src/fence_monitor.c#L317) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `FenceMonitor.update()` :372 | C BODY FOUND | `fence_monitor_update`<br>[src/fence_monitor.c:437](../src/fence_monitor.c#L437) | [include/fence_monitor.h:240](../include/fence_monitor.h#L240) | Matching/renamed source body found; no equivalence test executed. |

### modules/ipc_channels.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `IPCChannel.__init__()` :6 | C BODY FOUND | `ipc_channel_init`<br>[src/ipc_Channels.c:1135](../src/ipc_Channels.c#L1135) | [include/ipc_Channels.h:229](../include/ipc_Channels.h#L229)<br>[include/owl_md860_interface.h:407](../include/owl_md860_interface.h#L407) | Matching/renamed source body found; no equivalence test executed. |
| `IPCChannel.create_publisher()` :9 | C BODY FOUND | `ipc_channel_create_publisher`<br>[src/ipc_Channels.c:1239](../src/ipc_Channels.c#L1239) | [include/ipc_Channels.h:239](../include/ipc_Channels.h#L239)<br>[include/owl_md860_interface.h:409](../include/owl_md860_interface.h#L409) | Matching/renamed source body found; no equivalence test executed. |
| `IPCChannel.create_subscriber()` :14 | C BODY FOUND | `ipc_channel_create_subscriber`<br>[src/ipc_Channels.c:1249](../src/ipc_Channels.c#L1249) | [include/ipc_Channels.h:249](../include/ipc_Channels.h#L249) | Matching/renamed source body found; no equivalence test executed. |
| `IPCChannel.create_push()` :20 | C BODY FOUND | `ipc_channel_create_push`<br>[src/ipc_Channels.c:1262](../src/ipc_Channels.c#L1262) | [include/ipc_Channels.h:261](../include/ipc_Channels.h#L261) | Matching/renamed source body found; no equivalence test executed. |
| `IPCChannel.create_pull()` :25 | C BODY FOUND | `ipc_channel_create_pull`<br>[src/ipc_Channels.c:1272](../src/ipc_Channels.c#L1272) | [include/ipc_Channels.h:271](../include/ipc_Channels.h#L271) | Matching/renamed source body found; no equivalence test executed. |
| `IPCChannel.send_json()` :31 | C BODY FOUND | `ipc_channel_send_json`<br>[src/ipc_Channels.c:1313](../src/ipc_Channels.c#L1313) | [include/ipc_Channels.h:291](../include/ipc_Channels.h#L291) | Matching/renamed source body found; no equivalence test executed. |
| `IPCChannel.receive_json()` :36 | C BODY FOUND | `ipc_channel_receive_json`<br>[src/ipc_Channels.c:1370](../src/ipc_Channels.c#L1370) | [include/ipc_Channels.h:298](../include/ipc_Channels.h#L298) | Matching/renamed source body found; no equivalence test executed. |

### modules/joystick_drop_listener.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `JoystickDropListener.__init__()` :26 | C BODY FOUND | `joystick_drop_listener_create`<br>[src/joystick_drop_listener.c:1077](../src/joystick_drop_listener.c#L1077) | [include/joystick_drop_listener.h:130](../include/joystick_drop_listener.h#L130) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `JoystickDropListener.start()` :48 | C BODY FOUND | `joystick_drop_listener_start`<br>[src/joystick_drop_listener.c:1118](../src/joystick_drop_listener.c#L1118) | [include/joystick_drop_listener.h:142](../include/joystick_drop_listener.h#L142) | Matching/renamed source body found; no equivalence test executed. |
| `JoystickDropListener.stop()` :58 | C BODY FOUND | `joystick_drop_listener_stop`<br>[src/joystick_drop_listener.c:1150](../src/joystick_drop_listener.c#L1150) | [include/joystick_drop_listener.h:149](../include/joystick_drop_listener.h#L149) | Matching/renamed source body found; no equivalence test executed. |
| `JoystickDropListener.snapshot()` :70 | C BODY FOUND | `joystick_drop_listener_snapshot`<br>[src/joystick_drop_listener.c:1201](../src/joystick_drop_listener.c#L1201) | [include/joystick_drop_listener.h:154](../include/joystick_drop_listener.h#L154) | Matching/renamed source body found; no equivalence test executed. |
| `JoystickDropListener._setup_socket()` :80 | C BODY FOUND | `jdl_setup_socket`<br>[src/joystick_drop_listener.c:985](../src/joystick_drop_listener.c#L985) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `JoystickDropListener._rx_loop()` :99 | C BODY FOUND | `jdl_receive_loop`<br>[src/joystick_drop_listener.c:947](../src/joystick_drop_listener.c#L947) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `JoystickDropListener._extract_buttons()` :125 | C BODY FOUND | `jdl_extract_buttons`<br>[src/joystick_drop_listener.c:826](../src/joystick_drop_listener.c#L826) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `JoystickDropListener._button_key_to_index()` :143 | C BODY FOUND | `jdl_button_key_to_index`<br>[src/joystick_drop_listener.c:640](../src/joystick_drop_listener.c#L640) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `JoystickDropListener._connection_state_locked()` :152 | PARTIAL / REPLACED | `jdl_make_description` `joystick_drop_listener_snapshot`<br>[src/joystick_drop_listener.c:1171](../src/joystick_drop_listener.c#L1171)<br>[src/joystick_drop_listener.c:1201](../src/joystick_drop_listener.c#L1201) | [include/joystick_drop_listener.h:154](../include/joystick_drop_listener.h#L154) | Connection state/description are combined in C snapshot processing, not a matching standalone helper. |

### modules/local_tracker.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_monotonic_now_us()` :11 | C BODY FOUND | `lt_monotonic_now_us`<br>[src/local_tracker.c:158](../src/local_tracker.c#L158) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_create_csrt_tracker()` :15 | PARTIAL / REPLACED | `lt_backend_can_create`<br>[src/local_tracker.c:546](../src/local_tracker.c#L546) | — | Only an injected backend callback is required; no concrete CSRT factory implementation found. |
| `_clamp_scale()` :64 | C BODY FOUND | `lt_clamp_scale`<br>[src/local_tracker.c:203](../src/local_tracker.c#L203) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_resize_frame()` :72 | C BODY FOUND | `lt_prepare_scaled_frame`<br>[src/local_tracker.c:225](../src/local_tracker.c#L225) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_scale_bbox_to_processing_space()` :84 | C BODY FOUND | `lt_scale_bbox_to_processing_space`<br>[src/local_tracker.c:297](../src/local_tracker.c#L297) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_scale_bbox_to_source_space()` :95 | C BODY FOUND | `lt_scale_bbox_to_source_space`<br>[src/local_tracker.c:318](../src/local_tracker.c#L318) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_bbox_center()` :111 | C BODY FOUND | `lt_bbox_center`<br>[src/local_tracker.c:359](../src/local_tracker.c#L359) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_bbox_jump_distance_px()` :116 | C BODY FOUND | `lt_bbox_jump_distance_px`<br>[src/local_tracker.c:365](../src/local_tracker.c#L365) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `LocalTrackerController.__init__()` :123 | C BODY FOUND | `local_tracker_controller_create`<br>[src/local_tracker.c:553](../src/local_tracker.c#L553) | [include/local_tracker.h:170](../include/local_tracker.h#L170) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `LocalTrackerController.state()` :130 | C BODY FOUND | `local_tracker_controller_get_state`<br>[src/local_tracker.c:612](../src/local_tracker.c#L612) | [include/local_tracker.h:190](../include/local_tracker.h#L190) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `LocalTrackerController.is_active()` :133 | C BODY FOUND | `local_tracker_controller_is_active`<br>[src/local_tracker.c:605](../src/local_tracker.c#L605) | [include/local_tracker.h:184](../include/local_tracker.h#L184) | Matching/renamed source body found; no equivalence test executed. |
| `LocalTrackerController._append_history()` :136 | C BODY FOUND | `lt_append_history`<br>[src/local_tracker.c:431](../src/local_tracker.c#L431) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `LocalTrackerController._jump_limit_px()` :162 | C BODY FOUND | `lt_jump_limit_px`<br>[src/local_tracker.c:496](../src/local_tracker.c#L496) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `LocalTrackerController.start()` :169 | C BODY FOUND | `local_tracker_controller_start`<br>[src/local_tracker.c:810](../src/local_tracker.c#L810) | [include/local_tracker.h:204](../include/local_tracker.h#L204) | Matching/renamed source body found; no equivalence test executed. |
| `LocalTrackerController.stop()` :237 | C BODY FOUND | `local_tracker_controller_stop`<br>[src/local_tracker.c:834](../src/local_tracker.c#L834) | [include/local_tracker.h:222](../include/local_tracker.h#L222) | Matching/renamed source body found; no equivalence test executed. |
| `LocalTrackerController.update()` :244 | C BODY FOUND | `local_tracker_controller_update`<br>[src/local_tracker.c:978](../src/local_tracker.c#L978) | [include/local_tracker.h:228](../include/local_tracker.h#L228) | Matching/renamed source body found; no equivalence test executed. |
| `LocalTrackerController.get_bbox()` :312 | C BODY FOUND | `local_tracker_controller_get_bbox`<br>[src/local_tracker.c:1033](../src/local_tracker.c#L1033) | [include/local_tracker.h:243](../include/local_tracker.h#L243) | Matching/renamed source body found; no equivalence test executed. |
| `LocalTrackerController.get_history_points()` :320 | C BODY FOUND | `local_tracker_controller_get_history_points`<br>[src/local_tracker.c:1045](../src/local_tracker.c#L1045) | [include/local_tracker.h:250](../include/local_tracker.h#L250) | Matching/renamed source body found; no equivalence test executed. |
| `_clone_history()` :324 | C BODY FOUND | `local_tracker_controller_get_history_points`<br>[src/local_tracker.c:1045](../src/local_tracker.c#L1045) | [include/local_tracker.h:250](../include/local_tracker.h#L250) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_clone_state()` :335 | C BODY FOUND | `lt_state_clone`<br>[src/local_tracker.c:389](../src/local_tracker.c#L389) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `AsyncLocalTrackerController.__init__()` :356 | C BODY FOUND | `local_tracker_async_create`<br>[src/local_tracker.c:1182](../src/local_tracker.c#L1182) | [include/local_tracker.h:263](../include/local_tracker.h#L263) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `AsyncLocalTrackerController.state()` :373 | C BODY FOUND | `local_tracker_async_get_state`<br>[src/local_tracker.c:1351](../src/local_tracker.c#L1351) | [include/local_tracker.h:313](../include/local_tracker.h#L313) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `AsyncLocalTrackerController.is_active()` :377 | C BODY FOUND | `local_tracker_async_is_active`<br>[src/local_tracker.c:1339](../src/local_tracker.c#L1339) | [include/local_tracker.h:308](../include/local_tracker.h#L308) | Matching/renamed source body found; no equivalence test executed. |
| `AsyncLocalTrackerController.start()` :381 | C BODY FOUND | `local_tracker_async_start`<br>[src/local_tracker.c:1227](../src/local_tracker.c#L1227) | [include/local_tracker.h:272](../include/local_tracker.h#L272) | Matching/renamed source body found; no equivalence test executed. |
| `AsyncLocalTrackerController.stop()` :411 | C BODY FOUND | `local_tracker_async_stop`<br>[src/local_tracker.c:1255](../src/local_tracker.c#L1255) | [include/local_tracker.h:288](../include/local_tracker.h#L288) | Matching/renamed source body found; no equivalence test executed. |
| `AsyncLocalTrackerController.submit_frame()` :424 | C BODY FOUND | `local_tracker_async_submit_frame`<br>[src/local_tracker.c:1266](../src/local_tracker.c#L1266) | [include/local_tracker.h:293](../include/local_tracker.h#L293) | Matching/renamed source body found; no equivalence test executed. |
| `AsyncLocalTrackerController.get_bbox()` :450 | C BODY FOUND | `local_tracker_async_get_bbox`<br>[src/local_tracker.c:1369](../src/local_tracker.c#L1369) | [include/local_tracker.h:322](../include/local_tracker.h#L322) | Matching/renamed source body found; no equivalence test executed. |
| `AsyncLocalTrackerController.get_history_points()` :454 | C BODY FOUND | `local_tracker_async_get_history_points`<br>[src/local_tracker.c:1381](../src/local_tracker.c#L1381) | [include/local_tracker.h:327](../include/local_tracker.h#L327) | Matching/renamed source body found; no equivalence test executed. |
| `AsyncLocalTrackerController.shutdown()` :458 | C BODY FOUND | `local_tracker_async_shutdown`<br>[src/local_tracker.c:1397](../src/local_tracker.c#L1397) | [include/local_tracker.h:335](../include/local_tracker.h#L335) | Matching/renamed source body found; no equivalence test executed. |
| `AsyncLocalTrackerController._take_pending()` :467 | C BODY FOUND | `lt_async_take_pending`<br>[src/local_tracker.c:1114](../src/local_tracker.c#L1114) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `AsyncLocalTrackerController._update_preprocessed()` :487 | C BODY FOUND | `lt_update_preprocessed`<br>[src/local_tracker.c:857](../src/local_tracker.c#L857) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `AsyncLocalTrackerController._worker_loop()` :552 | C BODY FOUND | `lt_async_worker`<br>[src/local_tracker.c:1154](../src/local_tracker.c#L1154) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |

### modules/logger.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `console_debug_enabled()` :24 | C BODY FOUND | `console_debug_enabled`<br>[src/logger.c:265](../src/logger.c#L265) | [include/logger.h:37](../include/logger.h#L37) | Matching/renamed source body found; no equivalence test executed. |
| `console_debug_print()` :31 | C BODY FOUND | `console_debug_print`<br>[src/logger.c:290](../src/logger.c#L290) | [include/logger.h:38](../include/logger.h#L38) | Matching/renamed source body found; no equivalence test executed. |
| `get_logger()` :35 | PARTIAL / REPLACED | `logger_init`<br>[src/logger.c:476](../src/logger.c#L476) | [include/logger.h:41](../include/logger.h#L41) | Caller-owned C logger initialization differs from Python logger registry/handler reuse. |

### modules/missile_manager.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `MissileManager.__init__()` :9 | C BODY FOUND | `missile_manager_init`<br>[src/missile_manager.c:53](../src/missile_manager.c#L53) | [include/missile_manager.h:40](../include/missile_manager.h#L40) | Matching/renamed source body found; no equivalence test executed. |
| `MissileManager.start_led_countdown()` :51 | C BODY FOUND | `missile_manager_start_led_countdown`<br>[src/missile_manager.c:104](../src/missile_manager.c#L104) | [include/missile_manager.h:55](../include/missile_manager.h#L55) | Matching/renamed source body found; no equivalence test executed. |
| `MissileManager.stop_led_countdown()` :59 | C BODY FOUND | `missile_manager_stop_led_countdown`<br>[src/missile_manager.c:115](../src/missile_manager.c#L115) | [include/missile_manager.h:60](../include/missile_manager.h#L60) | Matching/renamed source body found; no equivalence test executed. |
| `MissileManager.hide_led_bar()` :62 | C BODY FOUND | `missile_manager_hide_led_bar`<br>[src/missile_manager.c:122](../src/missile_manager.c#L122) | [include/missile_manager.h:65](../include/missile_manager.h#L65) | Matching/renamed source body found; no equivalence test executed. |
| `MissileManager.set_missile_state()` :66 | C BODY FOUND | `missile_manager_set_missile_state`<br>[src/missile_manager.c:129](../src/missile_manager.c#L129) | [include/missile_manager.h:70](../include/missile_manager.h#L70) | Matching/renamed source body found; no equivalence test executed. |
| `MissileManager.draw_led_bar()` :73 | C BODY FOUND | `missile_manager_draw_led_bar`<br>[src/missile_manager.c:147](../src/missile_manager.c#L147) | [include/missile_manager.h:77](../include/missile_manager.h#L77) | Matching/renamed source body found; no equivalence test executed. |
| `MissileManager.draw_missiles()` :110 | C BODY FOUND | `missile_manager_draw_missiles`<br>[src/missile_manager.c:210](../src/missile_manager.c#L210) | [include/missile_manager.h:87](../include/missile_manager.h#L87) | Matching/renamed source body found; no equivalence test executed. |

### modules/multicast_telemetry.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_parse_json_payload()` :56 | C BODY FOUND | `mt_parse_payload`<br>[src/multicast_telemetry.c:555](../src/multicast_telemetry.c#L555) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_parse_transport_payload()` :67 | C BODY FOUND | `mt_parse_transport_payload`<br>[src/multicast_telemetry.c:566](../src/multicast_telemetry.c#L566) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_parse_transport_topic_and_payload()` :103 | C BODY FOUND | `mt_parse_topic`<br>[src/multicast_telemetry.c:590](../src/multicast_telemetry.c#L590) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_coerce_axis()` :132 | C BODY FOUND | `mt_coerce_axis`<br>[src/multicast_telemetry.c:1067](../src/multicast_telemetry.c#L1067) | — | Matching/renamed source body found; no equivalence test executed. |
| `_extract_position_deg()` :148 | C BODY FOUND | `mt_position_deg`<br>[src/multicast_telemetry.c:1087](../src/multicast_telemetry.c#L1087) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_maybe_float()` :155 | C BODY FOUND | `mt_maybe_double`<br>[src/multicast_telemetry.c:496](../src/multicast_telemetry.c#L496) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_maybe_int()` :164 | C BODY FOUND | `mt_maybe_int64`<br>[src/multicast_telemetry.c:512](../src/multicast_telemetry.c#L512) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_maybe_bool()` :173 | C BODY FOUND | `mt_maybe_bool`<br>[src/multicast_telemetry.c:532](../src/multicast_telemetry.c#L532) | — | Matching/renamed source body found; no equivalence test executed. |
| `_extract_mapping()` :189 | C BODY FOUND | `mt_mapping`<br>[src/multicast_telemetry.c:1057](../src/multicast_telemetry.c#L1057) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_extract_text()` :197 | C BODY FOUND | `mt_value_text`<br>[src/multicast_telemetry.c:983](../src/multicast_telemetry.c#L983) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_iface_ipv4_address()` :208 | C BODY FOUND | `mt_iface_ipv4`<br>[src/multicast_telemetry.c:689](../src/multicast_telemetry.c#L689) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_resolve_iface_name_and_ip()` :227 | PARTIAL / REPLACED | `mt_iface_ipv4` `mt_socket_create`<br>[src/multicast_telemetry.c:689](../src/multicast_telemetry.c#L689)<br>[src/multicast_telemetry.c:714](../src/multicast_telemetry.c#L714) | — | Interface resolution/join candidate work is combined in socket helpers; no separate same-contract API. |
| `_ipv4_membership_candidates()` :247 | PARTIAL / REPLACED | `mt_iface_ipv4` `mt_socket_create`<br>[src/multicast_telemetry.c:689](../src/multicast_telemetry.c#L689)<br>[src/multicast_telemetry.c:714](../src/multicast_telemetry.c#L714) | — | Interface resolution/join candidate work is combined in socket helpers; no separate same-contract API. |
| `_create_multicast_socket()` :279 | C BODY FOUND | `mt_socket_create`<br>[src/multicast_telemetry.c:714](../src/multicast_telemetry.c#L714) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `WcsStatusSnapshot.is_fresh()` :405 | C BODY FOUND | `mt_wcs_snapshot_is_fresh`<br>[src/multicast_telemetry.c:2056](../src/multicast_telemetry.c#L2056) | [include/multicast_telemetry.h:478](../include/multicast_telemetry.h#L478) | Matching/renamed source body found; no equivalence test executed. |
| `CceTierAvailability.as_dict()` :420 | C BODY FOUND | `mt_cce_tier_as_json`<br>[src/multicast_telemetry.c:2451](../src/multicast_telemetry.c#L2451) | [include/multicast_telemetry.h:567](../include/multicast_telemetry.h#L567) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `CceStatusSnapshot.is_fresh()` :446 | C BODY FOUND | `mt_cce_snapshot_is_fresh`<br>[src/multicast_telemetry.c:2247](../src/multicast_telemetry.c#L2247) | [include/multicast_telemetry.h:525](../include/multicast_telemetry.h#L525) | Matching/renamed source body found; no equivalence test executed. |
| `DriveAxisStateSnapshot.as_dict()` :464 | C BODY FOUND | `mt_drive_axis_state_as_json`<br>[src/multicast_telemetry.c:1492](../src/multicast_telemetry.c#L1492) | [include/multicast_telemetry.h:401](../include/multicast_telemetry.h#L401) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `DriveMulticastTelemetryReceiver.__init__()` :477 | C BODY FOUND | `mt_drive_init`<br>[src/multicast_telemetry.c:1445](../src/multicast_telemetry.c#L1445) | [include/multicast_telemetry.h:374](../include/multicast_telemetry.h#L374) | Matching/renamed source body found; no equivalence test executed. |
| `DriveMulticastTelemetryReceiver.start()` :497 | C BODY FOUND | `mt_drive_start`<br>[src/multicast_telemetry.c:1460](../src/multicast_telemetry.c#L1460) | [include/multicast_telemetry.h:380](../include/multicast_telemetry.h#L380) | Matching/renamed source body found; no equivalence test executed. |
| `DriveMulticastTelemetryReceiver.stop()` :503 | C BODY FOUND | `mt_drive_stop`<br>[src/multicast_telemetry.c:1466](../src/multicast_telemetry.c#L1466) | [include/multicast_telemetry.h:385](../include/multicast_telemetry.h#L385) | Matching/renamed source body found; no equivalence test executed. |
| `DriveMulticastTelemetryReceiver._continuous_rules_for_schema()` :512 | PARTIAL / REPLACED | `mt_merge_segments`<br>[src/multicast_telemetry.c:1183](../src/multicast_telemetry.c#L1183) | — | Existing C segment helper combines schema rules/inference/completed-bundle storage; no separate same-contract API. |
| `DriveMulticastTelemetryReceiver._infer_continuous_schema_version()` :515 | PARTIAL / REPLACED | `mt_merge_segments`<br>[src/multicast_telemetry.c:1183](../src/multicast_telemetry.c#L1183) | — | Existing C segment helper combines schema rules/inference/completed-bundle storage; no separate same-contract API. |
| `DriveMulticastTelemetryReceiver._merge_continuous_segments()` :529 | C BODY FOUND | `mt_merge_segments`<br>[src/multicast_telemetry.c:1183](../src/multicast_telemetry.c#L1183) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `DriveMulticastTelemetryReceiver._store_completed_continuous_bundle()` :545 | PARTIAL / REPLACED | `mt_merge_segments`<br>[src/multicast_telemetry.c:1183](../src/multicast_telemetry.c#L1183) | — | Existing C segment helper combines schema rules/inference/completed-bundle storage; no separate same-contract API. |
| `DriveMulticastTelemetryReceiver._normalize_continuous_payload()` :552 | C BODY FOUND | `mt_continuous_normalize`<br>[src/multicast_telemetry.c:1256](../src/multicast_telemetry.c#L1256) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `DriveMulticastTelemetryReceiver._loop()` :630 | C BODY FOUND | `mt_drive_loop`<br>[src/multicast_telemetry.c:1434](../src/multicast_telemetry.c#L1434) | — | Matching/renamed source body found; no equivalence test executed. |
| `DriveMulticastTelemetryReceiver.get_snapshot()` :671 | C BODY FOUND | `mt_drive_get_snapshot`<br>[src/multicast_telemetry.c:1472](../src/multicast_telemetry.c#L1472) | [include/multicast_telemetry.h:390](../include/multicast_telemetry.h#L390) | Matching/renamed source body found; no equivalence test executed. |
| `DriveMulticastTelemetryReceiver.get_drive_axis_states()` :679 | C BODY FOUND | `mt_drive_get_axis_states`<br>[src/multicast_telemetry.c:1479](../src/multicast_telemetry.c#L1479) | [include/multicast_telemetry.h:395](../include/multicast_telemetry.h#L395) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `CameraMulticastTelemetryReceiver.__init__()` :688 | C BODY FOUND | `mt_camera_init`<br>[src/multicast_telemetry.c:1735](../src/multicast_telemetry.c#L1735) | [include/multicast_telemetry.h:416](../include/multicast_telemetry.h#L416) | Matching/renamed source body found; no equivalence test executed. |
| `CameraMulticastTelemetryReceiver.start()` :706 | C BODY FOUND | `mt_camera_start`<br>[src/multicast_telemetry.c:1753](../src/multicast_telemetry.c#L1753) | [include/multicast_telemetry.h:423](../include/multicast_telemetry.h#L423) | Matching/renamed source body found; no equivalence test executed. |
| `CameraMulticastTelemetryReceiver.stop()` :712 | C BODY FOUND | `mt_camera_stop`<br>[src/multicast_telemetry.c:1759](../src/multicast_telemetry.c#L1759) | [include/multicast_telemetry.h:428](../include/multicast_telemetry.h#L428) | Matching/renamed source body found; no equivalence test executed. |
| `CameraMulticastTelemetryReceiver._loop()` :721 | C BODY FOUND | `mt_camera_loop`<br>[src/multicast_telemetry.c:1721](../src/multicast_telemetry.c#L1721) | — | Matching/renamed source body found; no equivalence test executed. |
| `CameraMulticastTelemetryReceiver.get_tracker_snapshot()` :864 | C BODY FOUND | `mt_camera_get_snapshot`<br>[src/multicast_telemetry.c:1765](../src/multicast_telemetry.c#L1765) | [include/multicast_telemetry.h:433](../include/multicast_telemetry.h#L433) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `ImuMulticastReceiver.__init__()` :947 | C BODY FOUND | `mt_imu_init`<br>[src/multicast_telemetry.c:1965](../src/multicast_telemetry.c#L1965) | [include/multicast_telemetry.h:448](../include/multicast_telemetry.h#L448) | Matching/renamed source body found; no equivalence test executed. |
| `ImuMulticastReceiver.start()` :955 | C BODY FOUND | `mt_imu_start`<br>[src/multicast_telemetry.c:1985](../src/multicast_telemetry.c#L1985) | [include/multicast_telemetry.h:453](../include/multicast_telemetry.h#L453) | Matching/renamed source body found; no equivalence test executed. |
| `ImuMulticastReceiver.stop()` :961 | C BODY FOUND | `mt_imu_stop`<br>[src/multicast_telemetry.c:1991](../src/multicast_telemetry.c#L1991) | [include/multicast_telemetry.h:458](../include/multicast_telemetry.h#L458) | Matching/renamed source body found; no equivalence test executed. |
| `ImuMulticastReceiver._loop()` :970 | C BODY FOUND | `mt_imu_loop`<br>[src/multicast_telemetry.c:1954](../src/multicast_telemetry.c#L1954) | — | Matching/renamed source body found; no equivalence test executed. |
| `ImuMulticastReceiver.get_snapshot()` :1037 | C BODY FOUND | `mt_imu_get_snapshot`<br>[src/multicast_telemetry.c:2017](../src/multicast_telemetry.c#L2017) | [include/multicast_telemetry.h:463](../include/multicast_telemetry.h#L463) | Matching/renamed source body found; no equivalence test executed. |
| `WcsStatusMulticastReceiver.__init__()` :1045 | C BODY FOUND | `mt_wcs_init`<br>[src/multicast_telemetry.c:2163](../src/multicast_telemetry.c#L2163) | [include/multicast_telemetry.h:489](../include/multicast_telemetry.h#L489) | Matching/renamed source body found; no equivalence test executed. |
| `WcsStatusMulticastReceiver.start()` :1062 | C BODY FOUND | `mt_wcs_start`<br>[src/multicast_telemetry.c:2180](../src/multicast_telemetry.c#L2180) | [include/multicast_telemetry.h:495](../include/multicast_telemetry.h#L495) | Matching/renamed source body found; no equivalence test executed. |
| `WcsStatusMulticastReceiver.stop()` :1071 | C BODY FOUND | `mt_wcs_stop`<br>[src/multicast_telemetry.c:2190](../src/multicast_telemetry.c#L2190) | [include/multicast_telemetry.h:500](../include/multicast_telemetry.h#L500) | Matching/renamed source body found; no equivalence test executed. |
| `WcsStatusMulticastReceiver.get_snapshot()` :1082 | C BODY FOUND | `mt_wcs_get_snapshot`<br>[src/multicast_telemetry.c:2197](../src/multicast_telemetry.c#L2197) | [include/multicast_telemetry.h:505](../include/multicast_telemetry.h#L505) | Matching/renamed source body found; no equivalence test executed. |
| `WcsStatusMulticastReceiver.is_link_ok()` :1101 | C BODY FOUND | `mt_wcs_is_link_ok`<br>[src/multicast_telemetry.c:2216](../src/multicast_telemetry.c#L2216) | [include/multicast_telemetry.h:510](../include/multicast_telemetry.h#L510) | Matching/renamed source body found; no equivalence test executed. |
| `WcsStatusMulticastReceiver._loop()` :1104 | C BODY FOUND | `mt_wcs_loop`<br>[src/multicast_telemetry.c:2151](../src/multicast_telemetry.c#L2151) | — | Matching/renamed source body found; no equivalence test executed. |
| `CceStatusMulticastReceiver.__init__()` :1183 | C BODY FOUND | `mt_cce_init`<br>[src/multicast_telemetry.c:2389](../src/multicast_telemetry.c#L2389) | [include/multicast_telemetry.h:536](../include/multicast_telemetry.h#L536) | Matching/renamed source body found; no equivalence test executed. |
| `CceStatusMulticastReceiver.start()` :1200 | C BODY FOUND | `mt_cce_start`<br>[src/multicast_telemetry.c:2405](../src/multicast_telemetry.c#L2405) | [include/multicast_telemetry.h:542](../include/multicast_telemetry.h#L542) | Matching/renamed source body found; no equivalence test executed. |
| `CceStatusMulticastReceiver.stop()` :1209 | C BODY FOUND | `mt_cce_stop`<br>[src/multicast_telemetry.c:2415](../src/multicast_telemetry.c#L2415) | [include/multicast_telemetry.h:547](../include/multicast_telemetry.h#L547) | Matching/renamed source body found; no equivalence test executed. |
| `CceStatusMulticastReceiver.get_snapshot()` :1220 | C BODY FOUND | `mt_cce_get_snapshot`<br>[src/multicast_telemetry.c:2422](../src/multicast_telemetry.c#L2422) | [include/multicast_telemetry.h:552](../include/multicast_telemetry.h#L552) | Matching/renamed source body found; no equivalence test executed. |
| `CceStatusMulticastReceiver.is_link_ok()` :1239 | C BODY FOUND | `mt_cce_is_link_ok`<br>[src/multicast_telemetry.c:2436](../src/multicast_telemetry.c#L2436) | [include/multicast_telemetry.h:557](../include/multicast_telemetry.h#L557) | Matching/renamed source body found; no equivalence test executed. |
| `CceStatusMulticastReceiver._extract_snapshot_payload()` :1243 | C BODY FOUND | `mt_extract_cce`<br>[src/multicast_telemetry.c:2254](../src/multicast_telemetry.c#L2254) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `CceStatusMulticastReceiver._apply_state_snapshot()` :1257 | C BODY FOUND | `mt_cce_process_snapshot`<br>[src/multicast_telemetry.c:2308](../src/multicast_telemetry.c#L2308) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `CceStatusMulticastReceiver._loop()` :1302 | C BODY FOUND | `mt_cce_loop`<br>[src/multicast_telemetry.c:2377](../src/multicast_telemetry.c#L2377) | — | Matching/renamed source body found; no equivalence test executed. |

### modules/owl_md860_interface.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `CameraCommInterface.send_packet()` :79 | C BODY FOUND | `OwlComm_send_packet`<br>[src/owl_md860_interface.c:842](../src/owl_md860_interface.c#L842) | [include/owl_md860_interface.h:357](../include/owl_md860_interface.h#L357) | Matching/renamed source body found; no equivalence test executed. |
| `CameraCommInterface.receive_packet()` :82 | C BODY FOUND | `OwlComm_receive_packet`<br>[src/owl_md860_interface.c:866](../src/owl_md860_interface.c#L866) | [include/owl_md860_interface.h:362](../include/owl_md860_interface.h#L362) | Matching/renamed source body found; no equivalence test executed. |
| `SerialComm.__init__()` :90 | C BODY FOUND | `OwlSerialComm_init`<br>[src/owl_md860_interface.c:401](../src/owl_md860_interface.c#L401) | [include/owl_md860_interface.h:267](../include/owl_md860_interface.h#L267) | Matching/renamed source body found; no equivalence test executed. |
| `SerialComm.is_connected()` :122 | C BODY FOUND | `OwlSerialComm_is_connected`<br>[src/owl_md860_interface.c:632](../src/owl_md860_interface.c#L632) | [include/owl_md860_interface.h:317](../include/owl_md860_interface.h#L317) | Matching/renamed source body found; no equivalence test executed. |
| `SerialComm.send_packet()` :131 | C BODY FOUND | `OwlSerialComm_send_packet`<br>[src/owl_md860_interface.c:604](../src/owl_md860_interface.c#L604) | [include/owl_md860_interface.h:293](../include/owl_md860_interface.h#L293) | Matching/renamed source body found; no equivalence test executed. |
| `SerialComm.receive_packet()` :148 | C BODY FOUND | `OwlSerialComm_receive_packet`<br>[src/owl_md860_interface.c:611](../src/owl_md860_interface.c#L611) | [include/owl_md860_interface.h:299](../include/owl_md860_interface.h#L299) | Matching/renamed source body found; no equivalence test executed. |
| `SerialComm.close()` :166 | C BODY FOUND | `OwlComm_close`<br>[src/owl_md860_interface.c:561](../src/owl_md860_interface.c#L561) | [include/owl_md860_interface.h:283](../include/owl_md860_interface.h#L283) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `SerialComm.__del__()` :175 | PARTIAL / REPLACED | `OwlComm_close`<br>[src/owl_md860_interface.c:561](../src/owl_md860_interface.c#L561) | [include/owl_md860_interface.h:283](../include/owl_md860_interface.h#L283) | Explicit C close exists; Python automatic destructor behavior is not provided by C. |
| `TCPComm.__init__()` :192 | C BODY FOUND | `OwlTCPComm_init`<br>[src/owl_md860_interface.c:454](../src/owl_md860_interface.c#L454) | [include/owl_md860_interface.h:272](../include/owl_md860_interface.h#L272) | Matching/renamed source body found; no equivalence test executed. |
| `TCPComm.is_connected()` :215 | C BODY FOUND | `OwlTCPComm_is_connected`<br>[src/owl_md860_interface.c:637](../src/owl_md860_interface.c#L637) | [include/owl_md860_interface.h:322](../include/owl_md860_interface.h#L322) | Matching/renamed source body found; no equivalence test executed. |
| `TCPComm.send_packet()` :218 | C BODY FOUND | `OwlTCPComm_send_packet`<br>[src/owl_md860_interface.c:680](../src/owl_md860_interface.c#L680) | [include/owl_md860_interface.h:338](../include/owl_md860_interface.h#L338) | Matching/renamed source body found; no equivalence test executed. |
| `TCPComm.receive_packet()` :255 | C BODY FOUND | `OwlComm_receive_packet`<br>[src/owl_md860_interface.c:866](../src/owl_md860_interface.c#L866) | [include/owl_md860_interface.h:362](../include/owl_md860_interface.h#L362) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TCPComm.parse_response_header()` :273 | C BODY FOUND | `OwlTCPComm_parse_response_header`<br>[src/owl_md860_interface.c:650](../src/owl_md860_interface.c#L650) | [include/owl_md860_interface.h:332](../include/owl_md860_interface.h#L332) | Matching/renamed source body found; no equivalence test executed. |
| `TCPComm.close()` :311 | C BODY FOUND | `OwlComm_close`<br>[src/owl_md860_interface.c:561](../src/owl_md860_interface.c#L561) | [include/owl_md860_interface.h:283](../include/owl_md860_interface.h#L283) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TCPComm.__del__()` :320 | PARTIAL / REPLACED | `OwlComm_close`<br>[src/owl_md860_interface.c:561](../src/owl_md860_interface.c#L561) | [include/owl_md860_interface.h:283](../include/owl_md860_interface.h#L283) | Explicit C close exists; Python automatic destructor behavior is not provided by C. |
| `UDPComm.__init__()` :335 | C BODY FOUND | `OwlUDPComm_init`<br>[src/owl_md860_interface.c:500](../src/owl_md860_interface.c#L500) | [include/owl_md860_interface.h:277](../include/owl_md860_interface.h#L277) | Matching/renamed source body found; no equivalence test executed. |
| `UDPComm._background_receive()` :363 | C BODY FOUND | `owl_udp_receiver_thread`<br>[src/owl_md860_interface.c:213](../src/owl_md860_interface.c#L213) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `UDPComm._start_telemetry_listener()` :374 | C BODY FOUND | `owl_telemetry_thread`<br>[src/owl_md860_interface.c:255](../src/owl_md860_interface.c#L255) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `UDPComm.is_connected()` :474 | C BODY FOUND | `OwlUDPComm_is_connected`<br>[src/owl_md860_interface.c:642](../src/owl_md860_interface.c#L642) | [include/owl_md860_interface.h:327](../include/owl_md860_interface.h#L327) | Matching/renamed source body found; no equivalence test executed. |
| `UDPComm.send_packet()` :483 | C BODY FOUND | `OwlUDPComm_send_packet`<br>[src/owl_md860_interface.c:618](../src/owl_md860_interface.c#L618) | [include/owl_md860_interface.h:305](../include/owl_md860_interface.h#L305) | Matching/renamed source body found; no equivalence test executed. |
| `UDPComm.receive_packet()` :495 | C BODY FOUND | `OwlUDPComm_receive_packet`<br>[src/owl_md860_interface.c:625](../src/owl_md860_interface.c#L625) | [include/owl_md860_interface.h:311](../include/owl_md860_interface.h#L311) | Matching/renamed source body found; no equivalence test executed. |
| `UDPComm.close()` :502 | C BODY FOUND | `OwlComm_close`<br>[src/owl_md860_interface.c:561](../src/owl_md860_interface.c#L561) | [include/owl_md860_interface.h:283](../include/owl_md860_interface.h#L283) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `UDPComm.__del__()` :511 | PARTIAL / REPLACED | `OwlComm_close`<br>[src/owl_md860_interface.c:561](../src/owl_md860_interface.c#L561) | [include/owl_md860_interface.h:283](../include/owl_md860_interface.h#L283) | Explicit C close exists; Python automatic destructor behavior is not provided by C. |
| `OwlProtocol.build_packet()` :520 | C BODY FOUND | `OwlProtocol_build_packet`<br>[src/owl_md860_interface.c:737](../src/owl_md860_interface.c#L737) | [include/owl_md860_interface.h:349](../include/owl_md860_interface.h#L349) | Matching/renamed source body found; no equivalence test executed. |
| `OwlProtocol.calculate_crc()` :552 | C BODY FOUND | `OwlProtocol_calculate_crc`<br>[src/owl_md860_interface.c:719](../src/owl_md860_interface.c#L719) | [include/owl_md860_interface.h:344](../include/owl_md860_interface.h#L344) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.__init__()` :574 | C BODY FOUND | `OwlMD860Controller_init`<br>[src/owl_md860_interface.c:951](../src/owl_md860_interface.c#L951) | [include/owl_md860_interface.h:368](../include/owl_md860_interface.h#L368) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.check_liveliness()` :600 | C BODY FOUND | `OwlMD860Controller_check_liveliness`<br>[src/owl_md860_interface.c:1559](../src/owl_md860_interface.c#L1559) | [include/owl_md860_interface.h:395](../include/owl_md860_interface.h#L395) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.get_datetime()` :628 | C BODY FOUND | `OwlMD860Controller_get_datetime`<br>[src/owl_md860_interface.c:1575](../src/owl_md860_interface.c#L1575) | [include/owl_md860_interface.h:400](../include/owl_md860_interface.h#L400) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.lrf_single_measurement()` :674 | C BODY FOUND | `OwlMD860Controller_lrf_single_measurement`<br>[src/owl_md860_interface.c:1312](../src/owl_md860_interface.c#L1312) | [include/owl_md860_interface.h:418](../include/owl_md860_interface.h#L418) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.lrf_start_continuous()` :686 | C BODY FOUND | `OwlMD860Controller_lrf_start_continuous`<br>[src/owl_md860_interface.c:1313](../src/owl_md860_interface.c#L1313) | [include/owl_md860_interface.h:419](../include/owl_md860_interface.h#L419) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.lrf_stop_continuous()` :698 | C BODY FOUND | `OwlMD860Controller_lrf_stop_continuous`<br>[src/owl_md860_interface.c:1314](../src/owl_md860_interface.c#L1314) | [include/owl_md860_interface.h:420](../include/owl_md860_interface.h#L420) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.lrf_align_pointer()` :707 | C BODY FOUND | `OwlMD860Controller_lrf_align_pointer`<br>[src/owl_md860_interface.c:1315](../src/owl_md860_interface.c#L1315) | [include/owl_md860_interface.h:421](../include/owl_md860_interface.h#L421) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.lrf_read_range()` :719 | C BODY FOUND | `OwlMD860Controller_lrf_read_range`<br>[src/owl_md860_interface.c:1316](../src/owl_md860_interface.c#L1316) | [include/owl_md860_interface.h:422](../include/owl_md860_interface.h#L422) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.tracker_enable()` :749 | C BODY FOUND | `OwlMD860Controller_tracker_enable`<br>[src/owl_md860_interface.c:1317](../src/owl_md860_interface.c#L1317) | [include/owl_md860_interface.h:423](../include/owl_md860_interface.h#L423) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.tracker_read_status()` :765 | C BODY FOUND | `OwlMD860Controller_tracker_read_status`<br>[src/owl_md860_interface.c:1318](../src/owl_md860_interface.c#L1318) | [include/owl_md860_interface.h:424](../include/owl_md860_interface.h#L424) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.tracker_set_box_size()` :798 | C BODY FOUND | `OwlMD860Controller_tracker_set_box_size`<br>[src/owl_md860_interface.c:1319](../src/owl_md860_interface.c#L1319) | [include/owl_md860_interface.h:425](../include/owl_md860_interface.h#L425) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.tracker_read_box_size()` :803 | C BODY FOUND | `OwlMD860Controller_tracker_read_box_size`<br>[src/owl_md860_interface.c:1320](../src/owl_md860_interface.c#L1320) | [include/owl_md860_interface.h:426](../include/owl_md860_interface.h#L426) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.tracker_set_mode()` :818 | C BODY FOUND | `OwlMD860Controller_tracker_set_mode`<br>[src/owl_md860_interface.c:1321](../src/owl_md860_interface.c#L1321) | [include/owl_md860_interface.h:427](../include/owl_md860_interface.h#L427) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.tracker_read_mode()` :827 | C BODY FOUND | `OwlMD860Controller_tracker_read_mode`<br>[src/owl_md860_interface.c:1322](../src/owl_md860_interface.c#L1322) | [include/owl_md860_interface.h:428](../include/owl_md860_interface.h#L428) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.tracker_set_lock()` :843 | C BODY FOUND | `OwlMD860Controller_tracker_set_lock`<br>[src/owl_md860_interface.c:1323](../src/owl_md860_interface.c#L1323) | [include/owl_md860_interface.h:429](../include/owl_md860_interface.h#L429) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.tracker_read_lock_mode()` :852 | C BODY FOUND | `OwlMD860Controller_tracker_read_lock_mode`<br>[src/owl_md860_interface.c:1324](../src/owl_md860_interface.c#L1324) | [include/owl_md860_interface.h:430](../include/owl_md860_interface.h#L430) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.tracker_auto_target_detection()` :863 | C BODY FOUND | `OwlMD860Controller_tracker_auto_target_detection`<br>[src/owl_md860_interface.c:1325](../src/owl_md860_interface.c#L1325) | [include/owl_md860_interface.h:431](../include/owl_md860_interface.h#L431) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.tracker_read_auto_detection()` :868 | C BODY FOUND | `OwlMD860Controller_tracker_read_auto_detection`<br>[src/owl_md860_interface.c:1326](../src/owl_md860_interface.c#L1326) | [include/owl_md860_interface.h:432](../include/owl_md860_interface.h#L432) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.tracker_set_type()` :880 | C BODY FOUND | `OwlMD860Controller_tracker_set_type`<br>[src/owl_md860_interface.c:1327](../src/owl_md860_interface.c#L1327) | [include/owl_md860_interface.h:433](../include/owl_md860_interface.h#L433) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.tracker_read_type()` :888 | C BODY FOUND | `OwlMD860Controller_tracker_read_type`<br>[src/owl_md860_interface.c:1328](../src/owl_md860_interface.c#L1328) | [include/owl_md860_interface.h:434](../include/owl_md860_interface.h#L434) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.tracker_set_search_area()` :896 | C BODY FOUND | `OwlMD860Controller_tracker_set_search_area`<br>[src/owl_md860_interface.c:1329](../src/owl_md860_interface.c#L1329) | [include/owl_md860_interface.h:435](../include/owl_md860_interface.h#L435) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.tracker_read_search_area()` :901 | C BODY FOUND | `OwlMD860Controller_tracker_read_search_area`<br>[src/owl_md860_interface.c:1330](../src/owl_md860_interface.c#L1330) | [include/owl_md860_interface.h:436](../include/owl_md860_interface.h#L436) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.tracker_set_confidence()` :909 | C BODY FOUND | `OwlMD860Controller_tracker_set_confidence`<br>[src/owl_md860_interface.c:1331](../src/owl_md860_interface.c#L1331) | [include/owl_md860_interface.h:437](../include/owl_md860_interface.h#L437) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.tracker_read_confidence()` :918 | C BODY FOUND | `OwlMD860Controller_tracker_read_confidence`<br>[src/owl_md860_interface.c:1332](../src/owl_md860_interface.c#L1332) | [include/owl_md860_interface.h:438](../include/owl_md860_interface.h#L438) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_icr_mode()` :931 | C BODY FOUND | `OwlMD860Controller_read_icr_mode`<br>[src/owl_md860_interface.c:1333](../src/owl_md860_interface.c#L1333) | [include/owl_md860_interface.h:439](../include/owl_md860_interface.h#L439) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_icr_mode()` :948 | C BODY FOUND | `OwlMD860Controller_write_icr_mode`<br>[src/owl_md860_interface.c:1334](../src/owl_md860_interface.c#L1334) | [include/owl_md860_interface.h:440](../include/owl_md860_interface.h#L440) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_ircut_filter()` :960 | C BODY FOUND | `OwlMD860Controller_read_ircut_filter`<br>[src/owl_md860_interface.c:1335](../src/owl_md860_interface.c#L1335) | [include/owl_md860_interface.h:441](../include/owl_md860_interface.h#L441) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_ircut_filter()` :977 | C BODY FOUND | `OwlMD860Controller_write_ircut_filter`<br>[src/owl_md860_interface.c:1336](../src/owl_md860_interface.c#L1336) | [include/owl_md860_interface.h:442](../include/owl_md860_interface.h#L442) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_video_orientation()` :989 | C BODY FOUND | `OwlMD860Controller_read_video_orientation`<br>[src/owl_md860_interface.c:1337](../src/owl_md860_interface.c#L1337) | [include/owl_md860_interface.h:443](../include/owl_md860_interface.h#L443) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_video_orientation()` :1006 | C BODY FOUND | `OwlMD860Controller_write_video_orientation`<br>[src/owl_md860_interface.c:1338](../src/owl_md860_interface.c#L1338) | [include/owl_md860_interface.h:444](../include/owl_md860_interface.h#L444) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_black_light_comp()` :1018 | C BODY FOUND | `OwlMD860Controller_read_black_light_comp`<br>[src/owl_md860_interface.c:1339](../src/owl_md860_interface.c#L1339) | [include/owl_md860_interface.h:445](../include/owl_md860_interface.h#L445) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_black_light_comp()` :1035 | C BODY FOUND | `OwlMD860Controller_write_black_light_comp`<br>[src/owl_md860_interface.c:1340](../src/owl_md860_interface.c#L1340) | [include/owl_md860_interface.h:446](../include/owl_md860_interface.h#L446) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_noise_reduction()` :1047 | C BODY FOUND | `OwlMD860Controller_read_noise_reduction`<br>[src/owl_md860_interface.c:1341](../src/owl_md860_interface.c#L1341) | [include/owl_md860_interface.h:447](../include/owl_md860_interface.h#L447) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_noise_reduction()` :1060 | C BODY FOUND | `OwlMD860Controller_write_noise_reduction`<br>[src/owl_md860_interface.c:1342](../src/owl_md860_interface.c#L1342) | [include/owl_md860_interface.h:448](../include/owl_md860_interface.h#L448) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_white_balance_mode()` :1069 | C BODY FOUND | `OwlMD860Controller_read_white_balance_mode`<br>[src/owl_md860_interface.c:1343](../src/owl_md860_interface.c#L1343) | [include/owl_md860_interface.h:449](../include/owl_md860_interface.h#L449) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_white_balance_mode()` :1085 | C BODY FOUND | `OwlMD860Controller_write_white_balance_mode`<br>[src/owl_md860_interface.c:1344](../src/owl_md860_interface.c#L1344) | [include/owl_md860_interface.h:450](../include/owl_md860_interface.h#L450) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_wdr_mode()` :1097 | C BODY FOUND | `OwlMD860Controller_read_wdr_mode`<br>[src/owl_md860_interface.c:1345](../src/owl_md860_interface.c#L1345) | [include/owl_md860_interface.h:451](../include/owl_md860_interface.h#L451) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_wdr_mode()` :1113 | C BODY FOUND | `OwlMD860Controller_write_wdr_mode`<br>[src/owl_md860_interface.c:1346](../src/owl_md860_interface.c#L1346) | [include/owl_md860_interface.h:452](../include/owl_md860_interface.h#L452) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_auto_exposure()` :1125 | C BODY FOUND | `OwlMD860Controller_read_auto_exposure`<br>[src/owl_md860_interface.c:1347](../src/owl_md860_interface.c#L1347) | [include/owl_md860_interface.h:453](../include/owl_md860_interface.h#L453) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_auto_exposure()` :1143 | C BODY FOUND | `OwlMD860Controller_write_auto_exposure`<br>[src/owl_md860_interface.c:1348](../src/owl_md860_interface.c#L1348) | [include/owl_md860_interface.h:454](../include/owl_md860_interface.h#L454) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_defog()` :1152 | C BODY FOUND | `OwlMD860Controller_read_defog`<br>[src/owl_md860_interface.c:1349](../src/owl_md860_interface.c#L1349) | [include/owl_md860_interface.h:455](../include/owl_md860_interface.h#L455) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_defog()` :1168 | C BODY FOUND | `OwlMD860Controller_write_defog`<br>[src/owl_md860_interface.c:1350](../src/owl_md860_interface.c#L1350) | [include/owl_md860_interface.h:456](../include/owl_md860_interface.h#L456) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_gamma_enable()` :1177 | C BODY FOUND | `OwlMD860Controller_read_gamma_enable`<br>[src/owl_md860_interface.c:1351](../src/owl_md860_interface.c#L1351) | [include/owl_md860_interface.h:457](../include/owl_md860_interface.h#L457) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_gamma_enable()` :1194 | C BODY FOUND | `OwlMD860Controller_write_gamma_enable`<br>[src/owl_md860_interface.c:1352](../src/owl_md860_interface.c#L1352) | [include/owl_md860_interface.h:458](../include/owl_md860_interface.h#L458) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_laser_enable()` :1203 | C BODY FOUND | `OwlMD860Controller_read_laser_enable`<br>[src/owl_md860_interface.c:1353](../src/owl_md860_interface.c#L1353) | [include/owl_md860_interface.h:459](../include/owl_md860_interface.h#L459) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_laser_enable()` :1219 | C BODY FOUND | `OwlMD860Controller_write_laser_enable`<br>[src/owl_md860_interface.c:1354](../src/owl_md860_interface.c#L1354) | [include/owl_md860_interface.h:460](../include/owl_md860_interface.h#L460) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_day_config_control()` :1228 | C BODY FOUND | `OwlMD860Controller_write_day_config_control`<br>[src/owl_md860_interface.c:1355](../src/owl_md860_interface.c#L1355) | [include/owl_md860_interface.h:461](../include/owl_md860_interface.h#L461) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_exposure_compensation()` :1243 | C BODY FOUND | `OwlMD860Controller_write_exposure_compensation`<br>[src/owl_md860_interface.c:1356](../src/owl_md860_interface.c#L1356) | [include/owl_md860_interface.h:462](../include/owl_md860_interface.h#L462) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_exposure_compensation_level()` :1256 | C BODY FOUND | `OwlMD860Controller_write_exposure_compensation_level`<br>[src/owl_md860_interface.c:1357](../src/owl_md860_interface.c#L1357) | [include/owl_md860_interface.h:463](../include/owl_md860_interface.h#L463) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_exposure_mode()` :1273 | C BODY FOUND | `OwlMD860Controller_write_exposure_mode`<br>[src/owl_md860_interface.c:1358](../src/owl_md860_interface.c#L1358) | [include/owl_md860_interface.h:464](../include/owl_md860_interface.h#L464) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_day_zoom()` :1297 | C BODY FOUND | `OwlMD860Controller_write_day_zoom`<br>[src/owl_md860_interface.c:1359](../src/owl_md860_interface.c#L1359) | [include/owl_md860_interface.h:465](../include/owl_md860_interface.h#L465) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_day_focus()` :1313 | C BODY FOUND | `OwlMD860Controller_write_day_focus`<br>[src/owl_md860_interface.c:1360](../src/owl_md860_interface.c#L1360) | [include/owl_md860_interface.h:466](../include/owl_md860_interface.h#L466) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_day_lens_stop()` :1329 | C BODY FOUND | `OwlMD860Controller_write_day_lens_stop`<br>[src/owl_md860_interface.c:1361](../src/owl_md860_interface.c#L1361) | [include/owl_md860_interface.h:467](../include/owl_md860_interface.h#L467) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_day_auto_focus()` :1342 | C BODY FOUND | `OwlMD860Controller_write_day_auto_focus`<br>[src/owl_md860_interface.c:1362](../src/owl_md860_interface.c#L1362) | [include/owl_md860_interface.h:468](../include/owl_md860_interface.h#L468) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_day_fov()` :1357 | C BODY FOUND | `OwlMD860Controller_read_day_fov`<br>[src/owl_md860_interface.c:1363](../src/owl_md860_interface.c#L1363) | [include/owl_md860_interface.h:469](../include/owl_md860_interface.h#L469) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_day_fov()` :1370 | C BODY FOUND | `OwlMD860Controller_write_day_fov`<br>[src/owl_md860_interface.c:1364](../src/owl_md860_interface.c#L1364) | [include/owl_md860_interface.h:470](../include/owl_md860_interface.h#L470) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_day_focus_type()` :1380 | C BODY FOUND | `OwlMD860Controller_write_day_focus_type`<br>[src/owl_md860_interface.c:1365](../src/owl_md860_interface.c#L1365) | [include/owl_md860_interface.h:471](../include/owl_md860_interface.h#L471) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_day_focus_mode()` :1394 | C BODY FOUND | `OwlMD860Controller_read_day_focus_mode`<br>[src/owl_md860_interface.c:1366](../src/owl_md860_interface.c#L1366) | [include/owl_md860_interface.h:472](../include/owl_md860_interface.h#L472) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_day_focus_mode()` :1413 | C BODY FOUND | `OwlMD860Controller_write_day_focus_mode`<br>[src/owl_md860_interface.c:1367](../src/owl_md860_interface.c#L1367) | [include/owl_md860_interface.h:473](../include/owl_md860_interface.h#L473) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_day_focus_sensitivity()` :1429 | C BODY FOUND | `OwlMD860Controller_read_day_focus_sensitivity`<br>[src/owl_md860_interface.c:1368](../src/owl_md860_interface.c#L1368) | [include/owl_md860_interface.h:474](../include/owl_md860_interface.h#L474) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_day_focus_sensitivity()` :1448 | C BODY FOUND | `OwlMD860Controller_write_day_focus_sensitivity`<br>[src/owl_md860_interface.c:1369](../src/owl_md860_interface.c#L1369) | [include/owl_md860_interface.h:475](../include/owl_md860_interface.h#L475) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_day_dzoom_enable()` :1461 | C BODY FOUND | `OwlMD860Controller_read_day_dzoom_enable`<br>[src/owl_md860_interface.c:1370](../src/owl_md860_interface.c#L1370) | [include/owl_md860_interface.h:476](../include/owl_md860_interface.h#L476) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_day_dzoom_enable()` :1480 | C BODY FOUND | `OwlMD860Controller_write_day_dzoom_enable`<br>[src/owl_md860_interface.c:1371](../src/owl_md860_interface.c#L1371) | [include/owl_md860_interface.h:477](../include/owl_md860_interface.h#L477) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_day_dzoom()` :1493 | C BODY FOUND | `OwlMD860Controller_write_day_dzoom`<br>[src/owl_md860_interface.c:1372](../src/owl_md860_interface.c#L1372) | [include/owl_md860_interface.h:478](../include/owl_md860_interface.h#L478) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_day_dzoom_stop()` :1508 | C BODY FOUND | `OwlMD860Controller_write_day_dzoom_stop`<br>[src/owl_md860_interface.c:1373](../src/owl_md860_interface.c#L1373) | [include/owl_md860_interface.h:479](../include/owl_md860_interface.h#L479) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_day_dzoom_direct()` :1521 | C BODY FOUND | `OwlMD860Controller_read_day_dzoom_direct`<br>[src/owl_md860_interface.c:1374](../src/owl_md860_interface.c#L1374) | [include/owl_md860_interface.h:480](../include/owl_md860_interface.h#L480) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_day_dzoom_direct()` :1536 | C BODY FOUND | `OwlMD860Controller_write_day_dzoom_direct`<br>[src/owl_md860_interface.c:1375](../src/owl_md860_interface.c#L1375) | [include/owl_md860_interface.h:481](../include/owl_md860_interface.h#L481) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_day_dzoom_mode()` :1545 | C BODY FOUND | `OwlMD860Controller_read_day_dzoom_mode`<br>[src/owl_md860_interface.c:1376](../src/owl_md860_interface.c#L1376) | [include/owl_md860_interface.h:482](../include/owl_md860_interface.h#L482) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_day_dzoom_mode()` :1565 | C BODY FOUND | `OwlMD860Controller_write_day_dzoom_mode`<br>[src/owl_md860_interface.c:1377](../src/owl_md860_interface.c#L1377) | [include/owl_md860_interface.h:483](../include/owl_md860_interface.h#L483) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_day_absolute_focus()` :1579 | C BODY FOUND | `OwlMD860Controller_read_day_absolute_focus`<br>[src/owl_md860_interface.c:1378](../src/owl_md860_interface.c#L1378) | [include/owl_md860_interface.h:484](../include/owl_md860_interface.h#L484) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_day_absolute_focus()` :1592 | C BODY FOUND | `OwlMD860Controller_write_day_absolute_focus`<br>[src/owl_md860_interface.c:1379](../src/owl_md860_interface.c#L1379) | [include/owl_md860_interface.h:485](../include/owl_md860_interface.h#L485) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_zoom()` :1605 | C BODY FOUND | `OwlMD860Controller_write_thermal_zoom`<br>[src/owl_md860_interface.c:1380](../src/owl_md860_interface.c#L1380) | [include/owl_md860_interface.h:486](../include/owl_md860_interface.h#L486) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_focus()` :1619 | C BODY FOUND | `OwlMD860Controller_write_thermal_focus`<br>[src/owl_md860_interface.c:1381](../src/owl_md860_interface.c#L1381) | [include/owl_md860_interface.h:487](../include/owl_md860_interface.h#L487) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_lens_stop()` :1633 | C BODY FOUND | `OwlMD860Controller_write_thermal_lens_stop`<br>[src/owl_md860_interface.c:1382](../src/owl_md860_interface.c#L1382) | [include/owl_md860_interface.h:488](../include/owl_md860_interface.h#L488) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_autofocus()` :1645 | C BODY FOUND | `OwlMD860Controller_write_thermal_autofocus`<br>[src/owl_md860_interface.c:1383](../src/owl_md860_interface.c#L1383) | [include/owl_md860_interface.h:489](../include/owl_md860_interface.h#L489) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_fov()` :1654 | C BODY FOUND | `OwlMD860Controller_read_thermal_fov`<br>[src/owl_md860_interface.c:1384](../src/owl_md860_interface.c#L1384) | [include/owl_md860_interface.h:490](../include/owl_md860_interface.h#L490) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_fov()` :1671 | C BODY FOUND | `OwlMD860Controller_write_thermal_fov`<br>[src/owl_md860_interface.c:1385](../src/owl_md860_interface.c#L1385) | [include/owl_md860_interface.h:491](../include/owl_md860_interface.h#L491) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_lens_stepval()` :1684 | C BODY FOUND | `OwlMD860Controller_read_thermal_lens_stepval`<br>[src/owl_md860_interface.c:1386](../src/owl_md860_interface.c#L1386) | [include/owl_md860_interface.h:492](../include/owl_md860_interface.h#L492) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_lens_stepval()` :1701 | C BODY FOUND | `OwlMD860Controller_write_thermal_lens_stepval`<br>[src/owl_md860_interface.c:1387](../src/owl_md860_interface.c#L1387) | [include/owl_md860_interface.h:493](../include/owl_md860_interface.h#L493) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_fov_deg()` :1715 | C BODY FOUND | `OwlMD860Controller_read_thermal_fov_deg`<br>[src/owl_md860_interface.c:1388](../src/owl_md860_interface.c#L1388) | [include/owl_md860_interface.h:494](../include/owl_md860_interface.h#L494) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_abs_focus()` :1732 | C BODY FOUND | `OwlMD860Controller_read_thermal_abs_focus`<br>[src/owl_md860_interface.c:1389](../src/owl_md860_interface.c#L1389) | [include/owl_md860_interface.h:495](../include/owl_md860_interface.h#L495) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_abs_focus()` :1749 | C BODY FOUND | `OwlMD860Controller_write_thermal_abs_focus`<br>[src/owl_md860_interface.c:1390](../src/owl_md860_interface.c#L1390) | [include/owl_md860_interface.h:496](../include/owl_md860_interface.h#L496) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_lens_temp()` :1762 | C BODY FOUND | `OwlMD860Controller_read_thermal_lens_temp`<br>[src/owl_md860_interface.c:1391](../src/owl_md860_interface.c#L1391) | [include/owl_md860_interface.h:497](../include/owl_md860_interface.h#L497) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_zoom_speed()` :1780 | C BODY FOUND | `OwlMD860Controller_read_thermal_zoom_speed`<br>[src/owl_md860_interface.c:1392](../src/owl_md860_interface.c#L1392) | [include/owl_md860_interface.h:498](../include/owl_md860_interface.h#L498) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_zoom_speed()` :1797 | C BODY FOUND | `OwlMD860Controller_write_thermal_zoom_speed`<br>[src/owl_md860_interface.c:1393](../src/owl_md860_interface.c#L1393) | [include/owl_md860_interface.h:499](../include/owl_md860_interface.h#L499) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_focus_speed()` :1810 | C BODY FOUND | `OwlMD860Controller_read_thermal_focus_speed`<br>[src/owl_md860_interface.c:1394](../src/owl_md860_interface.c#L1394) | [include/owl_md860_interface.h:500](../include/owl_md860_interface.h#L500) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_focus_speed()` :1827 | C BODY FOUND | `OwlMD860Controller_write_thermal_focus_speed`<br>[src/owl_md860_interface.c:1395](../src/owl_md860_interface.c#L1395) | [include/owl_md860_interface.h:501](../include/owl_md860_interface.h#L501) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_config_control()` :1843 | C BODY FOUND | `OwlMD860Controller_write_thermal_config_control`<br>[src/owl_md860_interface.c:1396](../src/owl_md860_interface.c#L1396) | [include/owl_md860_interface.h:502](../include/owl_md860_interface.h#L502) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_int_time()` :1851 | C BODY FOUND | `OwlMD860Controller_read_thermal_int_time`<br>[src/owl_md860_interface.c:1397](../src/owl_md860_interface.c#L1397) | [include/owl_md860_interface.h:503](../include/owl_md860_interface.h#L503) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_integration_time()` :1868 | C BODY FOUND | `OwlMD860Controller_write_thermal_integration_time`<br>[src/owl_md860_interface.c:1398](../src/owl_md860_interface.c#L1398) | [include/owl_md860_interface.h:504](../include/owl_md860_interface.h#L504) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_video_orientation()` :1877 | C BODY FOUND | `OwlMD860Controller_read_thermal_video_orientation`<br>[src/owl_md860_interface.c:1399](../src/owl_md860_interface.c#L1399) | [include/owl_md860_interface.h:505](../include/owl_md860_interface.h#L505) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_video_orientation()` :1894 | C BODY FOUND | `OwlMD860Controller_write_thermal_video_orientation`<br>[src/owl_md860_interface.c:1400](../src/owl_md860_interface.c#L1400) | [include/owl_md860_interface.h:506](../include/owl_md860_interface.h#L506) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_video_palette()` :1903 | C BODY FOUND | `OwlMD860Controller_read_thermal_video_palette`<br>[src/owl_md860_interface.c:1401](../src/owl_md860_interface.c#L1401) | [include/owl_md860_interface.h:507](../include/owl_md860_interface.h#L507) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_video_palette()` :1920 | C BODY FOUND | `OwlMD860Controller_write_thermal_video_palette`<br>[src/owl_md860_interface.c:1402](../src/owl_md860_interface.c#L1402) | [include/owl_md860_interface.h:508](../include/owl_md860_interface.h#L508) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_sharpen()` :1928 | C BODY FOUND | `OwlMD860Controller_read_thermal_sharpen`<br>[src/owl_md860_interface.c:1403](../src/owl_md860_interface.c#L1403) | [include/owl_md860_interface.h:509](../include/owl_md860_interface.h#L509) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_sharpen()` :1945 | C BODY FOUND | `OwlMD860Controller_write_thermal_sharpen`<br>[src/owl_md860_interface.c:1404](../src/owl_md860_interface.c#L1404) | [include/owl_md860_interface.h:510](../include/owl_md860_interface.h#L510) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_noise_filter()` :1953 | C BODY FOUND | `OwlMD860Controller_read_thermal_noise_filter`<br>[src/owl_md860_interface.c:1405](../src/owl_md860_interface.c#L1405) | [include/owl_md860_interface.h:511](../include/owl_md860_interface.h#L511) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_noise_filter()` :1970 | C BODY FOUND | `OwlMD860Controller_write_thermal_noise_filter`<br>[src/owl_md860_interface.c:1406](../src/owl_md860_interface.c#L1406) | [include/owl_md860_interface.h:512](../include/owl_md860_interface.h#L512) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_do_1nuc()` :1978 | C BODY FOUND | `OwlMD860Controller_write_thermal_do_1nuc`<br>[src/owl_md860_interface.c:1407](../src/owl_md860_interface.c#L1407) | [include/owl_md860_interface.h:513](../include/owl_md860_interface.h#L513) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_agc_type()` :1986 | C BODY FOUND | `OwlMD860Controller_read_thermal_agc_type`<br>[src/owl_md860_interface.c:1408](../src/owl_md860_interface.c#L1408) | [include/owl_md860_interface.h:514](../include/owl_md860_interface.h#L514) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_agc_type()` :2003 | C BODY FOUND | `OwlMD860Controller_write_thermal_agc_type`<br>[src/owl_md860_interface.c:1409](../src/owl_md860_interface.c#L1409) | [include/owl_md860_interface.h:515](../include/owl_md860_interface.h#L515) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_plateau_value()` :2010 | C BODY FOUND | `OwlMD860Controller_read_thermal_plateau_value`<br>[src/owl_md860_interface.c:1410](../src/owl_md860_interface.c#L1410) | [include/owl_md860_interface.h:516](../include/owl_md860_interface.h#L516) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_plateau_value()` :2027 | C BODY FOUND | `OwlMD860Controller_write_thermal_plateau_value`<br>[src/owl_md860_interface.c:1411](../src/owl_md860_interface.c#L1411) | [include/owl_md860_interface.h:517](../include/owl_md860_interface.h#L517) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_brightness()` :2034 | C BODY FOUND | `OwlMD860Controller_read_thermal_brightness`<br>[src/owl_md860_interface.c:1412](../src/owl_md860_interface.c#L1412) | [include/owl_md860_interface.h:518](../include/owl_md860_interface.h#L518) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_brightness()` :2051 | C BODY FOUND | `OwlMD860Controller_write_thermal_brightness`<br>[src/owl_md860_interface.c:1413](../src/owl_md860_interface.c#L1413) | [include/owl_md860_interface.h:519](../include/owl_md860_interface.h#L519) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_contrast()` :2058 | C BODY FOUND | `OwlMD860Controller_read_thermal_contrast`<br>[src/owl_md860_interface.c:1414](../src/owl_md860_interface.c#L1414) | [include/owl_md860_interface.h:520](../include/owl_md860_interface.h#L520) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_contrast()` :2075 | C BODY FOUND | `OwlMD860Controller_write_thermal_contrast`<br>[src/owl_md860_interface.c:1415](../src/owl_md860_interface.c#L1415) | [include/owl_md860_interface.h:521](../include/owl_md860_interface.h#L521) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_reticle_cord()` :2082 | C BODY FOUND | `OwlMD860Controller_read_thermal_reticle_cord`<br>[src/owl_md860_interface.c:1416](../src/owl_md860_interface.c#L1416) | [include/owl_md860_interface.h:522](../include/owl_md860_interface.h#L522) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_reticle()` :2099 | C BODY FOUND | `OwlMD860Controller_write_thermal_reticle`<br>[src/owl_md860_interface.c:1417](../src/owl_md860_interface.c#L1417) | [include/owl_md860_interface.h:523](../include/owl_md860_interface.h#L523) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_enable_1nuc()` :2107 | C BODY FOUND | `OwlMD860Controller_read_thermal_enable_1nuc`<br>[src/owl_md860_interface.c:1418](../src/owl_md860_interface.c#L1418) | [include/owl_md860_interface.h:524](../include/owl_md860_interface.h#L524) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_enable_1nuc()` :2124 | C BODY FOUND | `OwlMD860Controller_write_thermal_enable_1nuc`<br>[src/owl_md860_interface.c:1419](../src/owl_md860_interface.c#L1419) | [include/owl_md860_interface.h:525](../include/owl_md860_interface.h#L525) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_gain_limits()` :2131 | C BODY FOUND | `OwlMD860Controller_read_thermal_gain_limits`<br>[src/owl_md860_interface.c:1420](../src/owl_md860_interface.c#L1420) | [include/owl_md860_interface.h:526](../include/owl_md860_interface.h#L526) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_gain_limits()` :2148 | C BODY FOUND | `OwlMD860Controller_write_thermal_gain_limits`<br>[src/owl_md860_interface.c:1421](../src/owl_md860_interface.c#L1421) | [include/owl_md860_interface.h:527](../include/owl_md860_interface.h#L527) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_bpr()` :2155 | C BODY FOUND | `OwlMD860Controller_read_thermal_bpr`<br>[src/owl_md860_interface.c:1422](../src/owl_md860_interface.c#L1422) | [include/owl_md860_interface.h:528](../include/owl_md860_interface.h#L528) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_bpr()` :2172 | C BODY FOUND | `OwlMD860Controller_write_thermal_bpr`<br>[src/owl_md860_interface.c:1423](../src/owl_md860_interface.c#L1423) | [include/owl_md860_interface.h:529](../include/owl_md860_interface.h#L529) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_nuc_gain()` :2179 | C BODY FOUND | `OwlMD860Controller_read_thermal_nuc_gain`<br>[src/owl_md860_interface.c:1424](../src/owl_md860_interface.c#L1424) | [include/owl_md860_interface.h:530](../include/owl_md860_interface.h#L530) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_nuc_gain()` :2196 | C BODY FOUND | `OwlMD860Controller_write_thermal_nuc_gain`<br>[src/owl_md860_interface.c:1425](../src/owl_md860_interface.c#L1425) | [include/owl_md860_interface.h:531](../include/owl_md860_interface.h#L531) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_nuc_offset()` :2203 | C BODY FOUND | `OwlMD860Controller_read_thermal_nuc_offset`<br>[src/owl_md860_interface.c:1426](../src/owl_md860_interface.c#L1426) | [include/owl_md860_interface.h:532](../include/owl_md860_interface.h#L532) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_nuc_offset()` :2220 | C BODY FOUND | `OwlMD860Controller_write_thermal_nuc_offset`<br>[src/owl_md860_interface.c:1427](../src/owl_md860_interface.c#L1427) | [include/owl_md860_interface.h:533](../include/owl_md860_interface.h#L533) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_fps()` :2227 | C BODY FOUND | `OwlMD860Controller_read_thermal_fps`<br>[src/owl_md860_interface.c:1428](../src/owl_md860_interface.c#L1428) | [include/owl_md860_interface.h:534](../include/owl_md860_interface.h#L534) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_fps()` :2244 | C BODY FOUND | `OwlMD860Controller_write_thermal_fps`<br>[src/owl_md860_interface.c:1429](../src/owl_md860_interface.c#L1429) | [include/owl_md860_interface.h:535](../include/owl_md860_interface.h#L535) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_nuc_routine()` :2252 | C BODY FOUND | `OwlMD860Controller_write_thermal_nuc_routine`<br>[src/owl_md860_interface.c:1430](../src/owl_md860_interface.c#L1430) | [include/owl_md860_interface.h:536](../include/owl_md860_interface.h#L536) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_roi()` :2259 | C BODY FOUND | `OwlMD860Controller_read_thermal_roi`<br>[src/owl_md860_interface.c:1431](../src/owl_md860_interface.c#L1431) | [include/owl_md860_interface.h:537](../include/owl_md860_interface.h#L537) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_roi()` :2276 | C BODY FOUND | `OwlMD860Controller_write_thermal_roi`<br>[src/owl_md860_interface.c:1432](../src/owl_md860_interface.c#L1432) | [include/owl_md860_interface.h:538](../include/owl_md860_interface.h#L538) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_focal_length()` :2283 | C BODY FOUND | `OwlMD860Controller_read_thermal_focal_length`<br>[src/owl_md860_interface.c:1433](../src/owl_md860_interface.c#L1433) | [include/owl_md860_interface.h:539](../include/owl_md860_interface.h#L539) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_tail_min()` :2300 | C BODY FOUND | `OwlMD860Controller_read_thermal_tail_min`<br>[src/owl_md860_interface.c:1434](../src/owl_md860_interface.c#L1434) | [include/owl_md860_interface.h:540](../include/owl_md860_interface.h#L540) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_tail_min()` :2317 | C BODY FOUND | `OwlMD860Controller_write_thermal_tail_min`<br>[src/owl_md860_interface.c:1435](../src/owl_md860_interface.c#L1435) | [include/owl_md860_interface.h:541](../include/owl_md860_interface.h#L541) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_tail_max()` :2324 | C BODY FOUND | `OwlMD860Controller_read_thermal_tail_max`<br>[src/owl_md860_interface.c:1436](../src/owl_md860_interface.c#L1436) | [include/owl_md860_interface.h:542](../include/owl_md860_interface.h#L542) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_tail_max()` :2341 | C BODY FOUND | `OwlMD860Controller_write_thermal_tail_max`<br>[src/owl_md860_interface.c:1437](../src/owl_md860_interface.c#L1437) | [include/owl_md860_interface.h:543](../include/owl_md860_interface.h#L543) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_gain()` :2348 | C BODY FOUND | `OwlMD860Controller_read_thermal_gain`<br>[src/owl_md860_interface.c:1438](../src/owl_md860_interface.c#L1438) | [include/owl_md860_interface.h:544](../include/owl_md860_interface.h#L544) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_gain()` :2365 | C BODY FOUND | `OwlMD860Controller_write_thermal_gain`<br>[src/owl_md860_interface.c:1439](../src/owl_md860_interface.c#L1439) | [include/owl_md860_interface.h:545](../include/owl_md860_interface.h#L545) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_itt_mean()` :2373 | C BODY FOUND | `OwlMD860Controller_read_thermal_itt_mean`<br>[src/owl_md860_interface.c:1440](../src/owl_md860_interface.c#L1440) | [include/owl_md860_interface.h:546](../include/owl_md860_interface.h#L546) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_itt_mean()` :2390 | C BODY FOUND | `OwlMD860Controller_write_thermal_itt_mean`<br>[src/owl_md860_interface.c:1441](../src/owl_md860_interface.c#L1441) | [include/owl_md860_interface.h:547](../include/owl_md860_interface.h#L547) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_unsharpmask()` :2399 | C BODY FOUND | `OwlMD860Controller_read_thermal_unsharpmask`<br>[src/owl_md860_interface.c:1442](../src/owl_md860_interface.c#L1442) | [include/owl_md860_interface.h:548](../include/owl_md860_interface.h#L548) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_unsharp_mask()` :2416 | C BODY FOUND | `OwlMD860Controller_write_thermal_unsharp_mask`<br>[src/owl_md860_interface.c:1443](../src/owl_md860_interface.c#L1443) | [include/owl_md860_interface.h:549](../include/owl_md860_interface.h#L549) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_unsharpmask_weight()` :2425 | C BODY FOUND | `OwlMD860Controller_read_thermal_unsharpmask_weight`<br>[src/owl_md860_interface.c:1444](../src/owl_md860_interface.c#L1444) | [include/owl_md860_interface.h:550](../include/owl_md860_interface.h#L550) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_unsharp_mask_weight()` :2442 | C BODY FOUND | `OwlMD860Controller_write_thermal_unsharp_mask_weight`<br>[src/owl_md860_interface.c:1445](../src/owl_md860_interface.c#L1445) | [include/owl_md860_interface.h:551](../include/owl_md860_interface.h#L551) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_manual_brightness()` :2450 | C BODY FOUND | `OwlMD860Controller_read_thermal_manual_brightness`<br>[src/owl_md860_interface.c:1446](../src/owl_md860_interface.c#L1446) | [include/owl_md860_interface.h:552](../include/owl_md860_interface.h#L552) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_manual_brightness()` :2467 | C BODY FOUND | `OwlMD860Controller_write_thermal_manual_brightness`<br>[src/owl_md860_interface.c:1447](../src/owl_md860_interface.c#L1447) | [include/owl_md860_interface.h:553](../include/owl_md860_interface.h#L553) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_brightness_bias()` :2476 | C BODY FOUND | `OwlMD860Controller_read_thermal_brightness_bias`<br>[src/owl_md860_interface.c:1448](../src/owl_md860_interface.c#L1448) | [include/owl_md860_interface.h:554](../include/owl_md860_interface.h#L554) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_brightness_bias()` :2493 | C BODY FOUND | `OwlMD860Controller_write_thermal_brightness_bias`<br>[src/owl_md860_interface.c:1449](../src/owl_md860_interface.c#L1449) | [include/owl_md860_interface.h:555](../include/owl_md860_interface.h#L555) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_agcfiltermode()` :2502 | C BODY FOUND | `OwlMD860Controller_read_thermal_agcfiltermode`<br>[src/owl_md860_interface.c:1450](../src/owl_md860_interface.c#L1450) | [include/owl_md860_interface.h:556](../include/owl_md860_interface.h#L556) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_agc_filter_mode()` :2519 | C BODY FOUND | `OwlMD860Controller_write_thermal_agc_filter_mode`<br>[src/owl_md860_interface.c:1451](../src/owl_md860_interface.c#L1451) | [include/owl_md860_interface.h:557](../include/owl_md860_interface.h#L557) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_agcfiltervalue()` :2528 | C BODY FOUND | `OwlMD860Controller_read_thermal_agcfiltervalue`<br>[src/owl_md860_interface.c:1452](../src/owl_md860_interface.c#L1452) | [include/owl_md860_interface.h:558](../include/owl_md860_interface.h#L558) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_agc_filter_value()` :2545 | C BODY FOUND | `OwlMD860Controller_write_thermal_agc_filter_value`<br>[src/owl_md860_interface.c:1453](../src/owl_md860_interface.c#L1453) | [include/owl_md860_interface.h:559](../include/owl_md860_interface.h#L559) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_normal_mode_th()` :2553 | C BODY FOUND | `OwlMD860Controller_read_thermal_normal_mode_th`<br>[src/owl_md860_interface.c:1454](../src/owl_md860_interface.c#L1454) | [include/owl_md860_interface.h:560](../include/owl_md860_interface.h#L560) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_normal_mode_th()` :2570 | C BODY FOUND | `OwlMD860Controller_write_thermal_normal_mode_th`<br>[src/owl_md860_interface.c:1455](../src/owl_md860_interface.c#L1455) | [include/owl_md860_interface.h:561](../include/owl_md860_interface.h#L561) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_digital_zoom()` :2578 | C BODY FOUND | `OwlMD860Controller_read_thermal_digital_zoom`<br>[src/owl_md860_interface.c:1456](../src/owl_md860_interface.c#L1456) | [include/owl_md860_interface.h:562](../include/owl_md860_interface.h#L562) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_digital_zoom()` :2595 | C BODY FOUND | `OwlMD860Controller_write_thermal_digital_zoom`<br>[src/owl_md860_interface.c:1457](../src/owl_md860_interface.c#L1457) | [include/owl_md860_interface.h:563](../include/owl_md860_interface.h#L563) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_roi_enhancemode()` :2603 | C BODY FOUND | `OwlMD860Controller_read_thermal_roi_enhancemode`<br>[src/owl_md860_interface.c:1458](../src/owl_md860_interface.c#L1458) | [include/owl_md860_interface.h:564](../include/owl_md860_interface.h#L564) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_roi_enhance_mode()` :2620 | C BODY FOUND | `OwlMD860Controller_write_thermal_roi_enhance_mode`<br>[src/owl_md860_interface.c:1459](../src/owl_md860_interface.c#L1459) | [include/owl_md860_interface.h:565](../include/owl_md860_interface.h#L565) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_sleepmodeen()` :2632 | C BODY FOUND | `OwlMD860Controller_read_thermal_sleepmodeen`<br>[src/owl_md860_interface.c:1460](../src/owl_md860_interface.c#L1460) | [include/owl_md860_interface.h:566](../include/owl_md860_interface.h#L566) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_sleep_mode_en()` :2649 | C BODY FOUND | `OwlMD860Controller_write_thermal_sleep_mode_en`<br>[src/owl_md860_interface.c:1461](../src/owl_md860_interface.c#L1461) | [include/owl_md860_interface.h:567](../include/owl_md860_interface.h#L567) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_systemp()` :2658 | C BODY FOUND | `OwlMD860Controller_read_thermal_systemp`<br>[src/owl_md860_interface.c:1462](../src/owl_md860_interface.c#L1462) | [include/owl_md860_interface.h:568](../include/owl_md860_interface.h#L568) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_fpatemp()` :2675 | C BODY FOUND | `OwlMD860Controller_read_thermal_fpatemp`<br>[src/owl_md860_interface.c:1463](../src/owl_md860_interface.c#L1463) | [include/owl_md860_interface.h:569](../include/owl_md860_interface.h#L569) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_hdsdien()` :2692 | C BODY FOUND | `OwlMD860Controller_read_thermal_hdsdien`<br>[src/owl_md860_interface.c:1464](../src/owl_md860_interface.c#L1464) | [include/owl_md860_interface.h:570](../include/owl_md860_interface.h#L570) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_hdsdi_en()` :2709 | C BODY FOUND | `OwlMD860Controller_write_thermal_hdsdi_en`<br>[src/owl_md860_interface.c:1465](../src/owl_md860_interface.c#L1465) | [include/owl_md860_interface.h:571](../include/owl_md860_interface.h#L571) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_digitalzoom_cont()` :2718 | C BODY FOUND | `OwlMD860Controller_read_thermal_digitalzoom_cont`<br>[src/owl_md860_interface.c:1466](../src/owl_md860_interface.c#L1466) | [include/owl_md860_interface.h:572](../include/owl_md860_interface.h#L572) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_digital_zoom_cont()` :2735 | C BODY FOUND | `OwlMD860Controller_write_thermal_digital_zoom_cont`<br>[src/owl_md860_interface.c:1467](../src/owl_md860_interface.c#L1467) | [include/owl_md860_interface.h:573](../include/owl_md860_interface.h#L573) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_columnfactor()` :2744 | C BODY FOUND | `OwlMD860Controller_read_thermal_columnfactor`<br>[src/owl_md860_interface.c:1468](../src/owl_md860_interface.c#L1468) | [include/owl_md860_interface.h:574](../include/owl_md860_interface.h#L574) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_column_factor()` :2761 | C BODY FOUND | `OwlMD860Controller_write_thermal_column_factor`<br>[src/owl_md860_interface.c:1469](../src/owl_md860_interface.c#L1469) | [include/owl_md860_interface.h:575](../include/owl_md860_interface.h#L575) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_rowfactor()` :2769 | C BODY FOUND | `OwlMD860Controller_read_thermal_rowfactor`<br>[src/owl_md860_interface.c:1470](../src/owl_md860_interface.c#L1470) | [include/owl_md860_interface.h:576](../include/owl_md860_interface.h#L576) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_row_factor()` :2786 | C BODY FOUND | `OwlMD860Controller_write_thermal_row_factor`<br>[src/owl_md860_interface.c:1471](../src/owl_md860_interface.c#L1471) | [include/owl_md860_interface.h:577](../include/owl_md860_interface.h#L577) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_strengthen_global()` :2794 | C BODY FOUND | `OwlMD860Controller_read_thermal_strengthen_global`<br>[src/owl_md860_interface.c:1472](../src/owl_md860_interface.c#L1472) | [include/owl_md860_interface.h:578](../include/owl_md860_interface.h#L578) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_strengthen_global()` :2811 | C BODY FOUND | `OwlMD860Controller_write_thermal_strengthen_global`<br>[src/owl_md860_interface.c:1473](../src/owl_md860_interface.c#L1473) | [include/owl_md860_interface.h:579](../include/owl_md860_interface.h#L579) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_strengthen_en()` :2820 | C BODY FOUND | `OwlMD860Controller_read_thermal_strengthen_en`<br>[src/owl_md860_interface.c:1474](../src/owl_md860_interface.c#L1474) | [include/owl_md860_interface.h:580](../include/owl_md860_interface.h#L580) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_strengthen_en()` :2837 | C BODY FOUND | `OwlMD860Controller_write_thermal_strengthen_en`<br>[src/owl_md860_interface.c:1475](../src/owl_md860_interface.c#L1475) | [include/owl_md860_interface.h:581](../include/owl_md860_interface.h#L581) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_strengthen_factor()` :2847 | C BODY FOUND | `OwlMD860Controller_read_thermal_strengthen_factor`<br>[src/owl_md860_interface.c:1476](../src/owl_md860_interface.c#L1476) | [include/owl_md860_interface.h:582](../include/owl_md860_interface.h#L582) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_strengthen_factor()` :2864 | C BODY FOUND | `OwlMD860Controller_write_thermal_strengthen_factor`<br>[src/owl_md860_interface.c:1477](../src/owl_md860_interface.c#L1477) | [include/owl_md860_interface.h:583](../include/owl_md860_interface.h#L583) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_shutter_en()` :2872 | C BODY FOUND | `OwlMD860Controller_read_thermal_shutter_en`<br>[src/owl_md860_interface.c:1478](../src/owl_md860_interface.c#L1478) | [include/owl_md860_interface.h:584](../include/owl_md860_interface.h#L584) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_shutter_en()` :2889 | C BODY FOUND | `OwlMD860Controller_write_thermal_shutter_en`<br>[src/owl_md860_interface.c:1479](../src/owl_md860_interface.c#L1479) | [include/owl_md860_interface.h:585](../include/owl_md860_interface.h#L585) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_shutter_type()` :2898 | C BODY FOUND | `OwlMD860Controller_read_thermal_shutter_type`<br>[src/owl_md860_interface.c:1480](../src/owl_md860_interface.c#L1480) | [include/owl_md860_interface.h:586](../include/owl_md860_interface.h#L586) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_shutter_type()` :2915 | C BODY FOUND | `OwlMD860Controller_write_thermal_shutter_type`<br>[src/owl_md860_interface.c:1481](../src/owl_md860_interface.c#L1481) | [include/owl_md860_interface.h:587](../include/owl_md860_interface.h#L587) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_shutter_operation()` :2923 | C BODY FOUND | `OwlMD860Controller_read_thermal_shutter_operation`<br>[src/owl_md860_interface.c:1482](../src/owl_md860_interface.c#L1482) | [include/owl_md860_interface.h:588](../include/owl_md860_interface.h#L588) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_shutter_operation()` :2940 | C BODY FOUND | `OwlMD860Controller_write_thermal_shutter_operation`<br>[src/owl_md860_interface.c:1483](../src/owl_md860_interface.c#L1483) | [include/owl_md860_interface.h:589](../include/owl_md860_interface.h#L589) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_thermal_tnr_filter()` :2948 | C BODY FOUND | `OwlMD860Controller_read_thermal_tnr_filter`<br>[src/owl_md860_interface.c:1484](../src/owl_md860_interface.c#L1484) | [include/owl_md860_interface.h:590](../include/owl_md860_interface.h#L590) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_thermal_tnr_filter()` :2965 | C BODY FOUND | `OwlMD860Controller_write_thermal_tnr_filter`<br>[src/owl_md860_interface.c:1485](../src/owl_md860_interface.c#L1485) | [include/owl_md860_interface.h:591](../include/owl_md860_interface.h#L591) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_restart()` :2978 | C BODY FOUND | `OwlMD860Controller_write_restart`<br>[src/owl_md860_interface.c:1486](../src/owl_md860_interface.c#L1486) | [include/owl_md860_interface.h:592](../include/owl_md860_interface.h#L592) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_bist()` :2989 | C BODY FOUND | `OwlMD860Controller_read_bist`<br>[src/owl_md860_interface.c:1487](../src/owl_md860_interface.c#L1487) | [include/owl_md860_interface.h:593](../include/owl_md860_interface.h#L593) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_pwr_ctrls_day()` :3001 | C BODY FOUND | `OwlMD860Controller_read_pwr_ctrls_day`<br>[src/owl_md860_interface.c:1488](../src/owl_md860_interface.c#L1488) | [include/owl_md860_interface.h:594](../include/owl_md860_interface.h#L594) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_pwr_ctrls_day()` :3014 | C BODY FOUND | `OwlMD860Controller_write_pwr_ctrls_day`<br>[src/owl_md860_interface.c:1489](../src/owl_md860_interface.c#L1489) | [include/owl_md860_interface.h:595](../include/owl_md860_interface.h#L595) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_pwr_ctrls_thermal()` :3024 | SHADOWED PYTHON DEFINITION | `OwlMD860Controller_read_pwr_ctrls_thermal`<br>[src/owl_md860_interface.c:1490](../src/owl_md860_interface.c#L1490) | [include/owl_md860_interface.h:596](../include/owl_md860_interface.h#L596) | Later definition overrides this Python occurrence. |
| `OwlMD860Controller.read_pwr_ctrls_thermal()` :3037 | C BODY FOUND | `OwlMD860Controller_read_pwr_ctrls_thermal`<br>[src/owl_md860_interface.c:1490](../src/owl_md860_interface.c#L1490) | [include/owl_md860_interface.h:596](../include/owl_md860_interface.h#L596) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.read_pwr_ctrls_lrf()` :3049 | C BODY FOUND | `OwlMD860Controller_read_pwr_ctrls_lrf`<br>[src/owl_md860_interface.c:1491](../src/owl_md860_interface.c#L1491) | [include/owl_md860_interface.h:597](../include/owl_md860_interface.h#L597) | Matching/renamed source body found; no equivalence test executed. |
| `OwlMD860Controller.write_pwr_ctrls_lrf()` :3061 | C BODY FOUND | `OwlMD860Controller_write_pwr_ctrls_lrf`<br>[src/owl_md860_interface.c:1492](../src/owl_md860_interface.c#L1492) | [include/owl_md860_interface.h:598](../include/owl_md860_interface.h#L598) | Matching/renamed source body found; no equivalence test executed. |

### modules/panel_io.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `PanelIoController.__init__()` :32 | C BODY FOUND | `PanelIoController_init`<br>[src/panel_io.c:1255](../src/panel_io.c#L1255) | [include/panel_io.h:206](../include/panel_io.h#L206) | Matching/renamed source body found; no equivalence test executed. |
| `PanelIoController.start()` :54 | C BODY FOUND | `PanelIoController_start`<br>[src/panel_io.c:1317](../src/panel_io.c#L1317) | [include/panel_io.h:218](../include/panel_io.h#L218) | Matching/renamed source body found; no equivalence test executed. |
| `PanelIoController.stop()` :62 | C BODY FOUND | `PanelIoController_stop`<br>[src/panel_io.c:1379](../src/panel_io.c#L1379) | [include/panel_io.h:223](../include/panel_io.h#L223) | Matching/renamed source body found; no equivalence test executed. |
| `PanelIoController.snapshot()` :76 | C BODY FOUND | `PanelIoController_snapshot`<br>[src/panel_io.c:1441](../src/panel_io.c#L1441) | [include/panel_io.h:233](../include/panel_io.h#L233) | Matching/renamed source body found; no equivalence test executed. |
| `PanelIoController.pulse_led()` :87 | C BODY FOUND | `PanelIoController_pulse_led`<br>[src/panel_io.c:1744](../src/panel_io.c#L1744) | [include/panel_io.h:262](../include/panel_io.h#L262) | Matching/renamed source body found; no equivalence test executed. |
| `PanelIoController.set_led()` :95 | C BODY FOUND | `PanelIoController_set_led`<br>[src/panel_io.c:1682](../src/panel_io.c#L1682) | [include/panel_io.h:256](../include/panel_io.h#L256) | Matching/renamed source body found; no equivalence test executed. |
| `PanelIoController._delayed_led_off()` :119 | C BODY FOUND | `panel_delayed_led_off`<br>[src/panel_io.c:1728](../src/panel_io.c#L1728) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `PanelIoController._setup_sockets()` :123 | C BODY FOUND | `panel_setup_sockets`<br>[src/panel_io.c:1068](../src/panel_io.c#L1068) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `PanelIoController._rx_loop()` :149 | C BODY FOUND | `panel_rx_thread`<br>[src/panel_io.c:1211](../src/panel_io.c#L1211) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `PanelIoController._connection_state_locked()` :195 | C BODY FOUND | `panel_connected_locked`<br>[src/panel_io.c:1813](../src/panel_io.c#L1813) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |

### modules/radar_tracker.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `RadarTrackerModule.__init__()` :21 | C BODY FOUND | `RadarTrackerModule_init`<br>[src/radar_tracker.c:2101](../src/radar_tracker.c#L2101) | [include/radar_tracker.h:249](../include/radar_tracker.h#L249) | Matching/renamed source body found; no equivalence test executed. |
| `RadarTrackerModule.start()` :44 | C BODY FOUND | `RadarTrackerModule_start`<br>[src/radar_tracker.c:2200](../src/radar_tracker.c#L2200) | [include/radar_tracker.h:265](../include/radar_tracker.h#L265) | Matching/renamed source body found; no equivalence test executed. |
| `RadarTrackerModule.stop()` :52 | C BODY FOUND | `RadarTrackerModule_stop`<br>[src/radar_tracker.c:2221](../src/radar_tracker.c#L2221) | [include/radar_tracker.h:270](../include/radar_tracker.h#L270) | Matching/renamed source body found; no equivalence test executed. |
| `RadarTrackerModule.get_snapshot()` :56 | C BODY FOUND | `RadarTrackerModule_get_snapshot`<br>[src/radar_tracker.c:2481](../src/radar_tracker.c#L2481) | [include/radar_tracker.h:306](../include/radar_tracker.h#L306) | Matching/renamed source body found; no equivalence test executed. |
| `RadarTrackerModule._poll_loop()` :68 | C BODY FOUND | `radar_poll_thread`<br>[src/radar_tracker.c:2023](../src/radar_tracker.c#L2023) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `RadarTrackerModule.ingest_payload()` :85 | C BODY FOUND | `RadarTrackerModule_ingest_payload`<br>[src/radar_tracker.c:2311](../src/radar_tracker.c#L2311) | [include/radar_tracker.h:298](../include/radar_tracker.h#L298) | Matching/renamed source body found; no equivalence test executed. |
| `RadarTrackerModule._ingest_track_locked()` :96 | C BODY FOUND | `radar_ingest_track_locked`<br>[src/radar_tracker.c:983](../src/radar_tracker.c#L983) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |

### modules/star_field.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `set_config()` :54 | C BODY FOUND | `StarField_set_config`<br>[src/star_field.c:389](../src/star_field.c#L389) | [include/star_field.h:181](../include/star_field.h#L181) | Matching/renamed source body found; no equivalence test executed. |
| `set_astropy_config()` :60 | PARTIAL / REPLACED | `StarField_set_astropy_config`<br>[src/star_field.c:430](../src/star_field.c#L430) | [include/star_field.h:191](../include/star_field.h#L191) | Independent C astronomy code accepts settings; it does not reproduce the Astropy runtime. |
| `_wrap180()` :166 | C BODY FOUND | `sf_wrap180`<br>[src/star_field.c:129](../src/star_field.c#L129) | — | Matching/renamed source body found; no equivalence test executed. |
| `_now_time()` :170 | C BODY FOUND | `sf_unix_time`<br>[src/star_field.c:145](../src/star_field.c#L145) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_location()` :174 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `_boresight_az_alt()` :178 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `_azalt_to_enu()` :186 | C BODY FOUND | `sf_azalt_vector`<br>[src/star_field.c:509](../src/star_field.c#L509) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_camera_basis_from_boresight()` :194 | C BODY FOUND | `sf_camera_basis`<br>[src/star_field.c:550](../src/star_field.c#L550) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_project_intrinsics()` :214 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `_project_dir_to_px()` :236 | C BODY FOUND | `sf_project_target`<br>[src/star_field.c:607](../src/star_field.c#L607) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_heading_from_gps()` :257 | C BODY FOUND | `sf_heading`<br>[src/star_field.c:502](../src/star_field.c#L502) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_build_altaz_frame()` :265 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `_refresh_if_needed()` :278 | C BODY FOUND | `sf_refresh_sky`<br>[src/star_field.c:437](../src/star_field.c#L437) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_camera_solution()` :339 | C BODY FOUND | `sf_camera_solution`<br>[src/star_field.c:584](../src/star_field.c#L584) | — | Matching/renamed source body found; no equivalence test executed. |
| `_project_target()` :358 | C BODY FOUND | `sf_project_target`<br>[src/star_field.c:607](../src/star_field.c#L607) | — | Matching/renamed source body found; no equivalence test executed. |
| `_draw_label()` :377 | C BODY FOUND | `sf_draw_text`<br>[src/star_field.c:813](../src/star_field.c#L813) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_star_radius_for_mag()` :390 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `_sky_from_gps()` :398 | C BODY FOUND | `sf_prepare_sky`<br>[src/star_field.c:493](../src/star_field.c#L493) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `overlay_sky()` :408 | C BODY FOUND | `StarField_overlay_sky`<br>[src/star_field.c:872](../src/star_field.c#L872) | [include/star_field.h:197](../include/star_field.h#L197) | Matching/renamed source body found; no equivalence test executed. |
| `overlay_moon()` :490 | C BODY FOUND | `StarField_overlay_moon`<br>[src/star_field.c:975](../src/star_field.c#L975) | [include/star_field.h:208](../include/star_field.h#L208) | Matching/renamed source body found; no equivalence test executed. |
| `get_moon_targets()` :532 | C BODY FOUND | `StarField_get_moon_targets`<br>[src/star_field.c:1029](../src/star_field.c#L1029) | [include/star_field.h:219](../include/star_field.h#L219) | Matching/renamed source body found; no equivalence test executed. |
| `get_moon_error()` :554 | C BODY FOUND | `StarField_get_moon_error`<br>[src/star_field.c:1050](../src/star_field.c#L1050) | [include/star_field.h:224](../include/star_field.h#L224) | Matching/renamed source body found; no equivalence test executed. |

### modules/target_speed_estimator.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `select_lrf_sample_timestamp_us()` :23 | C BODY FOUND | `select_lrf_sample_timestamp_us`<br>[src/target_speed_estimator.c:12](../src/target_speed_estimator.c#L12) | [include/target_speed_estimator.h:71](../include/target_speed_estimator.h#L71) | Matching/renamed source body found; no equivalence test executed. |
| `select_target_elevation_deg()` :46 | C BODY FOUND | `select_target_elevation_deg`<br>[src/target_speed_estimator.c:43](../src/target_speed_estimator.c#L43) | [include/target_speed_estimator.h:77](../include/target_speed_estimator.h#L77) | Matching/renamed source body found; no equivalence test executed. |
| `RangeRateEstimator.__init__()` :70 | C BODY FOUND | `RangeRateEstimator_init`<br>[src/target_speed_estimator.c:65](../src/target_speed_estimator.c#L65) | [include/target_speed_estimator.h:85](../include/target_speed_estimator.h#L85) | Matching/renamed source body found; no equivalence test executed. |
| `RangeRateEstimator.reset()` :75 | C BODY FOUND | `RangeRateEstimator_reset`<br>[src/target_speed_estimator.c:85](../src/target_speed_estimator.c#L85) | [include/target_speed_estimator.h:97](../include/target_speed_estimator.h#L97) | Matching/renamed source body found; no equivalence test executed. |
| `RangeRateEstimator._trim()` :78 | C BODY FOUND | `range_rate_trim`<br>[src/target_speed_estimator.c:102](../src/target_speed_estimator.c#L102) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `RangeRateEstimator.update()` :83 | C BODY FOUND | `RangeRateEstimator_update`<br>[src/target_speed_estimator.c:154](../src/target_speed_estimator.c#L154) | [include/target_speed_estimator.h:107](../include/target_speed_estimator.h#L107) | Matching/renamed source body found; no equivalence test executed. |
| `RangeRateEstimator._slope_mps()` :98 | C BODY FOUND | `range_rate_slope`<br>[src/target_speed_estimator.c:120](../src/target_speed_estimator.c#L120) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TargetSpeedEstimator.__init__()` :123 | C BODY FOUND | `TargetSpeedEstimator_init`<br>[src/target_speed_estimator.c:203](../src/target_speed_estimator.c#L203) | [include/target_speed_estimator.h:116](../include/target_speed_estimator.h#L116) | Matching/renamed source body found; no equivalence test executed. |
| `TargetSpeedEstimator.reset()` :129 | C BODY FOUND | `TargetSpeedEstimator_reset`<br>[src/target_speed_estimator.c:219](../src/target_speed_estimator.c#L219) | [include/target_speed_estimator.h:128](../include/target_speed_estimator.h#L128) | Matching/renamed source body found; no equivalence test executed. |
| `TargetSpeedEstimator.update()` :132 | C BODY FOUND | `TargetSpeedEstimator_update`<br>[src/target_speed_estimator.c:231](../src/target_speed_estimator.c#L231) | [include/target_speed_estimator.h:138](../include/target_speed_estimator.h#L138) | Matching/renamed source body found; no equivalence test executed. |

### modules/target_velocity_estimator.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `TargetVelocityEstimator.__init__()` :16 | C BODY FOUND | `target_velocity_estimator_init`<br>[src/target_velocity_estimator.c:164](../src/target_velocity_estimator.c#L164) | [include/target_velocity_estimator.h:50](../include/target_velocity_estimator.h#L50) | Matching/renamed source body found; no equivalence test executed. |
| `TargetVelocityEstimator.reset()` :28 | C BODY FOUND | `target_velocity_estimator_reset`<br>[src/target_velocity_estimator.c:190](../src/target_velocity_estimator.c#L190) | [include/target_velocity_estimator.h:64](../include/target_velocity_estimator.h#L64) | Matching/renamed source body found; no equivalence test executed. |
| `TargetVelocityEstimator._unwrap_pan_deg()` :33 | C BODY FOUND | `unwrap_pan_deg`<br>[src/target_velocity_estimator.c:92](../src/target_velocity_estimator.c#L92) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TargetVelocityEstimator._trim()` :46 | C BODY FOUND | `trim_samples`<br>[src/target_velocity_estimator.c:67](../src/target_velocity_estimator.c#L67) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TargetVelocityEstimator._slope_deg_per_sec()` :52 | C BODY FOUND | `slope_deg_per_sec`<br>[src/target_velocity_estimator.c:119](../src/target_velocity_estimator.c#L119) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TargetVelocityEstimator.update()` :67 | C BODY FOUND | `target_velocity_estimator_update`<br>[src/target_velocity_estimator.c:216](../src/target_velocity_estimator.c#L216) | [include/target_velocity_estimator.h:76](../include/target_velocity_estimator.h#L76) | Matching/renamed source body found; no equivalence test executed. |

### modules/telemetry_structs.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `TelemetryData.as_dict()` :55 | C BODY FOUND | `telemetry_data_as_json`<br>[src/telemetry_structs.c:773](../src/telemetry_structs.c#L773) | [include/telemetry_structs.h:70](../include/telemetry_structs.h#L70) | Renamed/combined source counterpart; full behavioral equivalence is not established. |

### modules/tracker_angle_viewer_model.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `AngleHistoryBuffer.__init__()` :15 | C BODY FOUND | `angle_history_buffer_init`<br>[src/tracker_angle_viewer_model.c:16](../src/tracker_angle_viewer_model.c#L16) | [include/tracker_angle_viewer_model.h:39](../include/tracker_angle_viewer_model.h#L39) | Matching/renamed source body found; no equivalence test executed. |
| `AngleHistoryBuffer.append()` :19 | C BODY FOUND | `angle_history_buffer_append`<br>[src/tracker_angle_viewer_model.c:89](../src/tracker_angle_viewer_model.c#L89) | [include/tracker_angle_viewer_model.h:55](../include/tracker_angle_viewer_model.h#L55) | Matching/renamed source body found; no equivalence test executed. |
| `AngleHistoryBuffer.trim()` :24 | C BODY FOUND | `angle_history_buffer_trim`<br>[src/tracker_angle_viewer_model.c:34](../src/tracker_angle_viewer_model.c#L34) | [include/tracker_angle_viewer_model.h:50](../include/tracker_angle_viewer_model.h#L50) | Matching/renamed source body found; no equivalence test executed. |
| `AngleHistoryBuffer.latest()` :29 | C BODY FOUND | `angle_history_buffer_latest`<br>[src/tracker_angle_viewer_model.c:103](../src/tracker_angle_viewer_model.c#L103) | [include/tracker_angle_viewer_model.h:62](../include/tracker_angle_viewer_model.h#L62) | Matching/renamed source body found; no equivalence test executed. |
| `AngleHistoryBuffer.samples()` :32 | C BODY FOUND | `angle_history_buffer_copy_samples`<br>[src/tracker_angle_viewer_model.c:117](../src/tracker_angle_viewer_model.c#L117) | [include/tracker_angle_viewer_model.h:73](../include/tracker_angle_viewer_model.h#L73) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `AngleHistoryBuffer.clear()` :35 | C BODY FOUND | `angle_history_buffer_clear`<br>[src/tracker_angle_viewer_model.c:134](../src/tracker_angle_viewer_model.c#L134) | [include/tracker_angle_viewer_model.h:81](../include/tracker_angle_viewer_model.h#L81) | Matching/renamed source body found; no equivalence test executed. |
| `AngleHistoryBuffer.__len__()` :38 | C BODY FOUND | `angle_history_buffer_length`<br>[src/tracker_angle_viewer_model.c:112](../src/tracker_angle_viewer_model.c#L112) | [include/tracker_angle_viewer_model.h:68](../include/tracker_angle_viewer_model.h#L68) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TrackerAngleStore.__init__()` :43 | C BODY FOUND | `tracker_angle_store_init`<br>[src/tracker_angle_viewer_model.c:150](../src/tracker_angle_viewer_model.c#L150) | [include/tracker_angle_viewer_model.h:91](../include/tracker_angle_viewer_model.h#L91) | Matching/renamed source body found; no equivalence test executed. |
| `TrackerAngleStore.append_tracker()` :50 | C BODY FOUND | `tracker_angle_store_append_tracker`<br>[src/tracker_angle_viewer_model.c:172](../src/tracker_angle_viewer_model.c#L172) | [include/tracker_angle_viewer_model.h:102](../include/tracker_angle_viewer_model.h#L102) | Matching/renamed source body found; no equivalence test executed. |
| `TrackerAngleStore.append_drive()` :54 | C BODY FOUND | `tracker_angle_store_append_drive`<br>[src/tracker_angle_viewer_model.c:187](../src/tracker_angle_viewer_model.c#L187) | [include/tracker_angle_viewer_model.h:110](../include/tracker_angle_viewer_model.h#L110) | Matching/renamed source body found; no equivalence test executed. |
| `TrackerAngleStore.trim()` :58 | C BODY FOUND | `tracker_angle_store_trim`<br>[src/tracker_angle_viewer_model.c:202](../src/tracker_angle_viewer_model.c#L202) | [include/tracker_angle_viewer_model.h:118](../include/tracker_angle_viewer_model.h#L118) | Matching/renamed source body found; no equivalence test executed. |
| `TrackerAngleStore.iter_series()` :62 | C BODY FOUND | `tracker_angle_store_series`<br>[src/tracker_angle_viewer_model.c:213](../src/tracker_angle_viewer_model.c#L213) | [include/tracker_angle_viewer_model.h:123](../include/tracker_angle_viewer_model.h#L123) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TrackerAngleStore.clear()` :70 | C BODY FOUND | `tracker_angle_store_clear`<br>[src/tracker_angle_viewer_model.c:234](../src/tracker_angle_viewer_model.c#L234) | [include/tracker_angle_viewer_model.h:129](../include/tracker_angle_viewer_model.h#L129) | Matching/renamed source body found; no equivalence test executed. |

### modules/tracker_control.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_track_cam_id_to_camera_key()` :15 | C BODY FOUND | `tracker_camera_key_for_id`<br>[src/tracker_control.c:70](../src/tracker_control.c#L70) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_get_reticle_center_for_camera()` :25 | C BODY FOUND | `tracker_reticle_for_camera`<br>[src/tracker_control.c:111](../src/tracker_control.c#L111) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_get_active_camera_fov_deg()` :35 | C BODY FOUND | `main_get_active_camera_fov_deg`<br>[src/main_runtime.c:275](../src/main_runtime.c#L275) | [include/main.h:439](../include/main.h#L439) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_snap_nearby_dimension()` :45 | C BODY FOUND | `tracker_snap_dimension`<br>[src/tracker_control.c:141](../src/tracker_control.c#L141) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_get_remote_resolution_from_reticle()` :53 | C BODY FOUND | `tracker_resolution_from_reticle`<br>[src/tracker_control.c:162](../src/tracker_control.c#L162) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_horizontal_fov_to_axes()` :59 | C BODY FOUND | `tracker_fov_axes`<br>[src/tracker_control.c:181](../src/tracker_control.c#L181) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TrackerMeasurementMailbox.__init__()` :111 | C BODY FOUND | `tracker_measurement_mailbox_init`<br>[src/tracker_control.c:307](../src/tracker_control.c#L307) | [include/tracker_control.h:199](../include/tracker_control.h#L199) | Matching/renamed source body found; no equivalence test executed. |
| `TrackerMeasurementMailbox.submit()` :117 | C BODY FOUND | `tracker_measurement_mailbox_submit`<br>[src/tracker_control.c:326](../src/tracker_control.c#L326) | [include/tracker_control.h:209](../include/tracker_control.h#L209) | Matching/renamed source body found; no equivalence test executed. |
| `TrackerMeasurementMailbox.take_pending()` :123 | C BODY FOUND | `tracker_measurement_mailbox_take_pending`<br>[src/tracker_control.c:348](../src/tracker_control.c#L348) | [include/tracker_control.h:217](../include/tracker_control.h#L217) | Matching/renamed source body found; no equivalence test executed. |
| `TrackerMeasurementMailbox.mark_published()` :129 | C BODY FOUND | `tracker_measurement_mailbox_mark_published`<br>[src/tracker_control.c:374](../src/tracker_control.c#L374) | [include/tracker_control.h:226](../include/tracker_control.h#L226) | Matching/renamed source body found; no equivalence test executed. |
| `TrackerControlProcessor.__init__()` :136 | C BODY FOUND | `tracker_control_processor_init`<br>[src/tracker_control.c:387](../src/tracker_control.c#L387) | [include/tracker_control.h:233](../include/tracker_control.h#L233) | Matching/renamed source body found; no equivalence test executed. |
| `TrackerControlProcessor.process_snapshot()` :147 | C BODY FOUND | `tracker_control_processor_process_snapshot`<br>[src/tracker_control.c:544](../src/tracker_control.c#L544) | [include/tracker_control.h:247](../include/tracker_control.h#L247) | Matching/renamed source body found; no equivalence test executed. |
| `TrackerControlProcessor._build_measurement()` :183 | C BODY FOUND | `tracker_build_measurement`<br>[src/tracker_control.c:416](../src/tracker_control.c#L416) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `measurement_to_payload()` :312 | C BODY FOUND | `tracker_measurement_to_payload_json`<br>[src/tracker_control.c:717](../src/tracker_control.c#L717) | [include/tracker_control.h:256](../include/tracker_control.h#L256)<br>[include/tracker_telemetry_publisher.h:183](../include/tracker_telemetry_publisher.h#L183) | Renamed/combined source counterpart; full behavioral equivalence is not established. |

### modules/tracker_measurement.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_clamp()` :78 | C BODY FOUND | `tracker_clamp`<br>[src/tracker_measurement.c:27](../src/tracker_measurement.c#L27) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_normalize_jitter_reduction_mode()` :82 | C BODY FOUND | `tracker_normalize_mode`<br>[src/tracker_measurement.c:189](../src/tracker_measurement.c#L189) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_shape_axis_pixels()` :93 | C BODY FOUND | `tracker_shape_axis_pixels`<br>[src/tracker_measurement.c:235](../src/tracker_measurement.c#L235) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_pixels_to_angle_deg()` :106 | C BODY FOUND | `tracker_pixels_to_angle`<br>[src/tracker_control.c:202](../src/tracker_control.c#L202)<br>[src/tracker_measurement.c:266](../src/tracker_measurement.c#L266) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_alpha_for_cutoff()` :113 | C BODY FOUND | `tracker_alpha_for_cutoff`<br>[src/tracker_measurement.c:278](../src/tracker_measurement.c#L278) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_apply_one_euro_filter()` :120 | C BODY FOUND | `tracker_apply_one_euro`<br>[src/tracker_measurement.c:287](../src/tracker_measurement.c#L287) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_shape_axis_angle()` :143 | C BODY FOUND | `tracker_shape_axis_angle`<br>[src/tracker_measurement.c:324](../src/tracker_measurement.c#L324) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `shape_tracker_measurement()` :180 | C BODY FOUND | `shape_tracker_measurement`<br>[src/tracker_measurement.c:421](../src/tracker_measurement.c#L421) | [include/tracker_measurement.h:168](../include/tracker_measurement.h#L168) | Matching/renamed source body found; no equivalence test executed. |
| `demo_tracker_measurement_sequence()` :319 | C BODY FOUND | `tracker_demo_sequence`<br>[src/tracker_measurement.c:602](../src/tracker_measurement.c#L602) | [include/tracker_measurement.h:193](../include/tracker_measurement.h#L193) | Renamed/combined source counterpart; full behavioral equivalence is not established. |

### modules/tracker_motion_estimator.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_AxisAlphaBetaFilter.__init__()` :12 | C BODY FOUND | `tracker_motion_filter_reset`<br>[src/tracker_motion_estimator.c:53](../src/tracker_motion_estimator.c#L53) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_AxisAlphaBetaFilter.reset()` :17 | C BODY FOUND | `tracker_motion_filter_reset`<br>[src/tracker_motion_estimator.c:53](../src/tracker_motion_estimator.c#L53) | — | Matching/renamed source body found; no equivalence test executed. |
| `_AxisAlphaBetaFilter.predict()` :22 | C BODY FOUND | `tracker_motion_filter_predict`<br>[src/tracker_motion_estimator.c:61](../src/tracker_motion_estimator.c#L61) | — | Matching/renamed source body found; no equivalence test executed. |
| `_AxisAlphaBetaFilter.correct()` :28 | C BODY FOUND | `tracker_motion_filter_correct`<br>[src/tracker_motion_estimator.c:71](../src/tracker_motion_estimator.c#L71) | — | Matching/renamed source body found; no equivalence test executed. |
| `TrackerMotionEstimator.__init__()` :39 | C BODY FOUND | `tracker_motion_estimator_init`<br>[src/tracker_motion_estimator.c:89](../src/tracker_motion_estimator.c#L89) | [include/tracker_motion_estimator.h:148](../include/tracker_motion_estimator.h#L148) | Matching/renamed source body found; no equivalence test executed. |
| `TrackerMotionEstimator.reset()` :64 | C BODY FOUND | `tracker_motion_estimator_reset`<br>[src/tracker_motion_estimator.c:129](../src/tracker_motion_estimator.c#L129) | [include/tracker_motion_estimator.h:164](../include/tracker_motion_estimator.h#L164) | Matching/renamed source body found; no equivalence test executed. |
| `TrackerMotionEstimator._has_valid_measurement()` :77 | C BODY FOUND | `tracker_motion_valid_measurement`<br>[src/tracker_motion_estimator.c:42](../src/tracker_motion_estimator.c#L42) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TrackerMotionEstimator._has_valid_box()` :81 | C BODY FOUND | `tracker_motion_valid_box`<br>[src/tracker_motion_estimator.c:48](../src/tracker_motion_estimator.c#L48) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TrackerMotionEstimator._clamp_dt()` :85 | C BODY FOUND | `tracker_motion_clamp_dt`<br>[src/tracker_motion_estimator.c:37](../src/tracker_motion_estimator.c#L37) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TrackerMotionEstimator._jump_limit()` :88 | C BODY FOUND | `tracker_motion_jump_limit`<br>[src/tracker_motion_estimator.c:155](../src/tracker_motion_estimator.c#L155) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TrackerMotionEstimator._smooth_box()` :94 | C BODY FOUND | `tracker_motion_smooth_box`<br>[src/tracker_motion_estimator.c:169](../src/tracker_motion_estimator.c#L169) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TrackerMotionEstimator._median_measurement()` :106 | C BODY FOUND | `tracker_motion_median`<br>[src/tracker_motion_estimator.c:216](../src/tracker_motion_estimator.c#L216) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TrackerMotionEstimator._spread()` :109 | C BODY FOUND | `tracker_motion_spread`<br>[src/tracker_motion_estimator.c:246](../src/tracker_motion_estimator.c#L246) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TrackerMotionEstimator._reset_from_measurement()` :116 | C BODY FOUND | `tracker_motion_reset_from_measurement`<br>[src/tracker_motion_estimator.c:263](../src/tracker_motion_estimator.c#L263) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TrackerMotionEstimator._predict_only()` :131 | C BODY FOUND | `tracker_motion_predict_only`<br>[src/tracker_motion_estimator.c:289](../src/tracker_motion_estimator.c#L289) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TrackerMotionEstimator.update()` :149 | C BODY FOUND | `tracker_motion_estimator_update`<br>[src/tracker_motion_estimator.c:330](../src/tracker_motion_estimator.c#L330) | [include/tracker_motion_estimator.h:174](../include/tracker_motion_estimator.h#L174) | Matching/renamed source body found; no equivalence test executed. |

### modules/tracker_telemetry_publisher.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `TrackerTelemetryPublisher.__post_init__()` :24 | C BODY FOUND | `tracker_telemetry_publisher_init`<br>[src/tracker_telemetry_publisher.c:275](../src/tracker_telemetry_publisher.c#L275) | [include/tracker_telemetry_publisher.h:141](../include/tracker_telemetry_publisher.h#L141) | Matching/renamed source body found; no equivalence test executed. |
| `TrackerTelemetryPublisher.close()` :38 | C BODY FOUND | `tracker_telemetry_publisher_close`<br>[src/tracker_telemetry_publisher.c:434](../src/tracker_telemetry_publisher.c#L434) | [include/tracker_telemetry_publisher.h:175](../include/tracker_telemetry_publisher.h#L175) | Matching/renamed source body found; no equivalence test executed. |
| `TrackerTelemetryPublisher.submit_measurement()` :47 | C BODY FOUND | `tracker_telemetry_publisher_submit_measurement`<br>[src/tracker_telemetry_publisher.c:403](../src/tracker_telemetry_publisher.c#L403) | [include/tracker_telemetry_publisher.h:161](../include/tracker_telemetry_publisher.h#L161) | Matching/renamed source body found; no equivalence test executed. |
| `TrackerTelemetryPublisher.publish()` :54 | C BODY FOUND | `tracker_telemetry_publisher_publish`<br>[src/tracker_telemetry_publisher.c:425](../src/tracker_telemetry_publisher.c#L425) | [include/tracker_telemetry_publisher.h:168](../include/tracker_telemetry_publisher.h#L168) | Matching/renamed source body found; no equivalence test executed. |
| `TrackerTelemetryPublisher._worker_loop()` :57 | C BODY FOUND | `tracker_publisher_worker`<br>[src/tracker_telemetry_publisher.c:217](../src/tracker_telemetry_publisher.c#L217) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `TrackerTelemetryPublisher._send_measurement()` :69 | C BODY FOUND | `tracker_publisher_send_measurement`<br>[src/tracker_telemetry_publisher.c:137](../src/tracker_telemetry_publisher.c#L137) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |

### modules/video_manager.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `FreshFrame.__init__()` :11 | C BODY FOUND | `vm_start_reader`<br>[src/video_manager.c:300](../src/video_manager.c#L300) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `FreshFrame._compute_frame_signature()` :41 | C BODY FOUND | `vm_frame_signature`<br>[src/video_manager.c:160](../src/video_manager.c#L160) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `FreshFrame._reader_loop()` :52 | C BODY FOUND | `vm_reader_thread`<br>[src/video_manager.c:273](../src/video_manager.c#L273) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `FreshFrame.read()` :83 | C BODY FOUND | `vm_wait_frame`<br>[src/video_manager.c:318](../src/video_manager.c#L318) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `FreshFrame.detach_capture()` :113 | PARTIAL / REPLACED | `video_manager_release`<br>[src/video_manager.c:1119](../src/video_manager.c#L1119) | [include/video_manager.h:223](../include/video_manager.h#L223) | No capture-detach/ownership-transfer API; releasing capture is a different operation. |
| `FreshFrame.stop()` :119 | C BODY FOUND | `vm_join_reader`<br>[src/video_manager.c:309](../src/video_manager.c#L309) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `VideoManager.__init__()` :135 | C BODY FOUND | `video_manager_init`<br>[src/video_manager.c:791](../src/video_manager.c#L791) | [include/video_manager.h:179](../include/video_manager.h#L179) | Matching/renamed source body found; no equivalence test executed. |
| `VideoManager._open_capture()` :251 | C BODY FOUND | `vm_open_capture`<br>[src/video_manager.c:670](../src/video_manager.c#L670) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `VideoManager._configure_capture()` :270 | C BODY FOUND | `vm_configure_capture`<br>[src/video_manager.c:691](../src/video_manager.c#L691) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `VideoManager._probe_max_v4l2_mode()` :302 | C BODY FOUND | `vm_select_max_mode`<br>[src/video_manager.c:517](../src/video_manager.c#L517) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `VideoManager._format_requested_mode()` :352 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `VideoManager.read_frame()` :372 | C BODY FOUND | `video_manager_read_frame`<br>[src/video_manager.c:1015](../src/video_manager.c#L1015) | [include/video_manager.h:207](../include/video_manager.h#L207) | Matching/renamed source body found; no equivalence test executed. |
| `VideoManager.read_frame_with_metadata()` :392 | C BODY FOUND | `video_manager_read_frame_with_metadata`<br>[src/video_manager.c:1089](../src/video_manager.c#L1089) | [include/video_manager.h:212](../include/video_manager.h#L212) | Matching/renamed source body found; no equivalence test executed. |
| `VideoManager._log_first_frame_shape()` :406 | C BODY FOUND | `vm_log_opened`<br>[src/video_manager.c:753](../src/video_manager.c#L753) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `VideoManager.release()` :416 | C BODY FOUND | `video_manager_release`<br>[src/video_manager.c:1119](../src/video_manager.c#L1119) | [include/video_manager.h:223](../include/video_manager.h#L223) | Matching/renamed source body found; no equivalence test executed. |
| `VideoManager.get_resolution()` :437 | C BODY FOUND | `video_manager_get_resolution`<br>[src/video_manager.c:1161](../src/video_manager.c#L1161) | [include/video_manager.h:228](../include/video_manager.h#L228) | Matching/renamed source body found; no equivalence test executed. |

### modules/video_sources.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `LocalVideoSourceScanner.__init__()` :32 | C BODY FOUND | `video_sources_scanner_init`<br>[src/video_sources.c:734](../src/video_sources.c#L734) | [include/video_sources.h:194](../include/video_sources.h#L194) | Matching/renamed source body found; no equivalence test executed. |
| `LocalVideoSourceScanner.start()` :45 | C BODY FOUND | `video_sources_scanner_start`<br>[src/video_sources.c:772](../src/video_sources.c#L772) | [include/video_sources.h:202](../include/video_sources.h#L202) | Matching/renamed source body found; no equivalence test executed. |
| `LocalVideoSourceScanner._worker()` :51 | C BODY FOUND | `scanner_worker`<br>[src/video_sources.c:714](../src/video_sources.c#L714) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `LocalVideoSourceScanner.poll()` :65 | C BODY FOUND | `video_sources_scanner_poll`<br>[src/video_sources.c:800](../src/video_sources.c#L800) | [include/video_sources.h:208](../include/video_sources.h#L208) | Matching/renamed source body found; no equivalence test executed. |
| `_normalize_config_target()` :76 | C BODY FOUND | `video_sources_normalize_config_target`<br>[src/video_sources.c:129](../src/video_sources.c#L129) | [include/video_sources.h:138](../include/video_sources.h#L138) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_configured_source_keys()` :83 | C BODY FOUND | `video_sources_configured_source_keys`<br>[src/video_sources.c:267](../src/video_sources.c#L267) | [include/video_sources.h:163](../include/video_sources.h#L163) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `load_configured_sources()` :95 | C BODY FOUND | `video_sources_load_configured`<br>[src/video_sources.c:176](../src/video_sources.c#L176) | [include/video_sources.h:144](../include/video_sources.h#L144) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `default_source_prefers_internal()` :102 | C BODY FOUND | `video_sources_default_prefers_internal`<br>[src/video_sources.c:223](../src/video_sources.c#L223) | [include/video_sources.h:151](../include/video_sources.h#L151) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_camera_backend_candidates()` :106 | C BODY FOUND | `get_backend_candidates`<br>[src/video_sources.c:369](../src/video_sources.c#L369) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_enumerate_local_camera_targets()` :121 | C BODY FOUND | `enumerate_index_targets`<br>[src/video_sources.c:317](../src/video_sources.c#L317) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_enumerate_named_local_camera_targets()` :131 | C BODY FOUND | `cv_enumerate_cameras`<br>[src/video_capture_opencv.cpp:349](../src/video_capture_opencv.cpp#L349) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_probe_source_target()` :159 | C BODY FOUND | `probe_target`<br>[src/video_sources.c:394](../src/video_sources.c#L394) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `scan_local_camera_sources()` :217 | C BODY FOUND | `video_sources_scan_local`<br>[src/video_sources.c:458](../src/video_sources.c#L458) | [include/video_sources.h:169](../include/video_sources.h#L169) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `merge_local_sources()` :249 | C BODY FOUND | `video_sources_merge_local`<br>[src/video_sources.c:608](../src/video_sources.c#L608) | [include/video_sources.h:177](../include/video_sources.h#L177) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `_resolve_default_source_index()` :266 | C BODY FOUND | `video_sources_resolve_default_index`<br>[src/video_sources.c:653](../src/video_sources.c#L653) | [include/video_sources.h:185](../include/video_sources.h#L185) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `resolve_default_source_index()` :291 | C BODY FOUND | `video_sources_resolve_default_index`<br>[src/video_sources.c:653](../src/video_sources.c#L653) | [include/video_sources.h:185](../include/video_sources.h#L185) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `build_video_source_list()` :299 | C BODY FOUND | `video_sources_build_list`<br>[src/video_sources.c:860](../src/video_sources.c#L860) | [include/video_sources.h:220](../include/video_sources.h#L220) | Renamed/combined source counterpart; full behavioral equivalence is not established. |

### modules/window_manager.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `WindowManager.__init__()` :78 | C BODY FOUND | `window_manager_init`<br>[src/legacy/window_manager.c:141](../src/legacy/window_manager.c#L141) | [include/legacy/window_manager.h:408](../include/legacy/window_manager.h#L408) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.reset_dynamic_tracker_state()` :315 | C BODY FOUND | `window_manager_reset_dynamic_tracker_state`<br>[src/legacy/window_manager.c:266](../src/legacy/window_manager.c#L266) | [include/legacy/window_manager.h:420](../include/legacy/window_manager.h#L420) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._mean_or_none()` :326 | C BODY FOUND | `wm_history_mean`<br>[src/legacy/window_manager.c:3238](../src/legacy/window_manager.c#L3238) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `WindowManager.get_tracker_slip_display()` :331 | C BODY FOUND | `window_manager_get_tracker_slip_display`<br>[src/legacy/window_manager.c:3248](../src/legacy/window_manager.c#L3248) | [include/legacy/window_manager.h:1012](../include/legacy/window_manager.h#L1012) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.get_tracker_motion_deg()` :338 | C BODY FOUND | `window_manager_get_tracker_motion_deg`<br>[src/legacy/window_manager.c:2849](../src/legacy/window_manager.c#L2849) | [include/legacy/window_manager.h:950](../include/legacy/window_manager.h#L950) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.get_tracker_publish_deg()` :341 | C BODY FOUND | `window_manager_get_tracker_publish_deg`<br>[src/legacy/window_manager.c:2862](../src/legacy/window_manager.c#L2862) | [include/legacy/window_manager.h:956](../include/legacy/window_manager.h#L956) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.get_tracker_publish_metadata()` :344 | C BODY FOUND | `window_manager_get_tracker_publish_metadata`<br>[src/legacy/window_manager.c:397](../src/legacy/window_manager.c#L397) | [include/legacy/window_manager.h:448](../include/legacy/window_manager.h#L448) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.get_tracker_measurement_age_ms()` :351 | C BODY FOUND | `window_manager_get_tracker_measurement_age_ms`<br>[src/legacy/window_manager.c:299](../src/legacy/window_manager.c#L299) | [include/legacy/window_manager.h:436](../include/legacy/window_manager.h#L436) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.should_publish_tracker_measurement()` :359 | C BODY FOUND | `window_manager_should_publish_tracker_measurement`<br>[src/legacy/window_manager.c:321](../src/legacy/window_manager.c#L321) | [include/legacy/window_manager.h:442](../include/legacy/window_manager.h#L442) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._floats_differ()` :410 | C BODY FOUND | `window_manager_floats_differ`<br>[src/legacy/window_manager.c:2827](../src/legacy/window_manager.c#L2827) | [include/legacy/window_manager.h:937](../include/legacy/window_manager.h#L937) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `WindowManager._reset_tracker_measurement_if_context_changed()` :413 | C BODY FOUND | `window_manager_reset_tracker_measurement_if_context_changed`<br>[src/legacy/window_manager.c:419](../src/legacy/window_manager.c#L419) | [include/legacy/window_manager.h:455](../include/legacy/window_manager.h#L455) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.mark_tracker_measurement_lost()` :451 | C BODY FOUND | `window_manager_mark_tracker_measurement_lost`<br>[src/legacy/window_manager.c:458](../src/legacy/window_manager.c#L458) | [include/legacy/window_manager.h:462](../include/legacy/window_manager.h#L462) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._update_tracker_publish_measurement()` :526 | C BODY FOUND | `window_manager_update_tracker_publish_measurement`<br>[src/legacy/window_manager.c:569](../src/legacy/window_manager.c#L569) | [include/legacy/window_manager.h:471](../include/legacy/window_manager.h#L471) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.update_mouse_position()` :685 | C BODY FOUND | `window_manager_update_mouse_position`<br>[src/legacy/window_manager.c:283](../src/legacy/window_manager.c#L283) | [include/legacy/window_manager.h:425](../include/legacy/window_manager.h#L425) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.clear_mouse_position()` :689 | C BODY FOUND | `window_manager_clear_mouse_position`<br>[src/legacy/window_manager.c:293](../src/legacy/window_manager.c#L293) | [include/legacy/window_manager.h:431](../include/legacy/window_manager.h#L431) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.get_hud_perf_ms()` :693 | C BODY FOUND | `window_manager_get_hud_perf_ms`<br>[src/legacy/window_manager.c:2817](../src/legacy/window_manager.c#L2817) | [include/legacy/window_manager.h:931](../include/legacy/window_manager.h#L931) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._percentile()` :697 | C BODY FOUND | `window_manager_percentile`<br>[src/legacy/window_manager.c:2772](../src/legacy/window_manager.c#L2772) | [include/legacy/window_manager.h:925](../include/legacy/window_manager.h#L925) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.log_perf_sample()` :711 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._scale_x()` :900 | C BODY FOUND | `window_manager_scale_x`<br>[src/legacy/window_manager.c:2762](../src/legacy/window_manager.c#L2762) | [include/legacy/window_manager.h:915](../include/legacy/window_manager.h#L915) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._scale_y()` :903 | C BODY FOUND | `window_manager_scale_y`<br>[src/legacy/window_manager.c:2767](../src/legacy/window_manager.c#L2767) | [include/legacy/window_manager.h:920](../include/legacy/window_manager.h#L920) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._load_hud_font()` :906 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._rgb_to_bgr()` :941 | C BODY FOUND | `wm_rgb_to_bgr`<br>[src/legacy/window_manager.c:2748](../src/legacy/window_manager.c#L2748) | — | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `WindowManager._anchor_origin()` :945 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._measure_text()` :968 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._compute_mean_luma()` :976 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._background_prefers_dark_text()` :985 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._resolve_text_render_colors()` :996 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._outline_width_for_font_size()` :1017 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._make_roi_patch()` :1020 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._make_split_roi_patches()` :1061 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager.apply_patches()` :1089 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._alpha_blit_rgba()` :1142 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._get_text_bitmap()` :1150 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._build_text_patch()` :1197 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._article_status_style()` :1265 | C BODY FOUND | `window_manager_article_status_style`<br>[src/legacy/window_manager.c:3458](../src/legacy/window_manager.c#L3458) | [include/legacy/window_manager.h:1058](../include/legacy/window_manager.h#L1058) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._ulm_state_fill()` :1276 | C BODY FOUND | `window_manager_ulm_state_fill`<br>[src/legacy/window_manager.c:3498](../src/legacy/window_manager.c#L3498) | [include/legacy/window_manager.h:1065](../include/legacy/window_manager.h#L1065) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._ulm_tier_article_labels()` :1287 | C BODY FOUND | `window_manager_ulm_tier_article_labels`<br>[src/legacy/window_manager.c:3514](../src/legacy/window_manager.c#L3514) | [include/legacy/window_manager.h:1071](../include/legacy/window_manager.h#L1071) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._ulm_tier_bcu_group()` :1297 | C BODY FOUND | `window_manager_ulm_tier_bcu_group`<br>[src/legacy/window_manager.c:3546](../src/legacy/window_manager.c#L3546) | [include/legacy/window_manager.h:1077](../include/legacy/window_manager.h#L1077) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._draw_ulm_centered_text()` :1306 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._build_ulm_tile_rgba()` :1321 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._build_ulm_section_patch()` :1425 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._measure_cv2_text()` :1653 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._draw_cv2_fallback_text()` :1669 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._composite_rgba_layer()` :1731 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager.draw_text()` :1739 | C BODY FOUND | `window_manager_draw_text`<br>[src/legacy/window_manager.c:3650](../src/legacy/window_manager.c#L3650) | [include/legacy/window_manager.h:1097](../include/legacy/window_manager.h#L1097) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._draw_cv_text_with_outline()` :1816 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._make_rotated_text_sprite()` :1869 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager.draw_value_box()` :1910 | C BODY FOUND | `window_manager_draw_value_box`<br>[src/legacy/window_manager.c:3334](../src/legacy/window_manager.c#L3334) | [include/legacy/window_manager.h:1037](../include/legacy/window_manager.h#L1037) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.draw_triangle_marker()` :1969 | C BODY FOUND | `window_manager_draw_triangle_marker`<br>[src/legacy/window_manager.c:3265](../src/legacy/window_manager.c#L3265) | [include/legacy/window_manager.h:1018](../include/legacy/window_manager.h#L1018) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.draw_panel_rect()` :1991 | C BODY FOUND | `window_manager_draw_panel_rect`<br>[src/legacy/window_manager.c:3301](../src/legacy/window_manager.c#L3301) | [include/legacy/window_manager.h:1025](../include/legacy/window_manager.h#L1025) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.draw_panel_divider()` :2006 | C BODY FOUND | `window_manager_draw_panel_divider`<br>[src/legacy/window_manager.c:3316](../src/legacy/window_manager.c#L3316) | [include/legacy/window_manager.h:1031](../include/legacy/window_manager.h#L1031) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.draw_panel_label_value()` :2017 | C BODY FOUND | `window_manager_draw_panel_label_value`<br>[src/legacy/window_manager.c:3374](../src/legacy/window_manager.c#L3374) | [include/legacy/window_manager.h:1044](../include/legacy/window_manager.h#L1044) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.draw_status_pill()` :2054 | C BODY FOUND | `window_manager_draw_status_pill`<br>[src/legacy/window_manager.c:3405](../src/legacy/window_manager.c#L3405) | [include/legacy/window_manager.h:1052](../include/legacy/window_manager.h#L1052) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._get_status_pill_size()` :2086 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager.draw_gap_status_indicators()` :2096 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._get_branding_layout()` :2137 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._overlay_bounds_from_alpha()` :2171 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._merge_bounds()` :2184 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._overlay_bounds_from_elements()` :2200 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._blend_overlay_roi()` :2257 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._render_cached_overlay()` :2294 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._apply_cached_overlay()` :2375 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager.draw_branding()` :2393 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager.draw_hud_panels()` :2425 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._draw_combat_glyph()` :3039 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._get_combat_glyph_sprite()` :3079 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._draw_combat_sprite()` :3124 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._draw_igla_s_glyph()` :3150 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._stroke_polyline()` :3264 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._draw_aircraft_target_glyph()` :3278 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._draw_drone_target_glyph()` :3346 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._draw_target_flares()` :3425 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager.format_heading_value()` :3441 | C BODY FOUND | `window_manager_format_heading_value`<br>[src/legacy/window_manager.c:1381](../src/legacy/window_manager.c#L1381) | [include/legacy/window_manager.h:603](../include/legacy/window_manager.h#L603) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.format_signed_degree()` :3445 | SHADOWED PYTHON DEFINITION | `window_manager_format_signed_degree`<br>[src/legacy/window_manager.c:1395](../src/legacy/window_manager.c#L1395) | [include/legacy/window_manager.h:609](../include/legacy/window_manager.h#L609) | Later definition overrides this Python occurrence. |
| `WindowManager._wrap_delta_deg()` :3452 | C BODY FOUND | `window_manager_wrap_delta_deg`<br>[src/legacy/window_manager.c:1329](../src/legacy/window_manager.c#L1329) | [include/legacy/window_manager.h:585](../include/legacy/window_manager.h#L585) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.draw_horizontal_graticule()` :3458 | C BODY FOUND | `window_manager_draw_horizontal_graticule`<br>[src/legacy/window_manager.c:1046](../src/legacy/window_manager.c#L1046) | [include/legacy/window_manager.h:553](../include/legacy/window_manager.h#L553) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.draw_vertical_graticule()` :3605 | C BODY FOUND | `window_manager_draw_vertical_graticule`<br>[src/legacy/window_manager.c:1208](../src/legacy/window_manager.c#L1208) | [include/legacy/window_manager.h:568](../include/legacy/window_manager.h#L568) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.format_signed_degree()` :3734 | C BODY FOUND | `window_manager_format_signed_degree`<br>[src/legacy/window_manager.c:1395](../src/legacy/window_manager.c#L1395) | [include/legacy/window_manager.h:609](../include/legacy/window_manager.h#L609) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._iter_tick_values()` :3742 | C BODY FOUND | `window_manager_iter_tick_values`<br>[src/legacy/window_manager.c:1355](../src/legacy/window_manager.c#L1355) | [include/legacy/window_manager.h:597](../include/legacy/window_manager.h#L597) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._is_tick_multiple()` :3755 | C BODY FOUND | `window_manager_is_tick_multiple`<br>[src/legacy/window_manager.c:1345](../src/legacy/window_manager.c#L1345) | [include/legacy/window_manager.h:591](../include/legacy/window_manager.h#L591) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._is_right_mouse_event()` :3763 | C BODY FOUND | `window_manager_is_right_mouse_event`<br>[src/legacy/window_manager.c:1437](../src/legacy/window_manager.c#L1437) | [include/legacy/window_manager.h:621](../include/legacy/window_manager.h#L621) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.set_active_camera_fov()` :3776 | C BODY FOUND | `window_manager_set_active_camera_fov`<br>[src/legacy/window_manager.c:727](../src/legacy/window_manager.c#L727) | [include/legacy/window_manager.h:480](../include/legacy/window_manager.h#L480) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._get_content_rect()` :3800 | C BODY FOUND | `window_manager_get_content_rect`<br>[src/legacy/window_manager.c:750](../src/legacy/window_manager.c#L750) | [include/legacy/window_manager.h:487](../include/legacy/window_manager.h#L487) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `WindowManager.map_display_point_to_remote()` :3811 | C BODY FOUND | `window_manager_map_display_point_to_remote`<br>[src/legacy/window_manager.c:783](../src/legacy/window_manager.c#L783) | [include/legacy/window_manager.h:494](../include/legacy/window_manager.h#L494) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.clamp_display_point_to_content()` :3860 | C BODY FOUND | `window_manager_clamp_display_point_to_content`<br>[src/legacy/window_manager.c:843](../src/legacy/window_manager.c#L843) | [include/legacy/window_manager.h:503](../include/legacy/window_manager.h#L503) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.map_remote_point_to_display()` :3874 | C BODY FOUND | `window_manager_map_remote_point_to_display`<br>[src/legacy/window_manager.c:862](../src/legacy/window_manager.c#L862) | [include/legacy/window_manager.h:510](../include/legacy/window_manager.h#L510) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._display_point_to_angle_deg()` :3908 | C BODY FOUND | `window_manager_display_point_to_angle_deg`<br>[src/legacy/window_manager.c:913](../src/legacy/window_manager.c#L913) | [include/legacy/window_manager.h:519](../include/legacy/window_manager.h#L519) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `WindowManager._angle_to_display_point()` :3927 | C BODY FOUND | `window_manager_angle_to_display_point`<br>[src/legacy/window_manager.c:940](../src/legacy/window_manager.c#L940) | [include/legacy/window_manager.h:526](../include/legacy/window_manager.h#L526) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `WindowManager._offset_angles_at_range()` :3947 | C BODY FOUND | `window_manager_offset_angles_at_range`<br>[src/legacy/window_manager.c:2477](../src/legacy/window_manager.c#L2477) | [include/legacy/window_manager.h:861](../include/legacy/window_manager.h#L861) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.draw_spotlight_overlay()` :3953 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager.draw_article_activation_reticle()` :4037 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager.draw_manual_track_selection()` :4086 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager.draw_point_designation_overlay()` :4154 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager._scale_point_to_rect()` :4213 | C BODY FOUND | `window_manager_scale_point_to_rect`<br>[src/legacy/window_manager.c:3185](../src/legacy/window_manager.c#L3185) | [include/legacy/window_manager.h:1000](../include/legacy/window_manager.h#L1000) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._resolve_tracker_camera_key()` :4228 | C BODY FOUND | `window_manager_resolve_tracker_camera_key`<br>[src/legacy/window_manager.c:2875](../src/legacy/window_manager.c#L2875) | [include/legacy/window_manager.h:962](../include/legacy/window_manager.h#L962) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._camera_key_to_display_id()` :4240 | C BODY FOUND | `window_manager_camera_key_to_display_id`<br>[src/legacy/window_manager.c:2886](../src/legacy/window_manager.c#L2886) | [include/legacy/window_manager.h:967](../include/legacy/window_manager.h#L967) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._get_tracker_center()` :4250 | C BODY FOUND | `window_manager_get_tracker_center`<br>[src/legacy/window_manager.c:2928](../src/legacy/window_manager.c#L2928) | [include/legacy/window_manager.h:972](../include/legacy/window_manager.h#L972) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._get_reticle_center()` :4270 | C BODY FOUND | `window_manager_get_reticle_center`<br>[src/legacy/window_manager.c:2946](../src/legacy/window_manager.c#L2946) | [include/legacy/window_manager.h:978](../include/legacy/window_manager.h#L978) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._get_camera_fov_deg()` :4284 | C BODY FOUND | `window_manager_get_camera_fov_deg`<br>[src/legacy/window_manager.c:2959](../src/legacy/window_manager.c#L2959) | [include/legacy/window_manager.h:984](../include/legacy/window_manager.h#L984) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._get_camera_fov_deg_for_key()` :4289 | C BODY FOUND | `window_manager_get_camera_fov_deg`<br>[src/legacy/window_manager.c:2959](../src/legacy/window_manager.c#L2959) | [include/legacy/window_manager.h:984](../include/legacy/window_manager.h#L984) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `WindowManager._get_reticle_center_for_key()` :4299 | C BODY FOUND | `window_manager_get_reticle_center`<br>[src/legacy/window_manager.c:2946](../src/legacy/window_manager.c#L2946) | [include/legacy/window_manager.h:978](../include/legacy/window_manager.h#L978) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `WindowManager._horizontal_fov_to_axes()` :4309 | C BODY FOUND | `window_manager_horizontal_fov_to_axes`<br>[src/legacy/window_manager.c:965](../src/legacy/window_manager.c#L965) | [include/legacy/window_manager.h:533](../include/legacy/window_manager.h#L533) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._compute_tracker_angles_deg()` :4319 | C BODY FOUND | `window_manager_compute_tracker_angles`<br>[src/legacy/window_manager.c:987](../src/legacy/window_manager.c#L987) | [include/legacy/window_manager.h:539](../include/legacy/window_manager.h#L539) | Renamed/combined source counterpart; full behavioral equivalence is not established. |
| `WindowManager._get_remote_frame_size()` :4350 | C BODY FOUND | `window_manager_get_remote_frame_size`<br>[src/legacy/window_manager.c:1017](../src/legacy/window_manager.c#L1017) | [include/legacy/window_manager.h:547](../include/legacy/window_manager.h#L547) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._normalize_signed_angle_deg()` :4365 | C BODY FOUND | `window_manager_normalize_signed_angle_deg`<br>[src/legacy/window_manager.c:1320](../src/legacy/window_manager.c#L1320) | [include/legacy/window_manager.h:580](../include/legacy/window_manager.h#L580) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._draw_tracker_debug_panel()` :4374 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager.draw_tracker_overlay()` :4420 | C BODY FOUND | `window_manager_draw_tracker_overlay`<br>[src/legacy/window_manager.c:2977](../src/legacy/window_manager.c#L2977) | [include/legacy/window_manager.h:990](../include/legacy/window_manager.h#L990) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._set_fullscreen_state()` :4591 | PARTIAL / REPLACED | `window_manager_toggle_fullscreen`<br>[src/legacy/window_manager.c:2489](../src/legacy/window_manager.c#L2489) | [include/legacy/window_manager.h:867](../include/legacy/window_manager.h#L867) | Toggle exists; not the same explicit-state setter contract. |
| `WindowManager.create_window()` :4602 | C BODY FOUND | `window_manager_create_window`<br>[src/legacy/window_manager.c:2508](../src/legacy/window_manager.c#L2508) | [include/legacy/window_manager.h:872](../include/legacy/window_manager.h#L872) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.refresh_display_geometry()` :4626 | C BODY FOUND | `window_manager_refresh_display_geometry`<br>[src/legacy/window_manager.c:2558](../src/legacy/window_manager.c#L2558) | [include/legacy/window_manager.h:877](../include/legacy/window_manager.h#L877) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.set_mouse_callback()` :4642 | C BODY FOUND | `window_manager_set_mouse_callback`<br>[src/legacy/window_manager.c:1464](../src/legacy/window_manager.c#L1464) | [include/legacy/window_manager.h:628](../include/legacy/window_manager.h#L628) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.get_active_monitor_geometry()` :4653 | PARTIAL / REPLACED | `gtk_window_manager_run`<br>[src/window_manager.c:132](../src/window_manager.c#L132) | [include/window_manager.h:4](../include/window_manager.h#L4) | GTK selects monitor geometry internally; no corresponding standalone query API. |
| `WindowManager.toggle_fullscreen()` :4685 | C BODY FOUND | `window_manager_toggle_fullscreen`<br>[src/legacy/window_manager.c:2489](../src/legacy/window_manager.c#L2489) | [include/legacy/window_manager.h:867](../include/legacy/window_manager.h#L867) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.toggle_graticule_mode()` :4688 | C BODY FOUND | `window_manager_toggle_graticule_mode`<br>[src/legacy/window_manager.c:1530](../src/legacy/window_manager.c#L1530) | [include/legacy/window_manager.h:656](../include/legacy/window_manager.h#L656) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.set_graticule_mode()` :4692 | C BODY FOUND | `window_manager_set_graticule_mode`<br>[src/legacy/window_manager.c:1535](../src/legacy/window_manager.c#L1535) | [include/legacy/window_manager.h:661](../include/legacy/window_manager.h#L661) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.get_graticule_mode()` :4698 | C BODY FOUND | `window_manager_get_graticule_mode`<br>[src/legacy/window_manager.c:1525](../src/legacy/window_manager.c#L1525) | [include/legacy/window_manager.h:651](../include/legacy/window_manager.h#L651) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.set_artificial_horizon_enabled()` :4701 | C BODY FOUND | `window_manager_set_artificial_horizon_enabled`<br>[src/legacy/window_manager.c:1617](../src/legacy/window_manager.c#L1617) | [include/legacy/window_manager.h:717](../include/legacy/window_manager.h#L717) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.toggle_artificial_horizon()` :4704 | C BODY FOUND | `window_manager_toggle_artificial_horizon`<br>[src/legacy/window_manager.c:1549](../src/legacy/window_manager.c#L1549) | [include/legacy/window_manager.h:667](../include/legacy/window_manager.h#L667) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.is_artificial_horizon_enabled()` :4708 | C BODY FOUND | `window_manager_is_artificial_horizon_enabled`<br>[src/legacy/window_manager.c:1623](../src/legacy/window_manager.c#L1623) | [include/legacy/window_manager.h:723](../include/legacy/window_manager.h#L723) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.set_star_field_enabled()` :4711 | C BODY FOUND | `window_manager_set_star_field_enabled`<br>[src/legacy/window_manager.c:1629](../src/legacy/window_manager.c#L1629) | [include/legacy/window_manager.h:729](../include/legacy/window_manager.h#L729) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.toggle_star_field()` :4714 | C BODY FOUND | `window_manager_toggle_star_field`<br>[src/legacy/window_manager.c:1555](../src/legacy/window_manager.c#L1555) | [include/legacy/window_manager.h:672](../include/legacy/window_manager.h#L672) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.is_star_field_enabled()` :4718 | C BODY FOUND | `window_manager_is_star_field_enabled`<br>[src/legacy/window_manager.c:1635](../src/legacy/window_manager.c#L1635) | [include/legacy/window_manager.h:735](../include/legacy/window_manager.h#L735) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.set_adsb_overlay_enabled()` :4721 | C BODY FOUND | `window_manager_set_adsb_overlay_enabled`<br>[src/legacy/window_manager.c:1640](../src/legacy/window_manager.c#L1640) | [include/legacy/window_manager.h:740](../include/legacy/window_manager.h#L740) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.toggle_adsb_overlay()` :4724 | C BODY FOUND | `window_manager_toggle_adsb_overlay`<br>[src/legacy/window_manager.c:1560](../src/legacy/window_manager.c#L1560) | [include/legacy/window_manager.h:677](../include/legacy/window_manager.h#L677) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.is_adsb_overlay_enabled()` :4728 | C BODY FOUND | `window_manager_is_adsb_overlay_enabled`<br>[src/legacy/window_manager.c:1646](../src/legacy/window_manager.c#L1646) | [include/legacy/window_manager.h:746](../include/legacy/window_manager.h#L746) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.set_adsb_cue_overlay_enabled()` :4731 | C BODY FOUND | `window_manager_set_adsb_cue_overlay_enabled`<br>[src/legacy/window_manager.c:1651](../src/legacy/window_manager.c#L1651) | [include/legacy/window_manager.h:751](../include/legacy/window_manager.h#L751) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.toggle_adsb_cue_overlay()` :4734 | C BODY FOUND | `window_manager_toggle_adsb_cue_overlay`<br>[src/legacy/window_manager.c:1565](../src/legacy/window_manager.c#L1565) | [include/legacy/window_manager.h:682](../include/legacy/window_manager.h#L682) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.is_adsb_cue_overlay_enabled()` :4738 | C BODY FOUND | `window_manager_is_adsb_cue_overlay_enabled`<br>[src/legacy/window_manager.c:1657](../src/legacy/window_manager.c#L1657) | [include/legacy/window_manager.h:757](../include/legacy/window_manager.h#L757) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.set_radar_cue_overlay_enabled()` :4741 | C BODY FOUND | `window_manager_set_radar_cue_overlay_enabled`<br>[src/legacy/window_manager.c:1663](../src/legacy/window_manager.c#L1663) | [include/legacy/window_manager.h:763](../include/legacy/window_manager.h#L763) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.toggle_radar_cue_overlay()` :4744 | C BODY FOUND | `window_manager_toggle_radar_cue_overlay`<br>[src/legacy/window_manager.c:1571](../src/legacy/window_manager.c#L1571) | [include/legacy/window_manager.h:687](../include/legacy/window_manager.h#L687) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.is_radar_cue_overlay_enabled()` :4748 | C BODY FOUND | `window_manager_is_radar_cue_overlay_enabled`<br>[src/legacy/window_manager.c:1669](../src/legacy/window_manager.c#L1669) | [include/legacy/window_manager.h:769](../include/legacy/window_manager.h#L769) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.toggle_spotlight_article()` :4751 | C BODY FOUND | `window_manager_toggle_spotlight_article`<br>[src/legacy/window_manager.c:1675](../src/legacy/window_manager.c#L1675) | [include/legacy/window_manager.h:775](../include/legacy/window_manager.h#L775) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.is_spotlight_article_enabled()` :4761 | C BODY FOUND | `window_manager_is_spotlight_article_enabled`<br>[src/legacy/window_manager.c:1721](../src/legacy/window_manager.c#L1721) | [include/legacy/window_manager.h:781](../include/legacy/window_manager.h#L781) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.get_enabled_spotlight_articles()` :4764 | C BODY FOUND | `window_manager_get_enabled_spotlight_articles`<br>[src/legacy/window_manager.c:1738](../src/legacy/window_manager.c#L1738) | [include/legacy/window_manager.h:787](../include/legacy/window_manager.h#L787) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._rotation_x()` :4768 | C BODY FOUND | `window_manager_rotation_x`<br>[src/legacy/window_manager.c:1772](../src/legacy/window_manager.c#L1772) | [include/legacy/window_manager.h:794](../include/legacy/window_manager.h#L794) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._rotation_y()` :4782 | C BODY FOUND | `window_manager_rotation_y`<br>[src/legacy/window_manager.c:1784](../src/legacy/window_manager.c#L1784) | [include/legacy/window_manager.h:799](../include/legacy/window_manager.h#L799) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._rotation_z()` :4796 | C BODY FOUND | `window_manager_rotation_z`<br>[src/legacy/window_manager.c:1796](../src/legacy/window_manager.c#L1796) | [include/legacy/window_manager.h:804](../include/legacy/window_manager.h#L804) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._tracker_camera_basis()` :4810 | C BODY FOUND | `window_manager_tracker_camera_basis`<br>[src/legacy/window_manager.c:1828](../src/legacy/window_manager.c#L1828) | [include/legacy/window_manager.h:809](../include/legacy/window_manager.h#L809) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._gravity_vehicle_frame()` :4827 | C BODY FOUND | `window_manager_gravity_vehicle_frame`<br>[src/legacy/window_manager.c:1849](../src/legacy/window_manager.c#L1849) | [include/legacy/window_manager.h:816](../include/legacy/window_manager.h#L816) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._content_rect_for_source()` :4844 | PARTIAL / REPLACED | `window_manager_get_content_rect`<br>[src/legacy/window_manager.c:750](../src/legacy/window_manager.c#L750) | [include/legacy/window_manager.h:487](../include/legacy/window_manager.h#L487) | Related content geometry is available under a different interface; no matching helper API. |
| `WindowManager.draw_artificial_horizon()` :4855 | C BODY FOUND | `window_manager_draw_artificial_horizon`<br>[src/legacy/window_manager.c:1873](../src/legacy/window_manager.c#L1873) | [include/legacy/window_manager.h:822](../include/legacy/window_manager.h#L822) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.show_fps()` :4995 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager.draw_heading_graticule()` :5073 | C BODY FOUND | `window_manager_draw_heading_graticule`<br>[src/legacy/window_manager.c:3879](../src/legacy/window_manager.c#L3879) | [include/legacy/window_manager.h:1110](../include/legacy/window_manager.h#L1110) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.draw_tracking_box_helper()` :5100 | C BODY FOUND | `window_manager_draw_tracking_box_helper`<br>[src/legacy/window_manager.c:3630](../src/legacy/window_manager.c#L3630) | [include/legacy/window_manager.h:1090](../include/legacy/window_manager.h#L1090) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager._build_tracking_box_helper_lines()` :5114 | C BODY FOUND | `window_manager_build_tracking_box_helper_lines`<br>[src/legacy/window_manager.c:3561](../src/legacy/window_manager.c#L3561) | [include/legacy/window_manager.h:1082](../include/legacy/window_manager.h#L1082) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.draw_static_tracking_box_helper()` :5158 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager.draw_adsb_cue_overlays()` :5181 | C BODY FOUND | `window_manager_draw_adsb_cue_overlays`<br>[src/legacy/window_manager.c:2102](../src/legacy/window_manager.c#L2102) | [include/legacy/window_manager.h:830](../include/legacy/window_manager.h#L830) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.draw_lrf_readout()` :5281 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager.draw_status_banner()` :5284 | C BODY FOUND | `window_manager_draw_status_banner`<br>[src/legacy/window_manager.c:2390](../src/legacy/window_manager.c#L2390) | [include/legacy/window_manager.h:853](../include/legacy/window_manager.h#L853) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.draw_hover_pan_tilt_tooltip()` :5335 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager.draw_pan_graticule()` :5429 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager.draw_tilt_graticule()` :5473 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager.draw_graticule()` :5519 | SHADOWED PYTHON DEFINITION | `window_manager_draw_graticule`<br>[src/legacy/window_manager.c:3662](../src/legacy/window_manager.c#L3662) | [include/legacy/window_manager.h:1104](../include/legacy/window_manager.h#L1104) | Later definition overrides this Python occurrence. |
| `WindowManager.draw_graticule()` :5674 | C BODY FOUND | `window_manager_draw_graticule`<br>[src/legacy/window_manager.c:3662](../src/legacy/window_manager.c#L3662) | [include/legacy/window_manager.h:1104](../include/legacy/window_manager.h#L1104) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.draw_navigation_block()` :5823 | C BODY FOUND | `window_manager_draw_navigation_block`<br>[src/legacy/window_manager.c:2285](../src/legacy/window_manager.c#L2285) | [include/legacy/window_manager.h:843](../include/legacy/window_manager.h#L843) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.format_dms_simple()` :5927 | C BODY FOUND | `window_manager_format_dms_simple`<br>[src/legacy/window_manager.c:1410](../src/legacy/window_manager.c#L1410) | [include/legacy/window_manager.h:615](../include/legacy/window_manager.h#L615) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.draw_satellite_icon()` :5938 | C BODY FOUND | `window_manager_draw_satellite_icon`<br>[src/legacy/window_manager.c:2267](../src/legacy/window_manager.c#L2267) | [include/legacy/window_manager.h:837](../include/legacy/window_manager.h#L837) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.show_pip_zoom()` :5945 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `WindowManager.prepare_frame()` :5966 | C BODY FOUND | `window_manager_prepare_frame`<br>[src/legacy/window_manager.c:2592](../src/legacy/window_manager.c#L2592) | [include/legacy/window_manager.h:888](../include/legacy/window_manager.h#L888) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.show_frame()` :6018 | C BODY FOUND | `window_manager_show_frame`<br>[src/legacy/window_manager.c:2579](../src/legacy/window_manager.c#L2579) | [include/legacy/window_manager.h:883](../include/legacy/window_manager.h#L883) | Matching/renamed source body found; no equivalence test executed. |
| `WindowManager.destroy_window()` :6023 | C BODY FOUND | `window_manager_destroy_window`<br>[src/legacy/window_manager.c:2716](../src/legacy/window_manager.c#L2716) | [include/legacy/window_manager.h:900](../include/legacy/window_manager.h#L900) | Matching/renamed source body found; no equivalence test executed. |

### tests/__init__.py

No explicit module-level functions or direct class methods. See the class/type inventory below.

### tests/test_adsb_tracker.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `test_adsb_track_survives_temporary_ownship_nav_drop()` :4 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |

### tests/test_drive_multicast_telemetry.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_FakeSocket.close()` :5 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `_build_receiver()` :9 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_legacy_continuous_payload_is_accepted()` :14 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_segmented_continuous_payload_waits_for_all_segments()` :28 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_segmented_continuous_payload_resets_on_new_feedback_sequence()` :76 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_schema_v3_sample_state_is_emitted_without_command_meta()` :124 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_schema_v3_command_meta_enriches_prior_sample_state()` :154 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_schema_v3_late_command_meta_does_not_block_newer_sample()` :190 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_schema_v3_rejects_wrong_segment_count()` :239 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |

### tests/test_fence_monitor.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `test_compute_fence_metrics_pure_closing()` :13 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_compute_fence_metrics_receding()` :27 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_compute_fence_metrics_altitude_from_elevation()` :38 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_fence_monitor_outside_far_target()` :49 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_fence_monitor_requires_persistence_before_raising()` :62 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_fence_monitor_inner_exclusion_after_persistence()` :84 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_fence_monitor_hysteresis_prevents_flicker_at_outer_boundary()` :98 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_fence_monitor_invalid_speed_when_approach_too_fast()` :124 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_fence_monitor_invalid_speed_when_recede_too_fast()` :136 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_fence_monitor_outside_vertical_envelope_when_altitude_too_low()` :148 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_fence_monitor_invalid_telemetry_resets_to_outside()` :160 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_fence_monitor_passed_cpa_state()` :177 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_fence_monitor_custom_limits_and_thresholds_respected()` :190 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_assess_interception_feasible_when_closing_fast_within_battery()` :203 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_assess_interception_infeasible_when_too_far_for_battery()` :216 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_assess_interception_infeasible_when_target_outruns_interceptor()` :225 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_assess_interception_stationary_target_within_battery_range()` :234 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_compute_fence_metrics_includes_interception_solution()` :244 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_fence_monitor_flags_interception_zone_after_persistence()` :255 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_fence_monitor_no_interception_zone_when_out_of_battery_range()` :267 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |

### tests/test_radar_tracker.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_tracker()` :14 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_sample_track_is_resolved_relative_to_ownship()` :20 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_msl_altitude_reference_uses_absolute_height()` :36 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_track_beyond_max_radius_is_not_reported()` :46 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_track_without_ownship_position_is_held_back()` :54 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_repeated_report_does_not_refresh_track_age()` :62 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_malformed_payloads_are_ignored()` :75 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |

### tests/test_target_speed_estimator.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `test_range_rate_estimator_recovers_closing_speed()` :24 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_range_rate_estimator_ignores_duplicate_timestamps()` :33 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_range_rate_estimator_resets_on_invalid_sample()` :42 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_target_speed_estimator_pure_closing_speed()` :51 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_target_speed_estimator_pure_tangential_speed_at_zero_elevation()` :86 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_target_speed_estimator_azimuth_rate_scaled_by_cos_elevation()` :104 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_target_speed_estimator_invalid_when_angular_rate_missing()` :121 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_target_speed_estimator_invalid_when_range_lost()` :137 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_select_lrf_sample_timestamp_uses_camera_time_not_owl_pipeline_time()` :152 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_select_lrf_sample_timestamp_rejects_sample_when_any_validity_flag_false()` :170 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_select_lrf_sample_timestamp_rejects_missing_camera_timestamp()` :193 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_select_target_elevation_uses_tracker_offset_when_valid()` :206 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_select_target_elevation_falls_back_to_boresight_when_offset_invalid()` :215 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_select_target_elevation_falls_back_to_boresight_when_offset_none()` :224 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |

### tests/test_tracker_control.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_PublisherStub.__init__()` :7 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `_PublisherStub.submit_measurement()` :10 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `_build_snapshot()` :14 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_tracker_control_rejects_impossible_angular_jump_by_default()` :37 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_tracker_control_can_disable_impossible_angular_jump_rejection()` :56 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |

### tests/test_tracker_control_payload.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_build_measurement()` :4 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_measurement_payload_exposes_downstream_tracker_fields_for_valid_track()` :45 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_measurement_payload_exposes_downstream_tracker_fields_for_missing_track()` :59 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |

### tests/test_tracker_measurement.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_pixels_to_angle_deg()` :16 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `TrackerMeasurementModeTests.setUp()` :24 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `TrackerMeasurementModeTests.test_jitter_and_hold_band_stay_zero()` :27 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `TrackerMeasurementModeTests.test_output_is_bounded_and_jump_is_clamped()` :46 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `TrackerMeasurementModeTests.test_invalid_fov_returns_zero_invalid_measurement()` :73 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `TrackerMeasurementModeTests.test_none_mode_bypasses_tracker_output_processing()` :90 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `TrackerMeasurementModeTests.test_unknown_mode_still_falls_back_to_legacy_processing()` :126 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |

### tests/test_tracker_telemetry_publisher.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_FakeSocket.__init__()` :9 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `_FakeSocket.setsockopt()` :12 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `_FakeSocket.sendto()` :15 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `_FakeSocket.close()` :18 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `_build_snapshot()` :22 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_free_run_publisher_deduplicates_identical_tracker_state()` :41 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `test_cadence_publisher_interpolates_tracker_offsets()` :63 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |

### tests/tracker_output_harness.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_normalize_harness_output_mode()` :21 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `load_tracker_output_settings()` :97 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `build_camera_pose_sequence()` :102 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `_resolve_vertical_fov_deg()` :123 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `_pixels_to_angle_deg()` :133 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `_resolve_pose_for_sample()` :140 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `run_static_target_scenario()` :159 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `export_report_csv()` :278 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `export_summary_csv()` :290 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `plot_report()` :316 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `run_and_export()` :422 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `_parse_args()` :446 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `_build_scenario_from_args()` :473 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |
| `main()` :504 | PYTHON TEST ONLY | <br>— | — | Test/harness function, not a product API; one-to-one C test parity not asserted. |

### tracker_angle_viewer.py

| Python API / line | Status | C function(s) and body | C declarations | Note |
|---|---|---|---|---|
| `_format_angle()` :42 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `_age_text()` :48 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `AnglePlotWidget.__init__()` :56 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `AnglePlotWidget.set_series()` :77 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `AnglePlotWidget.clear_measurements()` :94 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `AnglePlotWidget.paintEvent()` :100 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `AnglePlotWidget._draw_series()` :180 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `AnglePlotWidget._draw_interactions()` :221 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `AnglePlotWidget._draw_cursor()` :262 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `AnglePlotWidget._cursor_from_pos()` :284 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `AnglePlotWidget._point_for_sample()` :294 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `AnglePlotWidget._time_from_x()` :304 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `AnglePlotWidget._value_from_y()` :312 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `AnglePlotWidget.mouseMoveEvent()` :319 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `AnglePlotWidget.leaveEvent()` :324 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `AnglePlotWidget.mousePressEvent()` :329 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `TrackerAngleViewerWindow.__init__()` :349 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `TrackerAngleViewerWindow._build_ui()` :381 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `TrackerAngleViewerWindow._make_stat_title()` :459 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `TrackerAngleViewerWindow._make_stat_label()` :464 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `TrackerAngleViewerWindow._make_button()` :469 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `TrackerAngleViewerWindow._pause_plot()` :479 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `TrackerAngleViewerWindow._resume_plot()` :485 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `TrackerAngleViewerWindow._reset_plot()` :491 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `TrackerAngleViewerWindow._refresh()` :501 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `TrackerAngleViewerWindow.closeEvent()` :537 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `parse_args()` :547 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |
| `main()` :563 | NO DIRECT C API | <br>— | — | No direct matching source API identified; inlined or replacement behavior is not ruled out. |

## Python class / C type inventory

Data-model classes are included even when Python generates their constructors.
Type presence means only that the corresponding C name was found. Static
method namespaces do not necessarily need a corresponding C structure.

| Python class / file | Status | C type / locations |
|---|---|---|
| `debug_telemetry.py::ValueGrid` :47 | NO DIRECT C TYPE | `` — |
| `debug_telemetry.py::TelemetryDebugWindow` :72 | NO DIRECT C TYPE | `` — |
| `modules/adsb_tracker.py::ADSBTrackerModule` :127 | C TYPE FOUND | `AdsbTrackerModule` [include/adsb_tracker.h:224](../include/adsb_tracker.h#L224) |
| `modules/ahrs_onject_renderer.py::RollPitchOverlay` :53 | NO DIRECT C TYPE | `` — |
| `modules/camera_selector.py::CameraSelector` :5 | C TYPE FOUND | `CameraSelector` [include/camera_selector.h:28](../include/camera_selector.h#L28) |
| `modules/config_loader.py::AppSettings` :29 | C TYPE FOUND | `AppSettings` [include/config_loader.h:43](../include/config_loader.h#L43) |
| `modules/config_loader.py::WindowSettings` :34 | C TYPE FOUND | `WindowSettings` [include/config_loader.h:84](../include/config_loader.h#L84) |
| `modules/config_loader.py::TrackerSettings` :65 | C TYPE FOUND | `TrackerSettings` [include/config_loader.h:99](../include/config_loader.h#L99) |
| `modules/config_loader.py::VideoSettings` :80 | C TYPE FOUND | `VideoSettings` [include/config_loader.h:123](../include/config_loader.h#L123) |
| `modules/config_loader.py::MissileSettings` :108 | C TYPE FOUND | `MissileSettings` [include/config_loader.h:154](../include/config_loader.h#L154) |
| `modules/config_loader.py::CameraTelemetrySettings` :116 | C TYPE FOUND | `CameraTelemetrySettings` [include/config_loader.h:161](../include/config_loader.h#L161) |
| `modules/config_loader.py::CameraGeometrySettings` :123 | C TYPE FOUND | `CameraGeometrySettings` [include/config_loader.h:168](../include/config_loader.h#L168) |
| `modules/config_loader.py::SpotLightSettings` :130 | C TYPE FOUND | `SpotLightSettings` [include/config_loader.h:180](../include/config_loader.h#L180) |
| `modules/config_loader.py::DriveTelemetrySettings` :141 | C TYPE FOUND | `DriveTelemetrySettings` [include/config_loader.h:187](../include/config_loader.h#L187) |
| `modules/config_loader.py::ImuTelemetrySettings` :148 | C TYPE FOUND | `ImuTelemetrySettings` [include/config_loader.h:194](../include/config_loader.h#L194) |
| `modules/config_loader.py::ImuHudRowSettings` :155 | C TYPE FOUND | `ImuHudRowSettings` [include/config_loader.h:201](../include/config_loader.h#L201) |
| `modules/config_loader.py::ImuHudSectionSettings` :162 | C TYPE FOUND | `ImuHudSectionSettings` [include/config_loader.h:208](../include/config_loader.h#L208) |
| `modules/config_loader.py::ImuHudSettings` :172 | C TYPE FOUND | `ImuHudSettings` [include/config_loader.h:214](../include/config_loader.h#L214) |
| `modules/config_loader.py::NavOverrideSettings` :184 | C TYPE FOUND | `NavOverrideSettings` [include/config_loader.h:224](../include/config_loader.h#L224) |
| `modules/config_loader.py::ExternalTrackSettings` :194 | C TYPE FOUND | `ExternalTrackSettings` [include/config_loader.h:233](../include/config_loader.h#L233) |
| `modules/config_loader.py::AdsbSettings` :203 | C TYPE FOUND | `AdsbSettings` [include/config_loader.h:265](../include/config_loader.h#L265) |
| `modules/config_loader.py::RadarSettings` :235 | C TYPE FOUND | `RadarSettings` [include/config_loader.h:281](../include/config_loader.h#L281) |
| `modules/config_loader.py::PanelIoSettings` :251 | C TYPE FOUND | `PanelIoSettings` [include/config_loader.h:289](../include/config_loader.h#L289) |
| `modules/config_loader.py::TrackerTelemetryPublishSettings` :259 | C TYPE FOUND | `TrackerTelemetryPublishSettings` [include/config_loader.h:300](../include/config_loader.h#L300) |
| `modules/config_loader.py::ManualTrackSettings` :270 | C TYPE FOUND | `ManualTrackSettings` [include/config_loader.h:329](../include/config_loader.h#L329) |
| `modules/config_loader.py::WcsStatusReceiveSettings` :276 | C TYPE FOUND | `WcsStatusReceiveSettings` [include/config_loader.h:338](../include/config_loader.h#L338) |
| `modules/config_loader.py::CceStatusReceiveSettings` :285 | C TYPE FOUND | `CceStatusReceiveSettings` [include/config_loader.h:348](../include/config_loader.h#L348) |
| `modules/config_loader.py::UlmSettings` :295 | C TYPE FOUND | `UlmSettings` [include/config_loader.h:356](../include/config_loader.h#L356) |
| `modules/config_loader.py::AstropySettings` :303 | C TYPE FOUND | `AstropySettings` [include/config_loader.h:362](../include/config_loader.h#L362) |
| `modules/config_loader.py::AppConfig` :308 | C TYPE FOUND | `AppConfig` [include/config_loader.h:392](../include/config_loader.h#L392) |
| `modules/context_menu.py::_MenuHitBox` :21 | C TYPE FOUND | `MenuHitBox` [include/legacy/context_menu.h:43](../include/legacy/context_menu.h#L43) |
| `modules/context_menu.py::ContextMenuManager` :27 | C TYPE FOUND | `context_menu_manager` [include/legacy/context_menu.h:122](../include/legacy/context_menu.h#L122)<br>[include/legacy/context_menu.h:90](../include/legacy/context_menu.h#L90) |
| `modules/drive_motion_estimator.py::_AxisFilter` :18 | C TYPE FOUND | `AxisFilter` [include/drive_motion_estimator.h:32](../include/drive_motion_estimator.h#L32) |
| `modules/drive_motion_estimator.py::DriveMotionEstimator` :96 | C TYPE FOUND | `DriveMotionEstimator` [include/drive_motion_estimator.h:42](../include/drive_motion_estimator.h#L42) |
| `modules/external_track_sender.py::ExternalTrackCommandSender` :9 | C TYPE FOUND | `ExternalTrackCommandSender` [include/external_track_sender.h:46](../include/external_track_sender.h#L46)<br>[include/external_track_sender.h:39](../include/external_track_sender.h#L39) |
| `modules/fence_monitor.py::FenceLimits` :38 | C TYPE FOUND | `FenceLimits` [include/fence_monitor.h:45](../include/fence_monitor.h#L45) |
| `modules/fence_monitor.py::FenceThresholds` :51 | C TYPE FOUND | `FenceThresholds` [include/fence_monitor.h:57](../include/fence_monitor.h#L57) |
| `modules/fence_monitor.py::InterceptorParams` :63 | C TYPE FOUND | `InterceptorParams` [include/fence_monitor.h:64](../include/fence_monitor.h#L64) |
| `modules/fence_monitor.py::InterceptionSolution` :70 | C TYPE FOUND | `InterceptionSolution` [include/fence_monitor.h:77](../include/fence_monitor.h#L77) |
| `modules/fence_monitor.py::FenceMetrics` :77 | C TYPE FOUND | `FenceMetrics` [include/fence_monitor.h:90](../include/fence_monitor.h#L90) |
| `modules/fence_monitor.py::FenceResult` :90 | C TYPE FOUND | `FenceResult` [include/fence_monitor.h:101](../include/fence_monitor.h#L101) |
| `modules/fence_monitor.py::FenceMonitor` :277 | C TYPE FOUND | `FenceMonitor` [include/fence_monitor.h:118](../include/fence_monitor.h#L118) |
| `modules/ipc_channels.py::IPCChannel` :5 | C TYPE FOUND | `IPCChannel` [include/ipc_Channels.h:113](../include/ipc_Channels.h#L113)<br>[include/owl_md860_interface.h:115](../include/owl_md860_interface.h#L115)<br>[include/owl_md860_interface.h:109](../include/owl_md860_interface.h#L109) |
| `modules/joystick_drop_listener.py::JoystickDropSnapshot` :18 | C TYPE FOUND | `JoystickDropSnapshot` [include/joystick_drop_listener.h:82](../include/joystick_drop_listener.h#L82)<br>[include/joystick_drop_listener.h:75](../include/joystick_drop_listener.h#L75) |
| `modules/joystick_drop_listener.py::JoystickDropListener` :25 | C TYPE FOUND | `JoystickDropListener` [include/joystick_drop_listener.h:99](../include/joystick_drop_listener.h#L99)<br>[include/joystick_drop_listener.h:84](../include/joystick_drop_listener.h#L84) |
| `modules/local_tracker.py::LocalTrackerSettings` :26 | C TYPE FOUND | `LocalTrackerSettings` [include/local_tracker.h:91](../include/local_tracker.h#L91)<br>[include/local_tracker.h:81](../include/local_tracker.h#L81) |
| `modules/local_tracker.py::LocalTrackerHistoryPoint` :39 | C TYPE FOUND | `LocalTrackerHistoryPoint` [include/local_tracker.h:97](../include/local_tracker.h#L97)<br>[include/local_tracker.h:93](../include/local_tracker.h#L93) |
| `modules/local_tracker.py::LocalTrackerState` :46 | C TYPE FOUND | `LocalTrackerState` [include/local_tracker.h:121](../include/local_tracker.h#L121)<br>[include/local_tracker.h:104](../include/local_tracker.h#L104) |
| `modules/local_tracker.py::LocalTrackerController` :122 | C TYPE FOUND | `LocalTrackerController` [include/local_tracker.h:130](../include/local_tracker.h#L130)<br>[include/local_tracker.h:123](../include/local_tracker.h#L123) |
| `modules/local_tracker.py::AsyncLocalTrackerController` :355 | C TYPE FOUND | `LocalTrackerAsync` [include/local_tracker.h:132](../include/local_tracker.h#L132)<br>[include/local_tracker.h:132](../include/local_tracker.h#L132) |
| `modules/missile_manager.py::MissileManager` :8 | C TYPE FOUND | `MissileManager` [include/missile_manager.h:35](../include/missile_manager.h#L35)<br>[include/missile_manager.h:26](../include/missile_manager.h#L26) |
| `modules/multicast_telemetry.py::TelemetrySnapshot` :318 | C TYPE FOUND | `TelemetrySnapshot` [include/drive_motion_estimator.h:15](../include/drive_motion_estimator.h#L15)<br>[include/multicast_telemetry.h:155](../include/multicast_telemetry.h#L155)<br>[include/multicast_telemetry.h:153](../include/multicast_telemetry.h#L153) |
| `modules/multicast_telemetry.py::TrackerTelemetrySnapshot` :325 | C TYPE FOUND | `TrackerTelemetrySnapshot` [include/multicast_telemetry.h:190](../include/multicast_telemetry.h#L190)<br>[include/multicast_telemetry.h:162](../include/multicast_telemetry.h#L162)<br>[include/tracker_control.h:115](../include/tracker_control.h#L115)<br>[include/tracker_motion_estimator.h:109](../include/tracker_motion_estimator.h#L109) |
| `modules/multicast_telemetry.py::WcsStatusSnapshot` :389 | C TYPE FOUND | `WcsStatusSnapshot` [include/multicast_telemetry.h:200](../include/multicast_telemetry.h#L200)<br>[include/multicast_telemetry.h:192](../include/multicast_telemetry.h#L192) |
| `modules/multicast_telemetry.py::CceTierAvailability` :414 | C TYPE FOUND | `CceTierAvailability` [include/multicast_telemetry.h:204](../include/multicast_telemetry.h#L204)<br>[include/multicast_telemetry.h:202](../include/multicast_telemetry.h#L202) |
| `modules/multicast_telemetry.py::CceStatusSnapshot` :430 | C TYPE FOUND | `CceStatusSnapshot` [include/multicast_telemetry.h:214](../include/multicast_telemetry.h#L214)<br>[include/multicast_telemetry.h:206](../include/multicast_telemetry.h#L206) |
| `modules/multicast_telemetry.py::DriveAxisStateSnapshot` :455 | C TYPE FOUND | `DriveAxisStateSnapshot` [include/multicast_telemetry.h:160](../include/multicast_telemetry.h#L160)<br>[include/multicast_telemetry.h:157](../include/multicast_telemetry.h#L157) |
| `modules/multicast_telemetry.py::DriveMulticastTelemetryReceiver` :476 | C TYPE FOUND | `DriveMulticastTelemetryReceiver` [include/multicast_telemetry.h:295](../include/multicast_telemetry.h#L295)<br>[include/multicast_telemetry.h:288](../include/multicast_telemetry.h#L288) |
| `modules/multicast_telemetry.py::CameraMulticastTelemetryReceiver` :687 | C TYPE FOUND | `CameraMulticastTelemetryReceiver` [include/multicast_telemetry.h:304](../include/multicast_telemetry.h#L304)<br>[include/multicast_telemetry.h:297](../include/multicast_telemetry.h#L297) |
| `modules/multicast_telemetry.py::ImuMulticastReceiver` :946 | C TYPE FOUND | `ImuMulticastReceiver` [include/multicast_telemetry.h:310](../include/multicast_telemetry.h#L310)<br>[include/multicast_telemetry.h:306](../include/multicast_telemetry.h#L306) |
| `modules/multicast_telemetry.py::WcsStatusMulticastReceiver` :1044 | C TYPE FOUND | `WcsStatusMulticastReceiver` [include/multicast_telemetry.h:316](../include/multicast_telemetry.h#L316)<br>[include/multicast_telemetry.h:312](../include/multicast_telemetry.h#L312) |
| `modules/multicast_telemetry.py::CceStatusMulticastReceiver` :1182 | C TYPE FOUND | `CceStatusMulticastReceiver` [include/multicast_telemetry.h:322](../include/multicast_telemetry.h#L322)<br>[include/multicast_telemetry.h:318](../include/multicast_telemetry.h#L318) |
| `modules/owl_md860_interface.py::CameraCommInterface` :73 | C TYPE FOUND | `OwlComm` [include/owl_md860_interface.h:107](../include/owl_md860_interface.h#L107) |
| `modules/owl_md860_interface.py::SerialComm` :89 | C TYPE FOUND | `OwlComm` [include/owl_md860_interface.h:107](../include/owl_md860_interface.h#L107) |
| `modules/owl_md860_interface.py::TCPComm` :185 | C TYPE FOUND | `OwlComm` [include/owl_md860_interface.h:107](../include/owl_md860_interface.h#L107) |
| `modules/owl_md860_interface.py::UDPComm` :326 | C TYPE FOUND | `OwlComm` [include/owl_md860_interface.h:107](../include/owl_md860_interface.h#L107) |
| `modules/owl_md860_interface.py::OwlProtocol` :518 | NAMESPACE / STATIC METHODS | `` — |
| `modules/owl_md860_interface.py::OwlMD860Controller` :573 | C TYPE FOUND | `OwlMD860Controller` [include/owl_md860_interface.h:124](../include/owl_md860_interface.h#L124) |
| `modules/panel_io.py::PanelElementState` :16 | C TYPE FOUND | `PanelElementState` [include/panel_io.h:68](../include/panel_io.h#L68) |
| `modules/panel_io.py::PanelSnapshot` :23 | C TYPE FOUND | `PanelSnapshot` [include/panel_io.h:80](../include/panel_io.h#L80) |
| `modules/panel_io.py::PanelIoController` :31 | C TYPE FOUND | `PanelIoController` [include/panel_io.h:119](../include/panel_io.h#L119) |
| `modules/radar_tracker.py::RadarTrackerModule` :18 | C TYPE FOUND | `RadarTrackerModule` [include/radar_tracker.h:207](../include/radar_tracker.h#L207) |
| `modules/star_field.py::Config` :29 | C TYPE FOUND | `StarFieldConfig` [include/star_field.h:61](../include/star_field.h#L61) |
| `modules/target_speed_estimator.py::TargetSpeedEstimate` :10 | C TYPE FOUND | `TargetSpeedEstimate` [include/target_speed_estimator.h:61](../include/target_speed_estimator.h#L61) |
| `modules/target_speed_estimator.py::LrfSampleTimestamp` :18 | C TYPE FOUND | `LrfSampleTimestamp` [include/target_speed_estimator.h:32](../include/target_speed_estimator.h#L32) |
| `modules/target_speed_estimator.py::RangeRateEstimator` :63 | C TYPE FOUND | `RangeRateEstimator` [include/target_speed_estimator.h:53](../include/target_speed_estimator.h#L53) |
| `modules/target_speed_estimator.py::TargetSpeedEstimator` :114 | C TYPE FOUND | `TargetSpeedEstimator` [include/target_speed_estimator.h:66](../include/target_speed_estimator.h#L66) |
| `modules/target_velocity_estimator.py::TargetVelocityEstimate` :9 | C TYPE FOUND | `TargetVelocityEstimate` [include/target_velocity_estimator.h:28](../include/target_velocity_estimator.h#L28) |
| `modules/target_velocity_estimator.py::TargetVelocityEstimator` :15 | C TYPE FOUND | `TargetVelocityEstimator` [include/target_velocity_estimator.h:45](../include/target_velocity_estimator.h#L45) |
| `modules/telemetry_structs.py::TelemetryData` :5 | C TYPE FOUND | `TelemetryData` [include/telemetry_structs.h:65](../include/telemetry_structs.h#L65) |
| `modules/tracker_angle_viewer_model.py::AngleSample` :9 | C TYPE FOUND | `AngleSample` [include/tracker_angle_viewer_model.h:18](../include/tracker_angle_viewer_model.h#L18) |
| `modules/tracker_angle_viewer_model.py::AngleHistoryBuffer` :14 | C TYPE FOUND | `AngleHistoryBuffer` [include/tracker_angle_viewer_model.h:26](../include/tracker_angle_viewer_model.h#L26) |
| `modules/tracker_angle_viewer_model.py::TrackerAngleStore` :42 | C TYPE FOUND | `TrackerAngleStore` [include/tracker_angle_viewer_model.h:34](../include/tracker_angle_viewer_model.h#L34) |
| `modules/tracker_control.py::RelativeAngleMeasurement` :71 | C TYPE FOUND | `RelativeAngleMeasurement` [include/tracker_control.h:155](../include/tracker_control.h#L155)<br>[include/tracker_telemetry_publisher.h:105](../include/tracker_telemetry_publisher.h#L105) |
| `modules/tracker_control.py::TrackerMeasurementMailbox` :110 | C TYPE FOUND | `TrackerMeasurementMailbox` [include/tracker_control.h:165](../include/tracker_control.h#L165) |
| `modules/tracker_control.py::TrackerControlProcessor` :135 | C TYPE FOUND | `TrackerControlProcessor` [include/tracker_control.h:189](../include/tracker_control.h#L189) |
| `modules/tracker_measurement.py::TrackerOutputSettings` :9 | C TYPE FOUND | `TrackerOutputSettings` [include/config_loader.h:323](../include/config_loader.h#L323)<br>[include/legacy/window_manager.h:59](../include/legacy/window_manager.h#L59)<br>[include/legacy/window_manager.h:38](../include/legacy/window_manager.h#L38)<br>[include/tracker_control.h:74](../include/tracker_control.h#L74)<br>[include/tracker_measurement.h:49](../include/tracker_measurement.h#L49)<br>[include/tracker_measurement.h:28](../include/tracker_measurement.h#L28) |
| `modules/tracker_measurement.py::TrackerMeasurementResult` :32 | C TYPE FOUND | `TrackerMeasurementResult` [include/legacy/window_manager.h:73](../include/legacy/window_manager.h#L73)<br>[include/legacy/window_manager.h:61](../include/legacy/window_manager.h#L61)<br>[include/tracker_measurement.h:63](../include/tracker_measurement.h#L63)<br>[include/tracker_measurement.h:51](../include/tracker_measurement.h#L51) |
| `modules/tracker_measurement.py::TrackerMeasurementState` :46 | C TYPE FOUND | `TrackerMeasurementState` [include/tracker_measurement.h:109](../include/tracker_measurement.h#L109) |
| `modules/tracker_motion_estimator.py::_AxisAlphaBetaFilter` :11 | C TYPE FOUND | `TrackerMotionAxisFilter` [include/tracker_motion_estimator.h:116](../include/tracker_motion_estimator.h#L116) |
| `modules/tracker_motion_estimator.py::TrackerMotionEstimator` :38 | C TYPE FOUND | `TrackerMotionEstimator` [include/tracker_motion_estimator.h:143](../include/tracker_motion_estimator.h#L143) |
| `modules/tracker_telemetry_publisher.py::TrackerTelemetryPublisher` :16 | C TYPE FOUND | `TrackerTelemetryPublisher` [include/tracker_telemetry_publisher.h:129](../include/tracker_telemetry_publisher.h#L129) |
| `modules/video_manager.py::FreshFrame` :10 | C TYPE FOUND | `VideoManager` [include/video_manager.h:163](../include/video_manager.h#L163) |
| `modules/video_manager.py::VideoManager` :134 | C TYPE FOUND | `VideoManager` [include/video_manager.h:163](../include/video_manager.h#L163) |
| `modules/video_sources.py::VideoSource` :25 | C TYPE FOUND | `VideoSource` [include/video_sources.h:75](../include/video_sources.h#L75) |
| `modules/video_sources.py::LocalVideoSourceScanner` :31 | C TYPE FOUND | `LocalVideoSourceScanner` [include/video_sources.h:133](../include/video_sources.h#L133) |
| `modules/window_manager.py::WindowManager` :77 | C TYPE FOUND | `WindowManager` [include/legacy/window_manager.h:403](../include/legacy/window_manager.h#L403) |
| `tests/test_drive_multicast_telemetry.py::_FakeSocket` :4 | TEST CLASS | `` — |
| `tests/test_target_speed_estimator.py::FakeTrackerSnapshot` :13 | TEST CLASS | `` — |
| `tests/test_tracker_control.py::_PublisherStub` :6 | TEST CLASS | `` — |
| `tests/test_tracker_measurement.py::TrackerMeasurementModeTests` :23 | TEST CLASS | `` — |
| `tests/test_tracker_telemetry_publisher.py::_FakeSocket` :8 | TEST CLASS | `` — |
| `tests/tracker_output_harness.py::CameraPoseSample` :29 | TEST CLASS | `` — |
| `tests/tracker_output_harness.py::StaticTargetScenario` :36 | TEST CLASS | `` — |
| `tests/tracker_output_harness.py::TrackerHarnessSample` :58 | TEST CLASS | `` — |
| `tests/tracker_output_harness.py::TrackerHarnessReport` :91 | TEST CLASS | `` — |
| `tracker_angle_viewer.py::AnglePlotWidget` :55 | NO DIRECT C TYPE | `` — |
| `tracker_angle_viewer.py::TrackerAngleViewerWindow` :348 | NO DIRECT C TYPE | `` — |

## Nested / conditional Python helpers

These local callbacks/fallback definitions are inventoried for completeness.
They are not separate callable module APIs, so no one-to-one public C API
mapping is asserted here. Their enclosing function is covered above.

| Python file | Local definition | Line | Classification |
|---|---|---|---|
| `main.py` | `main.<locals>._configured_sdi_reference_resolution` | 1181 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.open_video_source_with_config` | 1186 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.set_transient_notice` | 1210 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.set_grid_notice` | 1215 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.set_persistent_notice` | 1220 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.set_overlay_notice` | 1225 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.clear_persistent_notice` | 1230 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.source_busy` | 1235 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.cleanup_retired_attempts` | 1247 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.launch_video_open_attempt` | 1268 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.launch_open_attempts` | 1315 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.pick_next_ready_source_index` | 1326 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.retire_open_attempt` | 1344 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.retire_other_open_attempts` | 1351 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.mark_source_retry_backoff` | 1357 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.move_to_source` | 1360 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.handle_source_failure` | 1384 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.select_video_source` | 1408 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.select_next_video_source` | 1420 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.select_grid_mode` | 1432 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.toggle_artificial_horizon_overlay` | 1436 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.toggle_star_field_overlay` | 1440 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.toggle_adsb_overlay` | 1450 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.toggle_adsb_cue_overlay` | 1457 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.toggle_radar_cue_overlay` | 1464 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.toggle_spotlight_article_overlay` | 1471 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.request_quit` | 1475 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>._clear_manual_track_selection` | 1479 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>._local_track_source_bbox_from_selection` | 1486 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>._manual_track_default_box_size` | 1513 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>._centered_box_within_bounds` | 1519 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>._start_remote_track_from_remote_box` | 1553 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>._start_default_manual_track_at_point` | 1589 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>._active_tracking_source` | 1626 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>._remote_tracker_overlay_available_for_actions` | 1633 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>._coordinate_camera_key` | 1655 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>._manual_track_remote_resolution` | 1663 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>._source_canvas_resolution` | 1668 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>._finalize_manual_track_selection` | 1673 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>._send_slew_to_point` | 1716 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.request_trace_slew_point_start` | 1747 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.request_trace_remote_start` | 1764 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.request_trace_drop` | 1785 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.handle_mouse` | 1797 | NESTED PYTHON HELPER |
| `main.py` | `main.<locals>.worker` | 1284 | NESTED PYTHON HELPER |
| `modules/multicast_telemetry.py` | `CameraMulticastTelemetryReceiver._loop.<locals>._value` | 744 | NESTED PYTHON HELPER |
| `modules/owl_md860_interface.py` | `UDPComm._start_telemetry_listener.<locals>.telemetry_listener` | 381 | NESTED PYTHON HELPER |
| `modules/video_sources.py` | `_probe_source_target.<locals>.worker` | 167 | NESTED PYTHON HELPER |
| `modules/window_manager.py` | `WindowManager.set_mouse_callback.<locals>._filtered_callback` | 4643 | NESTED PYTHON HELPER |
| `modules/window_manager.py` | `WindowManager.draw_artificial_horizon.<locals>.add_intersection` | 4907 | NESTED PYTHON HELPER |
| `modules/star_field.py` | `get_moon` | 18 | CONDITIONAL PYTHON HELPER |

## Validation performed

Parsed every Python source entry without executing it; located C bodies and
declarations separately; expanded the existing OWL wrapper table for symbol
inventory; accounted for duplicate Python definitions and all nested helper
source locations; checked report/CSV coverage and local source-line links.
No tests were run that establish behavior equivalence. No source code, header,
configuration, build rule or application integration was changed.

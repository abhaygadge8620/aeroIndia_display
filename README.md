# Main Display — Linux source and dependency inventory

Main Display is a native Linux C11/C++11 application using GTK 3, Cairo/Pango
and OpenCV. It loads an INI configuration, manages video and multiple sensor/status
feeds, and displays artwork, current values and diagnostic views. The build
declares `build/main_display` as its executable and `build/libmain-display.a`
as its module archive.

**Source snapshot reviewed: 17 December 2026.** The multicast PPI change passed
`make check` in WSL. After the drive-relative video box change, `make all`,
`test_gui_render`, and `test_config_loader` passed; the full check stalled in
`test_runtime_services`. A live simulator stream was not tested.

**The current application is no longer diagnostic-only or universally read-only.**
WCS/CCE/joystick receivers, GUI tracking-command integration and tracking
measurement publishing now appear in the runtime/GUI paths. Older claims that
these paths are excluded, or that every tracking menu action is disabled, are
obsolete. A configured flag, visible badge or compiled object does not prove a
working connection.

This README provides a source/build/transport inventory and basic Target Generator
overlay usage. The current INI remains the configuration source of truth.

## Contents

- [Features and integration status](#features-and-integration-status)
- [Linux dependency inventory](#linux-dependency-inventory)
- [Build rules and generated files](#build-rules-and-generated-files)
- [Connections and current configuration](#connections-and-current-configuration)
- [Multicast and data formats](#multicast-and-data-formats)
- [Target Generator PPI overlay](#target-generator-ppi-overlay)
- [Configuration, resources and logging](#configuration-resources-and-logging)
- [Every source file and public header](#every-source-file-and-public-header)
- [Tests and remaining limitations](#tests-and-remaining-limitations)
- [Historical reference documents](#historical-reference-documents)

## Features and integration status

| Area | What exists | Current wiring / practical limit |
|---|---|---|
| Application lifecycle | Configuration validation, service ownership, startup/stop and explicit cleanup. | `main.c` dispatches static/config-only paths separately from service-backed GTK. Some worker setup, including publishing, now occurs during service creation. |
| Video | OpenCV acquisition, V4L2/local sources, configured network/file sources, asynchronous reads/opens, switching, retry/fallback, frame-age/frozen checks and owned shared frames. | Used by the service-backed GUI. SDI/V4L2 support depends on capture hardware/driver; codecs/protocols depend on the installed OpenCV backend. |
| Camera/IMU/drive telemetry | Independent receivers, parsing, timestamps, counters, protected snapshots and freshness. | Started by runtime. Camera reception can feed the current publishing adapter, so it is not solely passive display. |
| Panel inputs | JSON input parsing, copied values and connection health. | Receiver started by runtime. Module also retains output APIs; existence alone does not establish GUI use. |
| Joystick | Button-state reception and copied input/connection state. | Now created/started when enabled and included in diagnostics. |
| WCS/CCE | Status reception and copied status values. | Now initialized/started when enabled and consumed by GUI/status coordination. |
| Radar | HTTP/JSON polling, processed records, errors/timeouts and expiry. | Enabled service has a polling/list path; output is filtered/processed, not a full raw-packet archive. |
| ADS-B | UDP SBS-1 reception, aircraft table, expiry, diagnostics and PPI configuration/scene/rendering. | Current GUI obtains/draws the PPI scene when selected. Earlier reports of missing PPI APIs are historical. |
| Target Generator | UDP multicast reception of TD Target Generator Simulator v1 JSON. | The GTK display draws a cyan target marker on the existing PPI when enabled; the marker expires after the configured silence interval. |
| GTK/HUD | Proportional artwork, fonts, fullscreen/monitor handling, popup/in-frame menus, live status/detail views and timed redraw. | Current GUI also coordinates tracking/status overlays. Some artwork is static; some fields are live and freshness-dependent. |
| Tracking/publishing | GUI command sender, measurement-processing/publishing adapter and retained helpers. | Present in current source paths; passive-only operation cannot be assumed from old documentation. No operation or protocol recipe is provided here. |
| AHRS/display helpers | Image rotation/fitting/blending, roll/pitch renderer, BGR drawing, frame-performance, patch and region-PIP helpers. | APIs/test sources exist. Not every standalone helper is necessarily called by the active GUI. |
| Configuration/logging | INI defaults/validation/resource lookup, file/console levels, fallback directories and lifecycle/error logs. | Used by runtime/GUI. Menu changes are not automatically written back or reloaded live. |

The retained OWL interface and standalone camera selector are library capabilities;
their presence does not establish a device session started by `main.c`. The legacy
OpenCV camera picker has different backend limits from the current C++ capture
adapter. The angle-history model does not create a separate Qt viewer.

## Linux dependency inventory

The build needs a Unix shell, C11 compiler, C++11 compiler/linker, Make, archiver,
pkg-config and basic filesystem tools. The C++ linker is required because the
archive includes C++ OpenCV adapters/generated wrappers. Native Windows Make
alone does not provide the GTK/Linux/POSIX runtime required by this tree.

### Install commands (Debian / Ubuntu / WSL Ubuntu)

Copy and paste into a Linux terminal. Required build dependencies (the same
pkg-config modules `make check-deps` checks):

```bash
sudo apt update
sudo apt install -y build-essential pkg-config \
    libopencv-dev libfreetype-dev libgtk-3-dev libpango1.0-dev libfontconfig1-dev
```

On older releases (for example Ubuntu 20.04) where `libfreetype-dev` is not
found, use `libfreetype6-dev` instead.

Optional runtime and test tools (V4L2/SDI capture inspection, RTSP/file video
backends, the Python simulators in `test/`, and headless display testing):

```bash
sudo apt install -y v4l-utils ffmpeg \
    gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-libav \
    python3 xvfb
```

Check the dependencies and build:

```bash
pkg-config --exists opencv4 freetype2 gtk+-3.0 pangocairo fontconfig && echo "dependencies OK"
make
make tests
```

### Declared development dependencies

These Debian/Ubuntu package names are the names already identified by repository
documentation/Makefile, not a release-specific installation guarantee. Other
distributions need equivalent development packages exposing these pkg-config
modules. No package installation was performed during this review.

| Component | pkg-config / link name | Repository Debian/Ubuntu package name | Purpose |
|---|---|---|---|
| C/C++ toolchain, Make, archiver | `CC`, `CXX`, `AR`, Make | `build-essential` | Compile C/C++, link application and create archive. |
| Dependency metadata | `pkg-config` | `pkg-config` | Supplies compiler/linker flags. |
| OpenCV | `opencv4` | `libopencv-dev` | Video capture, image codecs/processing and retained legacy interfaces. |
| FreeType | `freetype2` | `libfreetype-dev` | Retained font rendering. |
| GTK 3 | `gtk+-3.0` | `libgtk-3-dev` | Windowing/events/widgets and GDK/GdkPixbuf/GLib integration. |
| Pango/Cairo | `pangocairo` | `libpango1.0-dev` | Text layout and Cairo composition. |
| Fontconfig | `fontconfig` | `libfontconfig1-dev` | Font lookup and application font registration. |
| Threads | `-pthread` | System toolchain/libc | Receiver/acquisition workers and synchronization. |
| Math / dynamic loader | `-lm`, `-ldl` | System toolchain/libc | Math helpers and dynamic shared-library loading. |

Cairo, GLib/GObject/GIO, GDK and GdkPixbuf flags/dependencies normally come through
the selected GTK/Pango development packages and pkg-config outputs. Makefile does
not declare libcurl, cJSON, json-c, Python or OpenSSL as direct link dependencies;
the tree has its own HTTP/JSON helpers. This statement is about declared build
dependencies, not every transitive library a distribution may load.

### Conditional runtime and test dependencies

| Component | When relevant | Limit |
|---|---|---|
| Graphical desktop | Interactive GTK window on X11/Wayland or an appropriate WSLg environment. | The static PNG path is off-screen. WSL GUI support does not establish Linux capture-device availability. |
| OpenCV FFmpeg/GStreamer support | Network/file decoding or pipeline sources. | Codec/backend availability varies by OpenCV build. A separately installed Python cv2 package may be a different build. |
| V4L2 driver/device | Linux local capture and an SDI capture device exposing V4L2. | SDI is not a TCP/UDP connection; driver support/device access are external requirements. |
| `v4l2-ctl` (`v4l-utils`) | Capture-mode/capability inspection subprocess. | Failed probing is not proof that every capture operation is unsupported. |
| ZeroMQ shared library | Retained IPC helpers try `libzmq.so.5`, then `libzmq.so`. | Dynamically loaded, not a mandatory direct Makefile link; no universal current GUI endpoint follows. |
| Python 3 | Synthetic sensor script. | Not the application implementation runtime. |
| ffmpeg executable / applicable GStreamer plugins | Optional synthetic network/file/pipeline video tests. | Test tools and OpenCV's compiled runtime backends are separate dependencies. |
| Sanitizers / Valgrind / virtual-display tools | Independently selected verification. | Their mention does not mean those checks were run or passed. |

There is no universal binary for every Linux release/architecture. The executable
needs matching architecture and compatible libc/C++/OpenCV/GTK/Pango/Fontconfig/
FreeType runtime libraries. The `.a` archive does not bundle every dependency.

## Build rules and generated files

[Makefile](Makefile) is the build source of truth. The following describes its
existing interface and outputs; it is not an operational deployment procedure.

| Target/stage | Defined action | Output / caveat |
|---|---|---|
| Default `all` | Application and archive. | `build/main_display`, `build/libmain-display.a`. |
| `check-deps` | pkg-config check for `opencv4 freetype2 gtk+-3.0 pangocairo fontconfig`. | Does not probe codecs, devices or connections. |
| Ordinary C compilation | C11, warning flags, pthread and header-dependency generation. | `build/<module>.o`, `.d`; root entry becomes `build/main.o`. |
| C++ compilation | Native adapters plus generated legacy wrappers, C++11. | Adapter objects; generated `build/camera_Selecter.cpp`, `build/missile_manager.cpp`, `build/legacy/context_menu.cpp`. |
| Application link | C++ linker with main, active GUI objects, needed archive members and library flags. | `build/main_display` and `build/main_display.map`. |
| Archive | Non-GUI root modules, adapters and retained legacy menu/window objects. | `build/libmain-display.a`; membership does not imply a member is used by the executable. |
| `tests` | Discovered `tests/test_*.c` standalone programs. | `build/tests/test_*`; GUI tests also link GUI objects. |
| Helper test | Assertion program including retained runtime helpers. | `build/main_port_test`. |
| `check` | Helper/module tests, configuration validation, PNG and optional scripts. | A fresh successful run must be demonstrated; absent exclusion/live scripts are explicitly skipped. |
| `install` | Declared executable/archive/header/config/artwork/font staging. | Default prefix `/usr/local`; not executed in this review. |
| `deb` | Declared Debian staging/packaging. | References absent `packaging/build-deb.sh`; not a complete working packaging path in this snapshot. |
| `clean` | Deletes generated `build/`. | Includes objects, binaries, map, test outputs and staging there; not configuration/source/logs. |

Compilation controls include `CC`, `CXX`, `AR`, `PKG_CONFIG`, `CPPFLAGS`, `CFLAGS`,
`CXXFLAGS`, `LDFLAGS`, `LDLIBS`, `PREFIX`, `LIBDIR`, `INCLUDEDIR`, `DESTDIR` and
`VERSION`. Overriding flags can replace required language/include/pthread options.
Normal objects generate header-dependency files; not every standalone test rule
generates a corresponding test `.d` dependency file.

Six active GUI objects come from `gui.c`, `hud.c`, `context_menu.c`,
`window_manager.c`, `gui_tracking.c` and `hud_overlays.c`. Older menu/window code
under `src/legacy/` remains distinct archive members.

### Output and install locations

| Item | Declared path |
|---|---|
| Executable | `build/main_display` — Linux native binary, no `.exe` suffix. |
| Module archive | `build/libmain-display.a`. |
| Link map | `build/main_display.map`. |
| Test programs | `build/tests/test_*` and `build/main_port_test`. |
| Preview from check recipe | `build/gui-preview.png`. |
| Installed executable | `$(DESTDIR)$(PREFIX)/bin/main_display`. |
| Installed archive | `$(DESTDIR)$(LIBDIR)/libmain-display.a`. |
| Installed headers | `$(DESTDIR)$(INCLUDEDIR)/` and `legacy/`; default `/usr/local/include/main-display`. |
| Installed configuration | `$(DESTDIR)$(PREFIX)/share/main-display/config/config.ini`. |
| Installed artwork/fonts | `$(DESTDIR)$(PREFIX)/share/main-display/assets/` and `assets/fonts/`. |

The install recipe copies `background.png`, `mockup.png` and fonts, not every
optional repository image/model. In particular, extra AHRS images are not all
installed by that recipe. Neither a successful package nor an installed system
is established by the presence of target definitions or old build artifacts.

## Connections and current configuration

Endpoints below are copied from the inspected [config/config.ini](config/config.ini).
They are configured values, not proof of reachable devices or valid packets.
The payload column identifies a format family, not a complete wire specification.

### Multicast endpoint inventory

| Section | Transport/direction | Group IP | UDP port | Local iface | Payload family / current source path |
|---|---|---|---|---|---|
| `[camera_telemetry]` | UDP multicast / receive | `239.255.2.4` | `50104` | `0.0.0.0` | Camera JSON / recognized framed envelopes; receiver started. Camera snapshots can also reach current publishing adapter. |
| `[drive_telemetry]` | UDP multicast / receive | `239.255.0.1` | `50100` | `0.0.0.0` | Drive JSON / recognized telemetry envelopes; receiver started. |
| `[imu_telemetry]` | UDP multicast / receive | `239.255.0.20` | `50020` | `0.0.0.0` | IMU/navigation JSON and recognized topic/envelope forms; receiver started. |
| `[panel_io]` | UDP multicast / input receive path | `239.255.2.3` | `50103` | `0.0.0.0` | Panel input/state JSON; controller started. Other output APIs remain in its module. |
| `[joystick_drop]` | UDP multicast / receive | `239.255.2.2` | `50101` | `0.0.0.0` | Button-state JSON; listener created/started when enabled and included in diagnostics. |
| `[wcs_status_receive]` | UDP multicast / receive | `239.255.2.7` | `50107` | `0.0.0.0` | WCS status records; initialized/started when enabled and consumed by current GUI/status paths. |
| `[cce_status_receive]` | UDP multicast / receive | `239.255.0.8` | `50108` | `0.0.0.0` | CCE status records; initialized/started when enabled and consumed by current GUI/status paths. |
| `[target_generator]` | UDP multicast / receive | `239.255.2.10` | `50110` | `0.0.0.0` | TD Target Generator Simulator v1 JSON; shown on the PPI. |
| `[external_track]` | UDP multicast / transmit | `239.255.2.5` | `50105` | `0.0.0.0` | Application command messages; current GUI initializes a sender and has send call sites. Field-level schema not provided here. |
| `[tracker_telemetry_publish]` | UDP multicast / transmit | `239.255.2.6` | `50106` | `0.0.0.0` | Processed measurement messages; current runtime creates a publishing adapter when enabled. Field-level schema not provided here. |

Enable flags are section-specific where defined; not every camera/IMU/drive/panel
feed has a separate per-feed flag. Global service dispatch and initialization/
start results still apply. A successfully created thread is not successful data
reception, and a parsed endpoint alone does not create a receiver.

### Other network/device connections

| Setting/module | Transport | Endpoint/resource | Interpretation |
|---|---|---|---|
| `[adsb]` | UDP listener | `0.0.0.0:30003` | SBS-1/BaseStation text; not multicast membership or a raw radio decoder. 0.0.0.0 is a local bind wildcard. |
| `[radar]` | Plain HTTP over TCP | `169.254.214.201:9001 path /` | Client-side HTTP polling and feed-specific JSON parsing; not a general HTTPS/TLS client. |
| `[tracker]` | Stored UDP-oriented legacy configuration | `0.0.0.0:5005` | Stored values do not by themselves establish a separate MainServices listener; camera multicast has its own endpoint. |
| Retained OWL interface | Serial/TCP/UDP depending on caller API. | No universal current application endpoint. | Interface availability does not prove startup opens a session. |
| Retained IPC | ZeroMQ caller-selected transport. | Caller-supplied endpoint. | JSON over ZeroMQ is not automatically UDP multicast. |

### Configured video sources

| Label | Source | Kind |
|---|---|---|
| `SDI` | `/dev/video1` | Linux V4L2 capture device; SDI-labelled source |
| `RTSP:LOW_LIGHT` | `rtsp://169.254.214.173:554/day1` | RTSP consumed by OpenCV |
| `RTSP:DAY` | `rtsp://169.254.214.173:554/day2` | RTSP consumed by OpenCV |
| `RTSP:THERMAL` | `rtsp://169.254.214.173:554/thermal` | RTSP consumed by OpenCV |

V4L2/SDI device nodes are local resources, not IP/port sockets. RTSP session
control and media delivery are separate layers. The manager's transport option,
OpenCV backend and any existing `OPENCV_FFMPEG_CAPTURE_OPTIONS` affect media
transport; a URL alone does not establish UDP-only or TCP-only media support.

## Multicast and data formats

IPv4 multicast delivers UDP datagrams to a group destination and UDP port.
Receivers bind local sockets and request group membership on local interfaces;
multiple receivers can receive the same group traffic. The group destination is
not the sender's unicast address. The configured `239.*` addresses are multicast;
`0.0.0.0` is not a multicast group.

Group, port and `iface` are different concepts. A port alone does not identify a
multicast group. `iface = 0.0.0.0` represents an unspecified/default local
interface choice in these helpers, not another remote peer or proof that every
NIC receives the traffic. Different receiver helpers have different fallback
behavior, and the operating system/network still determines delivery.

UDP provides no TCP-style connection handshake or guaranteed delivery/order.
The application therefore maintains timestamps, errors/counters and freshness.
An OK/fresh state generally means recent accepted data, not validation of every
field or proof that another device accepted an outgoing message. TCP likewise
needs application framing; a connected socket is not a valid JSON/HTTP record.

| Feed/library | Format family identified in code | Limit |
|---|---|---|
| Camera/drive/IMU | JSON plus recognized LCU1/UMC1 binary-framed JSON/topic envelopes. | Not arbitrary binary telemetry; each parser applies its own field/envelope rules. |
| Panel/joystick | JSON input-state/button maps. | Distinct parsers/schemas, not interchangeable simply because both are UDP/JSON. |
| Radar | JSON HTTP response body. | HTTP response framing and feed-record validation both apply. Snapshots are processed/filtered records. |
| ADS-B | SBS-1/BaseStation comma-delimited text records. | Not raw Mode-S samples, IQ data or a TCP JSON protocol. |
| Target Generator | UTF-8 JSON with `coordinates.range`, `bearing`, and `elevation`. | Protocol version 1, `range_bearing_elevation` mode and metre/degree units are required. |
| WCS/CCE | Existing status JSON/framing in multicast helpers. | Detailed weapon/control/status packet fields and operating recipes are outside this inventory. |
| Sender/publishing modules | Application-defined serialized messages. | Field-level command/control schemas, packet examples and activation procedures are not included. |
| Retained OWL | Device-specific binary framing over serial/TCP/UDP wrappers. | Not a generic telemetry JSON receiver; no device-command procedure is provided. |
| IPC | JSON through ZeroMQ sockets. | Endpoint and messaging pattern determine transport behavior. |

## Target Generator PPI overlay

The display receives packets from `TD_Target_Generator_Simulator.zip` on the
`[target_generator]` multicast endpoint in [config/config.ini](config/config.ini).
`group_ip`, `port`, and `iface` select the receive group and local interface.
The default `iface = 0.0.0.0` asks the operating system to use its default
multicast interface; set it to the local NIC IPv4 address if the feed uses a
different interface. `enabled = false` disables this receiver.

Use **MENU > Overlays > PPI Overlay: ON** to show the target. The same menu item
hides it. The new cyan diamond is distinct from ADS-B dots. Its label shows the
target ID, signed pan, tilt and range in metres. The simulator sends signed pan
as a `0..360` degree bearing; the display converts values above 180 degrees
back to negative pan for the label. Position uses bearing and range on the PPI;
elevation is displayed in the label. Targets outside `[adsb] ppi_radius_km`
are outside the visible scope. If ADS-B is disabled, a received simulator
target can still create the PPI scope.

The same PPI toggle also shows a cyan square on live video when fresh drive
pan/tilt telemetry is available. The video center represents the current drive
angles. The square moves by the target pan/tilt offset from those angles,
projected with the active camera's horizontal field of view and the video aspect
ratio. A target outside the camera view has no video square. The square follows
the existing `[adsb] cue_box_width_px` size setting; it is display only.

The receiver accepts version 1 JSON with `mode = range_bearing_elevation`,
`target_id`, and `coordinates` containing `range` (metres), `bearing` (degrees)
and `elevation` (degrees). `units` must specify `m`, `deg`, and `deg` for those
fields. For example:

```json
{"protocol_version":1,"target_id":"TGT-001","mode":"range_bearing_elevation","coordinates":{"range":1000,"bearing":350,"elevation":20},"units":{"range":"m","bearing":"deg","elevation":"deg"}}
```

The latest valid target disappears after `staleness_ms` without a new packet
(default: 3000 ms). The receiver is display only; it does not send target
commands or change tracking control.

## Configuration, resources and logging

Configuration loading, validation and GUI rendering are separate stages. The
loader has defaults, bounded fields/lists, duplicate/syntax checks and selected
numeric/address/enum validation. It does not prove real camera/feed/firmware
compatibility. Unknown or retained fields are not proof of runtime integration.

`config_loader.c` handles explicit/environment/project/installed configuration
discovery and supplied/config-relative/installed resource lookup. Menu state is
not automatically saved to INI, and the application does not reload it live.
The retained `gui.startup_message` and some comments still describe an older
diagnostic-only tree; those strings do not override current source call sites.

| Resource/setting | Purpose |
|---|---|
| `assets/background.png`, `assets/mockup.png` | Both loaded by GUI initialization even if only one mode is displayed. |
| `assets/fonts/` | Bundled application fonts, registered with Fontconfig; preserve individual licenses. |
| `assets/roll.png`, `assets/pitch.png` | Optional AHRS-renderer images; fallback indicators exist. |
| Extra images/models/SVGs | Repository resources; presence does not prove every file is loaded by current GUI. |
| `[logging]` | Preferred/fallback directory and minimum level. |
| `[app] console_debug` | Console preference, not a master switch for every direct print. |
| `[diagnostics]` | Service/view preference, age windows, refresh/banner timing and status-band display. Its name does not make every current integration read-only. |

Logger output is shared/module-specific append files. The default preferred
directory is `logs` relative to the working directory; the fallback is
`main_display_logs` beneath `TMPDIR` or `/tmp`. Basic logger code establishes no
rotation/retention service. Logging startup failure can warn and allow the
application to continue.

| Environment name | Source-level purpose |
|---|---|
| `MAIN_DISPLAY_CONFIG` | Configuration path selection. |
| `TMPDIR` | Default logger fallback base. |
| `DISPLAY`, `WAYLAND_DISPLAY`, `GDK_BACKEND` | GTK graphical-session/backend context. |
| `OPENCV_FFMPEG_CAPTURE_OPTIONS` | Backend-dependent FFmpeg capture options, not receiver settings. |
| `MAIN_DISPLAY_SNAPSHOT` | Existing optional PNG hook on the scheduled close/frame-limit path. |
| `MAIN_DISPLAY_DIAG_VIEW` | Existing diagnostic view test override. |
| `MAIN_DISPLAY_OPEN_MENU` | Existing startup menu-opening test hook. |

## Every source file and public header

Root [main.c](main.c) parses CLI state, loads/validates configuration, dispatches
static versus service-backed GUI and owns explicit service cleanup. Headers
declare types/APIs; they are not services. Private GUI headers remain in src/.

The inspected tree contains **45 src files** and **40 public headers**.

### Source and private header inventory

| File | Contents / purpose | Public declarations |
|---|---|---|
| [src/adsb_tracker.c](src/adsb_tracker.c) | SBS-1 aircraft reception, records, expiry, diagnostics and PPI configuration/scene/rendering helpers. | [include/adsb_tracker.h](include/adsb_tracker.h) |
| [src/ahrs_image_io.cpp](src/ahrs_image_io.cpp) | C++ OpenCV BGRA image-loading adapter for the standalone AHRS renderer. | [include/ahrs_object_renderer.h](include/ahrs_object_renderer.h) |
| [src/ahrs_object_renderer.c](src/ahrs_object_renderer.c) | Passive roll/pitch image rotation, fitting, alpha composition, fallback indicators and readouts. | [include/ahrs_object_renderer.h](include/ahrs_object_renderer.h) |
| [src/bgr_draw.c](src/bgr_draw.c) | Passive BGR canvas primitives and small text/number drawing. | [include/bgr_draw.h](include/bgr_draw.h) |
| [src/camera_Selecter.c](src/camera_Selecter.c) | Retained HighGUI camera picker/probe/preview using legacy OpenCV capture calls. | [include/camera_selector.h](include/camera_selector.h), [include/camera_Selecter.h](include/camera_Selecter.h) |
| [src/config_loader.c](src/config_loader.c) | INI defaults, parsing, validation, selected configuration and resource lookup. | [include/config_loader.h](include/config_loader.h) |
| [src/context_menu.c](src/context_menu.c) | Active GTK popup and Cairo in-frame menus, local display selections and callbacks. | [include/context_menu.h](include/context_menu.h) |
| [src/display_tools.c](src/display_tools.c) | Passive frame-performance accumulation, positioned patch composition and region-based picture-in-picture helpers. | [include/display_tools.h](include/display_tools.h) |
| [src/drive_motion_estimator.c](src/drive_motion_estimator.c) | Drive-angle sample filtering/interpolation library helpers. | [include/drive_motion_estimator.h](include/drive_motion_estimator.h) |
| [src/external_track_sender.c](src/external_track_sender.c) | Tracking-message sender; the current service-backed GUI initializes and uses this module. | [include/external_track_sender.h](include/external_track_sender.h) |
| [src/fence_monitor.c](src/fence_monitor.c) | Retained boundary/assessment module; archive membership alone is not runtime startup. | [include/fence_monitor.h](include/fence_monitor.h) |
| [src/gui.c](src/gui.c) | Static/service-backed GTK entry points, fonts/artwork, shared-frame ownership and snapshot/scene composition. | [include/gui.h](include/gui.h) |
| [src/gui_internal.h](src/gui_internal.h) | Private shared GTK state, widgets, service/render/frame/menu state and internal declarations. | Private helper/declarations. |
| [src/gui_tracking.c](src/gui_tracking.c) | Current GUI tracking/status coordination and command integration; not passive diagnostics only. | Private helper/declarations. |
| [src/hud.c](src/hud.c) | Cairo/Pango scene drawing, artwork/status panels, sensor/status values, independent record lists and PPI display. | [include/hud.h](include/hud.h) |
| [src/hud_overlays.c](src/hud_overlays.c) | Cairo/Pango drawing adapter for retained overlays and display geometry helpers. | Private helper/declarations. |
| [src/hud_overlays.h](src/hud_overlays.h) | Cairo/Pango drawing adapter for retained overlays and display geometry helpers. | Private helper/declarations. |
| [src/hud_ulm_paths.h](src/hud_ulm_paths.h) | Private HUD artwork/path data; no independent receiver is implemented by this header. | Private helper/declarations. |
| [src/ipc_Channels.c](src/ipc_Channels.c) | JSON utilities and dynamically loaded ZeroMQ socket/channel wrappers. | [include/ipc_Channels.h](include/ipc_Channels.h) |
| [src/joystick_drop_listener.c](src/joystick_drop_listener.c) | UDP multicast input listener, button-state parser and copied input/connection snapshots. | [include/joystick_drop_listener.h](include/joystick_drop_listener.h) |
| [src/legacy/context_menu.c](src/legacy/context_menu.c) | Retained older OpenCV menu drawing/input/font implementation. | [include/legacy/context_menu.h](include/legacy/context_menu.h) |
| [src/legacy/window_manager.c](src/legacy/window_manager.c) | Retained older callback-based window/overlay/math helpers; referenced by current overlay adapter. | [include/legacy/window_manager.h](include/legacy/window_manager.h) |
| [src/local_tracker.c](src/local_tracker.c) | Retained image-tracker abstraction and worker/state handling; concrete backend support is separate. | [include/local_tracker.h](include/local_tracker.h) |
| [src/logger.c](src/logger.c) | File/console levels, directory fallback, synchronized records, lifecycle/error formatting and cleanup. | [include/logger.h](include/logger.h) |
| [src/main_port_test.c](src/main_port_test.c) | Assertion-based helper test and its companion header, separate from the application entry point. | [include/main_port_test.h](include/main_port_test.h) |
| [src/main_runtime.c](src/main_runtime.c) | Service ownership/lifecycle, source discovery, receiver snapshots and publishing integration. | [include/main.h](include/main.h) |
| [src/missile_manager.c](src/missile_manager.c) | Retained status/indicator storage and drawing; archive presence is not a separate active service. | [include/missile_manager.h](include/missile_manager.h) |
| [src/multicast_telemetry.c](src/multicast_telemetry.c) | Telemetry/transport parsing and camera/IMU/drive/WCS/CCE receiver and snapshot support. | [include/multicast_telemetry.h](include/multicast_telemetry.h) |
| [src/owl_md860_interface.c](src/owl_md860_interface.c) | Retained serial/TCP/UDP device/protocol interface; no corresponding service startup identified in the reviewed entry path. | [include/owl_md860_interface.h](include/owl_md860_interface.h) |
| [src/panel_io.c](src/panel_io.c) | Input reception/parsing, copied state and connection diagnostics; additional output APIs remain in the module. | [include/panel_io.h](include/panel_io.h) |
| [src/radar_tracker.c](src/radar_tracker.c) | Plain HTTP-over-TCP JSON polling, processed records, timeout/error statistics and expiry. | [include/radar_tracker.h](include/radar_tracker.h) |
| [src/star_field.c](src/star_field.c) | Independent C astronomy/sky/Moon overlay helpers, not an Astropy runtime. | [include/star_field.h](include/star_field.h) |
| [src/target_speed_estimator.c](src/target_speed_estimator.c) | Retained range-rate/sample-history speed helpers. | [include/target_speed_estimator.h](include/target_speed_estimator.h) |
| [src/target_velocity_estimator.c](src/target_velocity_estimator.c) | Sample-history velocity helpers; the current GUI contains estimator use. | [include/target_velocity_estimator.h](include/target_velocity_estimator.h) |
| [src/telemetry_structs.c](src/telemetry_structs.c) | Passive models, validation, JSON codecs and binary transport-header helpers. | [include/telemetry_structs.h](include/telemetry_structs.h) |
| [src/tracker_angle_viewer_model.c](src/tracker_angle_viewer_model.c) | Timestamped angle-history buffers/series; no standalone Qt window is created. | [include/tracker_angle_viewer_model.h](include/tracker_angle_viewer_model.h) |
| [src/tracker_control.c](src/tracker_control.c) | Retained measurement/control processing, referenced by the current publishing adapter. | [include/tracker_control.h](include/tracker_control.h) |
| [src/tracker_measurement.c](src/tracker_measurement.c) | Measurement state, metadata, validation/filtering helpers and retained examples. | [include/tracker_measurement.h](include/tracker_measurement.h) |
| [src/tracker_motion_estimator.c](src/tracker_motion_estimator.c) | Measurement-history interpolation/prediction; the current GUI uses estimator state. | [include/tracker_motion_estimator.h](include/tracker_motion_estimator.h) |
| [src/tracker_publish.c](src/tracker_publish.c) | Current adapter between camera snapshots, measurement processing and a UDP publishing worker. | [include/tracker_publish.h](include/tracker_publish.h) |
| [src/tracker_telemetry_publisher.c](src/tracker_telemetry_publisher.c) | Retained standalone publisher implementation, distinct from the wired tracker_publish adapter. | [include/tracker_telemetry_publisher.h](include/tracker_telemetry_publisher.h) |
| [src/video_capture_opencv.cpp](src/video_capture_opencv.cpp) | Concrete C++ OpenCV capture and local-discovery adapters behind C declarations. | [include/video_manager.h](include/video_manager.h), [include/video_sources.h](include/video_sources.h) |
| [src/video_manager.c](src/video_manager.c) | Capture/session workers, source switching/recovery, metadata/timeouts, detach support and shared-frame lifetime. | [include/video_manager.h](include/video_manager.h) |
| [src/video_sources.c](src/video_sources.c) | Configured-source normalization, classification, validation, Linux discovery and scanner lifecycle. | [include/video_sources.h](include/video_sources.h) |
| [src/window_manager.c](src/window_manager.c) | Active GTK monitor/window/input lifecycle, redraw timers, signal handling and test hooks. | [include/window_manager.h](include/window_manager.h) |

### Public header inventory

| Header | Role |
|---|---|
| [include/adsb_tracker.h](include/adsb_tracker.h) | SBS-1 aircraft reception, records, expiry, diagnostics and PPI configuration/scene/rendering helpers. |
| [include/ahrs_object_renderer.h](include/ahrs_object_renderer.h) | Passive roll/pitch image rotation, fitting, alpha composition, fallback indicators and readouts. |
| [include/bgr_draw.h](include/bgr_draw.h) | Passive BGR canvas primitives and small text/number drawing. |
| [include/camera_Selecter.h](include/camera_Selecter.h) | Compatibility include for camera_selector.h. |
| [include/camera_selector.h](include/camera_selector.h) | Public types and API declarations. |
| [include/config_loader.h](include/config_loader.h) | INI defaults, parsing, validation, selected configuration and resource lookup. |
| [include/context_menu.h](include/context_menu.h) | Active GTK popup and Cairo in-frame menus, local display selections and callbacks. |
| [include/display_tools.h](include/display_tools.h) | Passive frame-performance accumulation, positioned patch composition and region-based picture-in-picture helpers. |
| [include/drive_motion_estimator.h](include/drive_motion_estimator.h) | Drive-angle sample filtering/interpolation library helpers. |
| [include/external_track_sender.h](include/external_track_sender.h) | Tracking-message sender; the current service-backed GUI initializes and uses this module. |
| [include/fence_monitor.h](include/fence_monitor.h) | Retained boundary/assessment module; archive membership alone is not runtime startup. |
| [include/gui.h](include/gui.h) | Static/service-backed GTK entry points, fonts/artwork, shared-frame ownership and snapshot/scene composition. |
| [include/gui_runtime.h](include/gui_runtime.h) | Compatibility include for gui.h. |
| [include/hud.h](include/hud.h) | Cairo/Pango scene drawing, artwork/status panels, sensor/status values, independent record lists and PPI display. |
| [include/ipc_Channels.h](include/ipc_Channels.h) | JSON utilities and dynamically loaded ZeroMQ socket/channel wrappers. |
| [include/joystick_drop_listener.h](include/joystick_drop_listener.h) | UDP multicast input listener, button-state parser and copied input/connection snapshots. |
| [include/legacy/context_menu.h](include/legacy/context_menu.h) | Retained legacy context_menu interface, separate from the root GTK header. |
| [include/legacy/window_manager.h](include/legacy/window_manager.h) | Retained legacy window_manager interface, separate from the root GTK header. |
| [include/local_tracker.h](include/local_tracker.h) | Retained image-tracker abstraction and worker/state handling; concrete backend support is separate. |
| [include/logger.h](include/logger.h) | File/console levels, directory fallback, synchronized records, lifecycle/error formatting and cleanup. |
| [include/main.h](include/main.h) | Runtime/helper/service declarations implemented in src/main_runtime.c; not a second entry point. |
| [include/main_port_test.h](include/main_port_test.h) | Assertion-based helper test and its companion header, separate from the application entry point. |
| [include/missile_manager.h](include/missile_manager.h) | Retained status/indicator storage and drawing; archive presence is not a separate active service. |
| [include/multicast_telemetry.h](include/multicast_telemetry.h) | Telemetry/transport parsing and camera/IMU/drive/WCS/CCE receiver and snapshot support. |
| [include/owl_md860_interface.h](include/owl_md860_interface.h) | Retained serial/TCP/UDP device/protocol interface; no corresponding service startup identified in the reviewed entry path. |
| [include/panel_io.h](include/panel_io.h) | Input reception/parsing, copied state and connection diagnostics; additional output APIs remain in the module. |
| [include/radar_tracker.h](include/radar_tracker.h) | Plain HTTP-over-TCP JSON polling, processed records, timeout/error statistics and expiry. |
| [include/star_field.h](include/star_field.h) | Independent C astronomy/sky/Moon overlay helpers, not an Astropy runtime. |
| [include/target_speed_estimator.h](include/target_speed_estimator.h) | Retained range-rate/sample-history speed helpers. |
| [include/target_velocity_estimator.h](include/target_velocity_estimator.h) | Sample-history velocity helpers; the current GUI contains estimator use. |
| [include/telemetry_structs.h](include/telemetry_structs.h) | Passive models, validation, JSON codecs and binary transport-header helpers. |
| [include/tracker_angle_viewer_model.h](include/tracker_angle_viewer_model.h) | Timestamped angle-history buffers/series; no standalone Qt window is created. |
| [include/tracker_control.h](include/tracker_control.h) | Retained measurement/control processing, referenced by the current publishing adapter. |
| [include/tracker_measurement.h](include/tracker_measurement.h) | Measurement state, metadata, validation/filtering helpers and retained examples. |
| [include/tracker_motion_estimator.h](include/tracker_motion_estimator.h) | Measurement-history interpolation/prediction; the current GUI uses estimator state. |
| [include/tracker_publish.h](include/tracker_publish.h) | Current adapter between camera snapshots, measurement processing and a UDP publishing worker. |
| [include/tracker_telemetry_publisher.h](include/tracker_telemetry_publisher.h) | Retained standalone publisher implementation, distinct from the wired tracker_publish adapter. |
| [include/video_manager.h](include/video_manager.h) | Capture/session workers, source switching/recovery, metadata/timeouts, detach support and shared-frame lifetime. |
| [include/video_sources.h](include/video_sources.h) | Configured-source normalization, classification, validation, Linux discovery and scanner lifecycle. |
| [include/window_manager.h](include/window_manager.h) | Active GTK monitor/window/input lifecycle, redraw timers, signal handling and test hooks. |

## Tests and remaining limitations

No test/build/device run was performed for this documentation update. Test source
presence is coverage intent, not a passing result. Optional environment-dependent
branches may skip; zero exit status without reading skip output does not prove
that every case executed.

Current Makefile discovery finds **19 module test sources**:

| Test file | Area represented |
|---|---|
| [tests/test_adsb_ppi.c](tests/test_adsb_ppi.c) | adsb ppi. |
| [tests/test_adsb_tracker.c](tests/test_adsb_tracker.c) | adsb tracker. |
| [tests/test_ahrs_object_renderer.c](tests/test_ahrs_object_renderer.c) | ahrs object renderer. |
| [tests/test_config_diagnostics.c](tests/test_config_diagnostics.c) | config diagnostics. |
| [tests/test_config_loader.c](tests/test_config_loader.c) | config loader. |
| [tests/test_display_tools.c](tests/test_display_tools.c) | display tools. |
| [tests/test_gui_menu.c](tests/test_gui_menu.c) | gui menu. |
| [tests/test_gui_render.c](tests/test_gui_render.c) | gui render. |
| [tests/test_logger.c](tests/test_logger.c) | logger. |
| [tests/test_multicast_telemetry.c](tests/test_multicast_telemetry.c) | multicast telemetry. |
| [tests/test_panel_io.c](tests/test_panel_io.c) | panel io. |
| [tests/test_radar_tracker.c](tests/test_radar_tracker.c) | radar tracker. |
| [tests/test_runtime_services.c](tests/test_runtime_services.c) | runtime services. |
| [tests/test_telemetry_structs.c](tests/test_telemetry_structs.c) | telemetry structs. |
| [tests/test_unavailable_frame.c](tests/test_unavailable_frame.c) | unavailable frame. |
| [tests/test_video_detach.c](tests/test_video_detach.c) | video detach. |
| [tests/test_video_opencv.c](tests/test_video_opencv.c) | video opencv. |
| [tests/test_video_session.c](tests/test_video_session.c) | video session. |
| [tests/test_video_sources.c](tests/test_video_sources.c) | video sources. |

Additional helper assertions are in `src/main_port_test.c`. Synthetic input
files present are `tests/integration/synthetic.ini` and
`tests/integration/synthetic_sensors.py`.

Current limitations identified during source review:

- `packaging/build-deb.sh` is absent although the Debian target references it.
- `tests/check_exclusions.sh` and `tests/integration/run_live.sh` are absent in the inspected tree. The check recipe skips them instead of establishing their old assertions.
- Old exclusion assumptions are obsolete: current runtime/GUI paths include previously excluded receivers and command/publishing integrations.
- Install staging copies two main PNGs and fonts, not every optional renderer resource.
- Video shutdown depends on backend calls returning; isolated open attempts/timeouts do not guarantee all driver resources are released within a fixed bound.
- Real hardware support, packet compatibility, multicast routing/interface behavior, HTTP/RTSP availability and long-duration resource behavior were not tested here.
- Repeated header/type names and older adapter interfaces mean a compiled archive is not proof that arbitrary module combinations are compatible.
- Old API counts and missing-feature reports describe older source snapshots. Several formerly missing APIs and integrations have since appeared.
- The multicast PPI change passed `make check` in WSL. For the later video box change, `make all`, `test_gui_render`, and `test_config_loader` passed; the full check stalled in `test_runtime_services`. Live multicast end-to-end testing remains pending.

## Historical reference documents

The following reports remain for detail, but can contain stale counts, missing
API findings or exclusion claims. Verify against current source; they are not
proof of present integration or physical-device operation.

- [CONFIGURATION.md](docs/CONFIGURATION.md).
- [MIGRATION.md](docs/MIGRATION.md).
- [SOURCE_FUNCTIONS.md](docs/SOURCE_FUNCTIONS.md).
- [HEADER_APIS.md](docs/HEADER_APIS.md).
- [MODULE_API_STATUS.md](docs/MODULE_API_STATUS.md).
- [MODULE_API_STATUS.csv](docs/MODULE_API_STATUS.csv).
- [PYTHON_C_API_COMPARISON.md](docs/PYTHON_C_API_COMPARISON.md).
- [PYTHON_C_API_COMPARISON.csv](docs/PYTHON_C_API_COMPARISON.csv).
- [FILE_PATH_AUDIT.md](docs/FILE_PATH_AUDIT.md).
- [WEBCAM_WSL.md](docs/WEBCAM_WSL.md).

This update changes documentation only, not receiver/transmitter activation,
application behavior, configuration, source/header APIs or Makefile targets.

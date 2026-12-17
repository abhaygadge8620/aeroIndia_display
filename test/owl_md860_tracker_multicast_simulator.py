#!/usr/bin/env python3
"""
OWL_MD860 tracker telemetry multicast simulator.

This simulator matches the OWL_MD860 software multicast format used by
api2_send_tracker_telem(): raw compact JSON UDP multicast, no binary header.
Default destination is the tracker telemetry multicast channel from config.ini:
    239.255.2.4:50104

Run:
    python owl_md860_tracker_multicast_simulator.py
    python owl_md860_tracker_multicast_simulator.py --iface 169.254.214.172
    python owl_md860_tracker_multicast_simulator.py --rate 10 --camera-id 1

Receiver test using supplied tracker_mcast_recv.py or your own UDP multicast
listener should see JSON packets with type="tracker_telemetry".

By default each packet also carries the timing / sequence / tracker-state
fields the Main Display receiver parses (camera_source_sequence,
camera_timestamp_us, owl_*_wallclock_us, tracker_valid, tracker_confidence,
tracker_camera_key, camera_timestamp_*_valid, ...), so its tracker telemetry
publishing sees valid timestamps and sequences.  --legacy-fields-only sends the
api2_send_tracker_telem() fields alone.
"""

from __future__ import annotations

import argparse
import json
import math
import random
import socket
import struct
import sys
import time
from typing import Any, Dict, List, Tuple

DEFAULT_GROUP = "239.255.2.4"
DEFAULT_PORT = 50104
DEFAULT_IFACE = "0.0.0.0"
DEFAULT_TTL = 1
DEFAULT_LOOPBACK = True
DEFAULT_CAMERA_ID = 1


def u8_array(length: int, value: int = 0) -> List[int]:
    return [int(value) & 0xFF for _ in range(length)]


def clamp_u16(value: float) -> int:
    return max(0, min(65535, int(round(value))))


# Sensor resolution per camera id (1=thermal, 2=low-light, 3=day). The reticle
# sits at the frame centre; Main Display derives the resolution as 2 * reticle.
CAMERA_RESOLUTIONS = {1: (640, 512), 2: (1920, 1080), 3: (1920, 1080)}


def tracker_position(camera_id: int, elapsed: float, sweep_sec: float, margin: int) -> Tuple[int, int]:
    """Continuous Lissajous path covering the whole frame (edge to edge minus margin)."""
    width, height = CAMERA_RESOLUTIONS.get(camera_id, CAMERA_RESOLUTIONS[1])
    half_w = max(0.0, width / 2.0 - margin)
    half_h = max(0.0, height / 2.0 - margin)
    phase = 2.0 * math.pi * elapsed / max(0.1, sweep_sec)
    # 3:2 frequency ratio so the path visits every region of the screen, not just a line.
    x = width / 2.0 + half_w * math.sin(3.0 * phase)
    y = height / 2.0 + half_h * math.sin(2.0 * phase + math.pi / 4.0)
    return clamp_u16(max(1, min(width, x))), clamp_u16(max(1, min(height, y)))


def build_tracker_telemetry(seq: int, camera_id: int, t0: float, static: bool = False,
                            sweep_sec: float = 30.0, margin: int = 40) -> Dict[str, Any]:
    """Build JSON exactly with fields added in api2_send_tracker_telem()."""
    elapsed = 0.0 if static else (time.monotonic() - t0)

    # Fixed reticles at each camera's frame centre.
    thermal_x, thermal_y = (v // 2 for v in CAMERA_RESOLUTIONS[1])
    low_x, low_y = (v // 2 for v in CAMERA_RESOLUTIONS[2])
    day_x, day_y = (v // 2 for v in CAMERA_RESOLUTIONS[3])

    # Tracker box moves over the whole screen of the active camera.
    tracker_x, tracker_y = tracker_position(camera_id, elapsed, sweep_sec, margin)
    reticle_x = {1: thermal_x, 2: low_x, 3: day_x}.get(camera_id, thermal_x)
    reticle_y = {1: thermal_y, 2: low_y, 3: day_y}.get(camera_id, thermal_y)

    return {
        "type": "tracker_telemetry",
        "channel": "tracker_telemetry",
        "seq": int(seq),
        "camera_id": int(camera_id),
        "version": 1,
        "pt_reserved": u8_array(10),
        "lrf_range": clamp_u16(1450 + 40 * math.sin(elapsed * 0.2)),
        "lrf_reserved": u8_array(3),
        "thermal_ret_x": thermal_x,
        "thermal_ret_y": thermal_y,
        "thermal_fov_code": 2,
        "thermal_fov_deg": 6.0,
        "thermal_nuc_status": 0,
        "thermal_reserved": u8_array(10),
        "low_light_ret_x": low_x,
        "low_light_ret_y": low_y,
        "low_light_fov_code": 2,
        "low_light_fov_deg": 12.0,
        "low_light_reserved": u8_array(11),
        "day_ret_x": day_x,
        "day_ret_y": day_y,
        "day_fov_code": 2,
        "day_fov_deg": 10.0,
        "day_reserved": u8_array(11),
        "tracker_enable_mode": 1,
        "tracker_ret_x": tracker_x,
        "tracker_ret_y": tracker_y,
        "tracker_bb_w": clamp_u16(80 + 8 * math.sin(elapsed * 0.8)),
        "tracker_bb_h": clamp_u16(60 + 6 * math.cos(elapsed * 0.7)),
        "tracker_pan_err": clamp_u16(abs(tracker_x - reticle_x)),
        "tracker_tilt_err": clamp_u16(abs(tracker_y - reticle_y)),
        "track_cam_id": int(camera_id),
        "track_mode": 1,
        "track_type": 1,
        "detection_mode": 1,
        "tracker_reserved": u8_array(3),
        "factory_reserved": u8_array(20),
        "sys_temp": clamp_u16(38 + 2 * math.sin(elapsed * 0.1)),
        "lat": 18.5204,
        "ns_dir": ord("N"),
        "lon": 73.8567,
        "ew_dir": ord("E"),
        "alt_m": 560.0,
        "sat": 10,
        "gps_qos": 1,
        "gps_reserved": u8_array(21),
        "pwr_day_on": 1,
        "pwr_thermal_on": 1,
        "pwr_plcb_on": 1,
        "pwr_lrf_on": 1,
        "pwr_overall": 1,
    }


CAMERA_KEYS = {1: "thermal", 2: "low_light", 3: "day"}
SIM_BOOT_ID = "owl-sim-%d" % int(time.time())


def add_timing_fields(payload: Dict[str, Any], seq: int, camera_id: int) -> Dict[str, Any]:
    """Timing / sequence / tracker-state fields the Main Display (Python
    modules/multicast_telemetry.py CameraMulticastTelemetryReceiver and the C
    port) parses for tracker telemetry publishing: valid camera and OWL
    timestamps, a monotonic camera frame sequence and tracker validity."""
    now_us = time.time_ns() // 1000
    camera_timestamp_us = now_us - 8_000          # frame captured 8 ms ago
    owl_rx_wallclock_us = now_us - 3_000          # OWL received the frame 3 ms ago
    tracking = bool(payload["tracker_enable_mode"])
    payload.update({
        "camera_source_sequence": int(seq),
        "camera_source_sequence_synthetic": False,
        "owl_packet_sequence": int(seq),
        "owl_boot_id": SIM_BOOT_ID,
        "source_event_id": int(seq),
        "camera_timestamp_us": camera_timestamp_us,
        "owl_timestamp_us": now_us,
        "owl_rx_wallclock_us": owl_rx_wallclock_us,
        "owl_tx_wallclock_us": now_us,
        "camera_to_owl_raw_offset_us": owl_rx_wallclock_us - camera_timestamp_us,
        "camera_to_owl_min_offset_us": 4_500,
        "camera_to_owl_excess_delay_us": (owl_rx_wallclock_us - camera_timestamp_us) - 4_500,
        "camera_clock_drift_ppm": 1.2,
        "tracker_time_us": now_us - 2_000,
        "trk_latency_us": 1_500,
        "tracker_valid": tracking,
        "tracker_status": "TRACKING" if tracking else "OFF",
        "tracker_age_ms": 2,
        "tracker_frame_id": int(seq),
        "tracker_confidence": 0.9 if tracking else 0.0,
        "tracker_camera_id": int(camera_id),
        "tracker_camera_key": CAMERA_KEYS.get(int(camera_id), "thermal"),
        "camera_timestamp_parse_valid": True,
        "camera_timestamp_range_valid": True,
        "camera_timestamp_clock_valid": True,
        "timestamp_sequence_valid": True,
    })
    return payload


def build_socket(iface: str, ttl: int, loopback: bool) -> socket.socket:
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
    sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, struct.pack("B", ttl & 0xFF))
    sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_LOOP, struct.pack("B", 1 if loopback else 0))
    if iface and iface != "0.0.0.0":
        sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(iface))
    return sock


def send_loop(args: argparse.Namespace) -> int:
    delay = 1.0 / max(args.rate, 0.001)
    seq = args.seq_start
    t0 = time.monotonic()
    sock = build_socket(args.iface, args.ttl, not args.no_loopback)
    dest: Tuple[str, int] = (args.group, args.port)

    print(
        f"Sending OWL_MD860 tracker_telemetry JSON to {args.group}:{args.port} "
        f"iface={args.iface} ttl={args.ttl} rate={args.rate}Hz camera_id={args.camera_id}"
    )
    print("Press Ctrl+C to stop.")

    try:
        while True:
            payload = build_tracker_telemetry(seq, args.camera_id, t0, static=args.static,
                                              sweep_sec=args.sweep_sec, margin=args.margin)
            if not args.legacy_fields_only:
                add_timing_fields(payload, seq, args.camera_id)

            if args.randomize:
                payload["lrf_range"] = random.randint(500, 3500)
                payload["sat"] = random.randint(6, 14)
                payload["sys_temp"] = random.randint(32, 48)

            data = json.dumps(payload, separators=(",", ":")).encode("utf-8")
            sock.sendto(data, dest)

            if args.print_json:
                print(data.decode("utf-8"))
            elif seq == args.seq_start or (seq % args.print_every == 0):
                print(
                    f"sent seq={seq} bytes={len(data)} "
                    f"tracker=({payload['tracker_ret_x']},{payload['tracker_ret_y']}) "
                    f"err_px=({payload['tracker_pan_err']},{payload['tracker_tilt_err']}) "
                    f"lrf={payload['lrf_range']}"
                )

            seq += 1
            time.sleep(delay)
    except KeyboardInterrupt:
        print("\nstopped")
        return 0
    finally:
        sock.close()


def parse_args(argv: List[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Simulate OWL_MD860 multicast tracker telemetry on 239.255.2.4:50104."
    )
    parser.add_argument("--group", default=DEFAULT_GROUP, help="multicast group IP")
    parser.add_argument("--port", type=int, default=DEFAULT_PORT, help="multicast UDP port")
    parser.add_argument("--iface", default=DEFAULT_IFACE, help="outgoing interface IP; 0.0.0.0 uses the OS default")
    parser.add_argument("--ttl", type=int, default=DEFAULT_TTL, help="multicast TTL")
    parser.add_argument("--no-loopback", action="store_true", help="disable local multicast loopback")
    parser.add_argument("--camera-id", type=int, default=DEFAULT_CAMERA_ID, choices=[1, 2, 3], help="1=thermal, 2=low-light, 3=day")
    parser.add_argument("--rate", type=float, default=5.0, help="packets per second")
    parser.add_argument("--seq-start", type=int, default=1, help="first sequence number")
    parser.add_argument("--static", action="store_true", help="do not animate telemetry values")
    parser.add_argument("--sweep-sec", type=float, default=30.0,
                        help="seconds for one full pass of the tracker path over the screen")
    parser.add_argument("--margin", type=int, default=40,
                        help="pixels kept clear of the frame edge by the tracker path")
    parser.add_argument("--randomize", action="store_true", help="randomize selected status fields")
    parser.add_argument("--print-json", action="store_true", help="print every JSON payload")
    parser.add_argument("--print-every", type=int, default=20, help="print one status line every N packets")
    parser.add_argument("--legacy-fields-only", action="store_true",
                        help="send only the api2_send_tracker_telem() fields (no timing/sequence/tracker-state block)")
    return parser.parse_args(argv)


def main(argv: List[str] | None = None) -> int:
    args = parse_args(sys.argv[1:] if argv is None else argv)
    if not (224 <= int(args.group.split(".")[0]) <= 239):
        print(f"error: {args.group} is not a multicast IPv4 address", file=sys.stderr)
        return 2
    return send_loop(args)


if __name__ == "__main__":
    raise SystemExit(main())

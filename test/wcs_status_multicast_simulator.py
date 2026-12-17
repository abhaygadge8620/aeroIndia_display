#!/usr/bin/env python3
"""
WCS Control Console v4 status multicast simulator.

This simulator matches the WcsStatus multicast publisher found in
wcs_control_console_v4:

  Multicast group : 239.255.2.7
  UDP port        : 50107
  Topic           : WcsStatus
  Topic ID        : 6001
  Wire format     : 24-byte binary LCU1 header + compact JSON payload

Header format, network byte order:
  !IHHIQI
  magic_u32, version_u16, topic_id_u16, seq_u32, timestamp_ms_u64, payload_len_u32

Default magic 0x4C435531 is ASCII "LCU1".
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
from typing import Any, Dict, Optional, Tuple

MAGIC = 0x4C435531  # ASCII: LCU1
VERSION = 1
HEADER_FMT = "!IHHIQI"
HEADER_LEN = struct.calcsize(HEADER_FMT)

DEFAULT_GROUP = "239.255.2.7"
DEFAULT_PORT = 50107
DEFAULT_TOPIC_ID = 6001
DEFAULT_SOURCE = "wcs_control_console_v4"
DEFAULT_INSTANCE = "WCS-01"


def now_ms() -> int:
    return int(time.time() * 1000)


def make_socket(iface: str = "", ttl: int = 1, loopback: bool = True) -> socket.socket:
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
    sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, struct.pack("B", max(0, min(255, int(ttl)))))
    try:
        sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_LOOP, 1 if loopback else 0)
    except OSError:
        pass
    if iface:
        try:
            sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(iface))
        except OSError as exc:
            print(f"WARNING: could not set multicast interface {iface!r}: {exc}", file=sys.stderr)
    return sock


def encode_datagram(topic_id: int, seq: int, timestamp_ms: int, payload_obj: Dict[str, Any]) -> bytes:
    payload_bytes = json.dumps(payload_obj, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
    header = struct.pack(
        HEADER_FMT,
        MAGIC,
        VERSION,
        int(topic_id) & 0xFFFF,
        int(seq) & 0xFFFFFFFF,
        int(timestamp_ms) & 0xFFFFFFFFFFFFFFFF,
        len(payload_bytes) & 0xFFFFFFFF,
    )
    return header + payload_bytes


def link_ok(age_ms: int = 0) -> Dict[str, Any]:
    return {"state": "OK", "last_rx_age_ms": int(age_ms)}


def axis_payload(
    *,
    enabled: bool,
    locked: Optional[bool],
    lock_state: str,
    stale: bool,
    fault_state: str,
    moving: bool,
    actual_deg: float,
    commanded_deg: float,
    velocity_deg_s: float,
    limit_min_active: bool,
    limit_max_active: bool,
    last_rx_age_ms: int,
    last_topic_id: int,
    last_seq: int,
) -> Dict[str, Any]:
    return {
        "enabled": bool(enabled),
        "locked": None if locked is None else bool(locked),
        "lock_state": str(lock_state),
        "stale": bool(stale),
        "fault_state": str(fault_state),
        "moving": bool(moving),
        "actual_deg": float(round(actual_deg, 4)),
        "commanded_deg": float(round(commanded_deg, 4)),
        "velocity_deg_s": float(round(velocity_deg_s, 4)),
        "limit_min_active": bool(limit_min_active),
        "limit_max_active": bool(limit_max_active),
        "last_rx_age_ms": int(last_rx_age_ms),
        "last_topic_id": int(last_topic_id),
        "last_seq": int(last_seq),
    }


def build_wcs_status_payload(
    *,
    seq: int,
    timestamp_ms: int,
    topic_id: int,
    source: str,
    instance: str,
    simulated: bool,
    mode: str,
    start_time: float,
    tracker_profile: str = "DEFAULT",
) -> Dict[str, Any]:
    """Build the same complete WcsStatus JSON shape as the original publisher,
    plus control.tracking_status / control.tracker_profile, which the Main
    Display reads for its TRACKING STATUS / TRACKING PROFILE rows."""
    t = time.time() - start_time

    # Smooth simulated pan/tilt positions.
    pan_actual = 18.0 + 12.0 * math.sin(t / 8.0)
    tilt_actual = -2.0 + 4.0 * math.sin(t / 10.0)
    pan_commanded = pan_actual + 0.15 * math.sin(t * 1.4)
    tilt_commanded = tilt_actual + 0.10 * math.cos(t * 1.2)
    pan_velocity = 1.5 * math.cos(t / 8.0)
    tilt_velocity = 0.8 * math.cos(t / 10.0)

    # Keep normal mode healthy, but allow testing degraded/fault/lost states.
    mode_u = str(mode).upper().strip()
    estop_active = mode_u == "FAULT"
    link_state = "LOST" if mode_u == "LOST" else ("STALE" if mode_u == "DEGRADED" else "OK")
    system_condition = "LOST" if mode_u == "LOST" else ("FAULT" if mode_u == "FAULT" else ("DEGRADED" if mode_u == "DEGRADED" or simulated else "OK"))
    system_reason = {
        "OK": "NONE",
        "DEGRADED": "DRIVE_LINK_STALE" if mode_u == "DEGRADED" else "SIMULATION",
        "FAULT": "ESTOP",
        "LOST": "DRIVE_LINK_LOST",
    }.get(system_condition, "NONE")

    pan_fault_state = "STALE" if link_state == "STALE" else ("CRIT" if estop_active else ("STALE" if link_state == "LOST" else "OK"))
    tilt_fault_state = pan_fault_state
    stale_flag = link_state in ("STALE", "LOST")
    age = 50 if link_state == "OK" else (1600 if link_state == "STALE" else 0)

    payload = {
        "header": {
            "topic": "WcsStatus",
            "topic_id": int(topic_id),
            "version": 1,
            "seq": int(seq),
            "timestamp_ms": int(timestamp_ms),
            "source": str(source),
            "instance": str(instance),
        },
        "system": {
            "condition": system_condition,
            "reason": system_reason,
            "simulated": bool(simulated),
        },
        "links": {
            "drive_telemetry": {
                "state": link_state,
                "last_rx_age_ms": None if link_state == "LOST" else int(age),
            },
            "tracker_telemetry": link_ok(70),
            "camera_telemetry": link_ok(65),
            "imu_telemetry": link_ok(75),
            "panel_io": link_ok(40),
            "joystick": link_ok(55),
        },
        "control": {
            "slew_source": "TRACKER" if seq % 20 < 12 else "JOYSTICK",
            "tracker_mode": "TRACKING" if seq % 20 < 12 else "OFF",
            "tracker_enabled": bool(seq % 20 < 12),
            "tracker_reason": "TRACKING" if seq % 20 < 12 else "MANUAL_OVERRIDE",
            # Tracking phase within the tracker window: WAITING -> TRACKING -> HOLDING.
            "tracking_status": ("WAITING" if seq % 20 < 2 else ("TRACKING" if seq % 20 < 10 else "HOLDING"))
                               if seq % 20 < 12 else "OFF",
            "tracker_profile": str(tracker_profile),
            "motion_permitted": not estop_active and link_state != "LOST",
            "estop_active": bool(estop_active),
            "push_button_interlock_ok": not estop_active,
        },
        "axes": {
            "pan": axis_payload(
                enabled=True,
                locked=False,
                lock_state="UNLOCKED",
                stale=stale_flag,
                fault_state=pan_fault_state,
                moving=abs(pan_velocity) > 0.05,
                actual_deg=pan_actual,
                commanded_deg=pan_commanded,
                velocity_deg_s=pan_velocity,
                limit_min_active=False,
                limit_max_active=False,
                last_rx_age_ms=age,
                last_topic_id=100,
                last_seq=seq,
            ),
            "tilt": axis_payload(
                enabled=True,
                locked=False,
                lock_state="UNLOCKED",
                stale=stale_flag,
                fault_state=tilt_fault_state,
                moving=abs(tilt_velocity) > 0.05,
                actual_deg=tilt_actual,
                commanded_deg=tilt_commanded,
                velocity_deg_s=tilt_velocity,
                limit_min_active=False,
                limit_max_active=False,
                last_rx_age_ms=age,
                last_topic_id=101,
                last_seq=seq,
            ),
        },
    }
    return payload


def decode_for_print(datagram: bytes) -> Tuple[Dict[str, Any], Dict[str, Any]]:
    magic, version, topic_id, seq, timestamp_ms, payload_len = struct.unpack_from(HEADER_FMT, datagram, 0)
    payload_bytes = datagram[HEADER_LEN:]
    return (
        {
            "magic_hex": f"0x{magic:08X}",
            "magic_ascii": magic.to_bytes(4, "big").decode("ascii", errors="replace"),
            "version": version,
            "topic_id": topic_id,
            "seq": seq,
            "timestamp_ms": timestamp_ms,
            "payload_len": payload_len,
            "actual_payload_len": len(payload_bytes),
        },
        json.loads(payload_bytes.decode("utf-8")),
    )


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Simulate WCS Control Console v4 WcsStatus multicast packets.")
    parser.add_argument("--group", default=DEFAULT_GROUP, help="Multicast group IP. Default: 239.255.2.7")
    parser.add_argument("--port", type=int, default=DEFAULT_PORT, help="UDP port. Default: 50107")
    parser.add_argument("--iface", default="0.0.0.0", help="Outgoing interface IP. Empty = OS default.")
    parser.add_argument("--ttl", type=int, default=1, help="Multicast TTL. Default: 1")
    parser.add_argument("--no-loopback", action="store_true", help="Disable multicast loopback.")
    parser.add_argument("--cadence-ms", type=int, default=500, help="Send period in ms. Default: 500")
    parser.add_argument("--topic-id", type=int, default=DEFAULT_TOPIC_ID, help="Topic ID. Default: 6001")
    parser.add_argument("--source", default=DEFAULT_SOURCE, help="Payload header source string.")
    parser.add_argument("--instance", default=DEFAULT_INSTANCE, help="Payload header instance string.")
    parser.add_argument("--mode", choices=["ok", "degraded", "fault", "lost"], default="ok", help="State to simulate.")
    parser.add_argument("--simulated", action="store_true", help="Set payload system.simulated=true.")
    parser.add_argument("--tracker-profile", default="DEFAULT", help="control.tracker_profile text. Default: DEFAULT")
    parser.add_argument("--print", dest="print_packets", action="store_true", help="Print each JSON payload before sending.")
    parser.add_argument("--once", action="store_true", help="Send one packet and exit.")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    sock = make_socket(iface=args.iface, ttl=args.ttl, loopback=not args.no_loopback)
    seq = 0
    start = time.time()
    delay = max(1, int(args.cadence_ms)) / 1000.0

    print(
        f"WCS status multicast simulator TX -> {args.group}:{args.port} "
        f"topic_id={args.topic_id} cadence_ms={args.cadence_ms} iface={args.iface or 'default'}"
    )
    print("Packet format: 24-byte LCU1 header + compact WcsStatus JSON. Press Ctrl+C to stop.")

    try:
        while True:
            seq = (seq + 1) & 0xFFFFFFFF
            ts = now_ms()
            payload = build_wcs_status_payload(
                seq=seq,
                timestamp_ms=ts,
                topic_id=args.topic_id,
                source=args.source,
                instance=args.instance,
                simulated=bool(args.simulated),
                mode=args.mode,
                start_time=start,
                tracker_profile=args.tracker_profile,
            )
            datagram = encode_datagram(args.topic_id, seq, ts, payload)
            sock.sendto(datagram, (args.group, int(args.port)))

            if args.print_packets:
                header, payload_print = decode_for_print(datagram)
                print(json.dumps({"transport_header": header, "payload": payload_print}, indent=2))
            else:
                print(
                    f"sent seq={seq} bytes={len(datagram)} condition={payload['system']['condition']} "
                    f"pan={payload['axes']['pan']['actual_deg']:.2f} tilt={payload['axes']['tilt']['actual_deg']:.2f}",
                    flush=True,
                )

            if args.once:
                break
            time.sleep(delay)
    except KeyboardInterrupt:
        print("\nStopped.")
    finally:
        sock.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

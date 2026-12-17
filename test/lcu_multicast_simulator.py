#!/usr/bin/env python3
"""
LCU/WCS Drive Multicast Simulator
Sends UDP multicast packets compatible with DRIVE_LCU_WCS_MQTT transport.c
Default group: 239.255.0.1, port: 50100

Run command :
python3 lcu_multicast_simulator.py --group 239.255.0.1 --port 50100

Wire format:
  uint32 magic 'LCU1'  (0x4C435531) big-endian
  uint16 version       (1) big-endian
  uint16 topic_id      FNV-1a16(topic) big-endian
  uint32 seq           per-topic sequence big-endian
  uint64 timestamp_ms  epoch ms big-endian
  uint32 payload_len   JSON byte length big-endian
  payload              compact UTF-8 JSON
"""

import argparse
import json
import math
import socket
import struct
import time
from typing import Dict, Any

MAGIC = 0x4C435531  # 'LCU1'
VERSION = 1
HEADER_STRUCT = struct.Struct("!IHHIQI")  # 4+2+2+4+8+4 = 24 bytes

TOPICS = {
    "drive_command": "servercontroller/drive/command",
    "drive_response": "servercontroller/drive/response",
    "drive_telemetry": "servercontroller/telemetry",
    "app_health": "servercontroller/app/health",
    "heartbeat": "servercontroller/heartbeat",
    "wcs_command_rx": "servercontroller/wcs/command_rx",
    "ack": "servercontroller/ack",
}


def fnv1a16(topic: str) -> int:
    """Same hash logic as transport.c transport_topic_id()."""
    h = 2166136261
    for b in topic.encode("utf-8"):
        h ^= b
        h = (h * 16777619) & 0xFFFFFFFF
    out = ((h >> 16) ^ (h & 0xFFFF)) & 0xFFFF
    return out or 1


class LcuMulticastPublisher:
    def __init__(self, group: str, port: int, iface: str = "", ttl: int = 1, loopback: bool = True, dry_run: bool = False):
        self.group = group
        self.port = port
        self.dry_run = dry_run
        self.seq: Dict[int, int] = {}
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
        self.sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, struct.pack("B", ttl))
        self.sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_LOOP, struct.pack("B", 1 if loopback else 0))
        if iface:
            self.sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(iface))

    def publish(self, topic: str, payload: Dict[str, Any]) -> None:
        topic_id = fnv1a16(topic)
        seq = self.seq.get(topic_id, 0)
        self.seq[topic_id] = seq + 1
        ts_ms = int(time.time() * 1000)
        payload_bytes = json.dumps(payload, separators=(",", ":")).encode("utf-8")
        header = HEADER_STRUCT.pack(MAGIC, VERSION, topic_id, seq, ts_ms, len(payload_bytes))
        packet = header + payload_bytes
        if self.dry_run:
            print(f"DRY topic={topic} topic_id=0x{topic_id:04X} seq={seq} bytes={len(packet)} json={payload_bytes.decode()}")
            return
        self.sock.sendto(packet, (self.group, self.port))
        print(f"sent topic={topic} topic_id=0x{topic_id:04X} seq={seq} json={payload_bytes.decode()}")


def lock_status(pan_locked: bool = False, tilt_locked: bool = False) -> Dict[str, Any]:
    return {
        "connected": True,
        "di_valid": True,
        "pan": {"state": "LOCKED" if pan_locked else "UNLOCKED", "valid": True, "sensor_a": 1 if pan_locked else 0, "sensor_b": 0 if pan_locked else 1},
        "tilt": {"state": "LOCKED" if tilt_locked else "UNLOCKED", "valid": True, "sensor_a": 1 if tilt_locked else 0, "sensor_b": 0 if tilt_locked else 1},
    }


def axis_state(target_deg: float, velocity: float = 20.0) -> Dict[str, Any]:
    return {
        "has_motion_params": True,
        "velocity": velocity,
        "accel": 10.0,
        "decel": 10.0,
        "target_deg": round(target_deg, 3),
        "target_pos": round(target_deg * 100.0, 3),
        "last_update_ms": int(time.monotonic() * 1000) & 0xFFFFFFFF,
    }


def feedback(angle_deg: float) -> Dict[str, Any]:
    angle_centideg = int(round(angle_deg * 100.0))
    return {
        "valid": True,
        "angle_feedback": angle_centideg,
        "angle_feedback_raw": angle_centideg,
        "angle_feedback_register": "POS_DEG",
        "source": "can",
        "io_status": 0,
        "status_raw": 0,
    }


def heartbeat_payload() -> Dict[str, Any]:
    return {"v": 1, "id": "heartbeat", "type": "Event", "name": "Heartbeat", "src": "LCU", "body": {"status": "alive"}, "meta": {}}


def app_health_payload(start_time: float) -> Dict[str, Any]:
    return {"v": 1, "type": "Event", "name": "AppHealth", "src": "lcu", "body": {"uptime_ms": int((time.time() - start_time) * 1000)}, "meta": {}}


def once_payload(axis: int) -> Dict[str, Any]:
    # This exact simple schema is used in telemetry.c send_once_telemetry().
    return {"type": "once", "axis": axis, "version": 1, "revision": 0, "release": 0}


def continuous_payload(axis: int, angle_deg: float, locks: Dict[str, Any]) -> Dict[str, Any]:
    # This exact simple schema is used in telemetry.c send_continuous_telemetry_snapshot().
    return {"type": "continuous", "axis": axis, "angle_feedback": int(round(angle_deg * 100)), "angle_feedback_register": "POS_DEG", "io_status": 0, "lock_status": locks}


def periodic_payload(axis: int, locks: Dict[str, Any]) -> Dict[str, Any]:
    return {
        "v": 1,
        "id": "periodic",
        "type": "Event",
        "name": "TelemetryPeriodic",
        "src": "middleware",
        "body": {
            "axis": axis,
            "drive_connected": True,
            "snapshot_cached": True,
            "fault_raw": 0,
            "fault_bits": {
                "short_circuit": False, "system_ok": True, "rated_current": False, "over_temp": False,
                "over_volt": False, "under_volt": False, "motion_error": False, "drive_disable": False,
                "eeprom_error": False, "commutation_err": False, "lock_rotor": False, "emergency_err": False,
                "command_error": False, "motion_complete": True,
            },
            "lock_status": locks,
        },
        "meta": {},
    }


def dio_payload(di_bits: int, do_bits: int, locks: Dict[str, Any]) -> Dict[str, Any]:
    return {
        "v": 1,
        "id": "dio_continuous",
        "type": "Event",
        "name": "TelemetryDioContinuous",
        "src": "middleware",
        "body": {"dio_connected": True, "di_bits": di_bits & 0xFFFF, "do_bits": do_bits & 0xFFFF, "lock_status": locks},
        "meta": {},
    }


def ack_payload(cmd_id: str, cmd_name: str, pan_deg: float, tilt_deg: float, locks: Dict[str, Any]) -> Dict[str, Any]:
    return {
        "v": 1,
        "id": cmd_id,
        "type": "Reply",
        "name": cmd_name,
        "src": "lcu",
        "body": {
            "result": {"ok": True, "code": "OK", "message": "simulated acknowledgement"},
            "drive_state": {"tilt": axis_state(tilt_deg), "pan": axis_state(pan_deg)},
            "feedback_state": {"tilt": feedback(tilt_deg), "pan": feedback(pan_deg)},
            "lock_status": locks,
        },
        "meta": {},
    }


def command_rx_payload(cmd_id: str, cmd_name: str, axis: str, cmd: int, target_deg: float, velocity: float) -> Dict[str, Any]:
    return {
        "v": 1,
        "type": "Event",
        "name": "WcsCommandReceived",
        "src": "lcu",
        "body": {"id": cmd_id, "name": cmd_name, "axis": axis, "cmd": cmd, "target_deg": target_deg, "target_pos": target_deg * 100.0, "velocity": velocity, "accel": 10.0, "decel": 10.0},
        "meta": {},
    }


def drive_command_payload(cmd_id: str, cmd_name: str, axis: str, cmd: int) -> Dict[str, Any]:
    return {"v": 1, "type": "Event", "name": "DriveCommandIssued", "src": "lcu", "body": {"id": cmd_id, "name": cmd_name, "axis": axis, "cmd": cmd}, "meta": {}}


def drive_response_payload(cmd_id: str, cmd_name: str, axis: str, pan_deg: float, tilt_deg: float, locks: Dict[str, Any]) -> Dict[str, Any]:
    return {
        "v": 1,
        "type": "Event",
        "name": "DriveCommandResult",
        "src": "lcu",
        "body": {
            "id": cmd_id,
            "name": cmd_name,
            "axis": axis,
            "result_code": "OK",
            "drive_state": {"tilt": axis_state(tilt_deg), "pan": axis_state(pan_deg)},
            "feedback_state": {"tilt": feedback(tilt_deg), "pan": feedback(pan_deg)},
            "lock_status": locks,
        },
        "meta": {},
    }


def main() -> None:
    parser = argparse.ArgumentParser(description="LCU/WCS UDP multicast simulator for DRIVE_LCU_WCS_MQTT")
    parser.add_argument("--group", default="239.255.0.1")
    parser.add_argument("--port", type=int, default=50100)
    parser.add_argument("--iface", default="0.0.0.0", help="Local interface IP for multicast. Blank uses OS default.")
    parser.add_argument("--ttl", type=int, default=1)
    parser.add_argument("--loopback", action="store_true", default=True)
    parser.add_argument("--no-loopback", dest="loopback", action="store_false")
    parser.add_argument("--rate-hz", type=float, default=20.0, help="Continuous telemetry rate")
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()

    pub = LcuMulticastPublisher(args.group, args.port, args.iface, args.ttl, args.loopback, args.dry_run)
    start = time.time()
    next_heartbeat = 0.0
    next_health = 0.0
    next_periodic = 0.0
    next_dio = 0.0
    next_ack = 0.0

    print("LCU multicast simulator started")
    print(f"Destination: {args.group}:{args.port} iface={args.iface or '(default)'}")
    print("Topic IDs:")
    for key, topic in TOPICS.items():
        print(f"  {key:16s} {topic:35s} 0x{fnv1a16(topic):04X}")

    # Boot/static telemetry for TILT=1 and PAN=2, matching common Axis_t usage in this project.
    pub.publish(TOPICS["drive_telemetry"], once_payload(axis=1))
    pub.publish(TOPICS["drive_telemetry"], once_payload(axis=2))

    period = 1.0 / max(args.rate_hz, 0.1)
    sample = 0
    while True:
        now = time.time()
        t = now - start
        pan_deg = 30.0 * math.sin(t * 0.35)
        tilt_deg = 12.0 * math.sin(t * 0.55)
        di_bits = 0x0003 if int(t) % 10 < 5 else 0x000C
        do_bits = 0x0000
        locks = lock_status(False, False)

        # Continuous feedback, high-rate: axis 1=TILT, axis 2=PAN.
        pub.publish(TOPICS["drive_telemetry"], continuous_payload(axis=1, angle_deg=tilt_deg, locks=locks))
        pub.publish(TOPICS["drive_telemetry"], continuous_payload(axis=2, angle_deg=pan_deg, locks=locks))

        if now >= next_dio:
            pub.publish(TOPICS["drive_telemetry"], dio_payload(di_bits, do_bits, locks))
            next_dio = now + 0.10

        if now >= next_heartbeat:
            pub.publish(TOPICS["heartbeat"], heartbeat_payload())
            next_heartbeat = now + 1.0

        if now >= next_health:
            pub.publish(TOPICS["app_health"], app_health_payload(start))
            next_health = now + 1.0

        if now >= next_periodic:
            pub.publish(TOPICS["drive_telemetry"], periodic_payload(axis=1, locks=locks))
            pub.publish(TOPICS["drive_telemetry"], periodic_payload(axis=2, locks=locks))
            next_periodic = now + 5.0

        # Simulate command/ack/result events sometimes, because the software also publishes these topics.
        if now >= next_ack:
            cmd_id = f"sim-{sample:06d}"
            cmd_name = "MoveToPositionDeg"
            axis = "PAN"
            cmd_num = 9
            pub.publish(TOPICS["wcs_command_rx"], command_rx_payload(cmd_id, cmd_name, axis, cmd_num, pan_deg, 20.0))
            pub.publish(TOPICS["drive_command"], drive_command_payload(cmd_id, cmd_name, axis, cmd_num))
            pub.publish(TOPICS["drive_response"], drive_response_payload(cmd_id, cmd_name, axis, pan_deg, tilt_deg, locks))
            pub.publish(TOPICS["ack"], ack_payload(cmd_id, cmd_name, pan_deg, tilt_deg, locks))
            next_ack = now + 10.0
            sample += 1

        time.sleep(period)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print("\nSimulator stopped")

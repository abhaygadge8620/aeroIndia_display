#!/usr/bin/env python3
"""
Exact UDP multicast simulator for the uploaded IMU-MULTICAST project.

It sends the same transport format used by transport_mcast.c:
  UMC1 binary header + topic bytes + JSON payload bytes

Default multicast config from config.ini:
  group: 239.255.0.20
  port : 50020
  root : IMU

GPS_PARA also carries cog_deg / sog_kn, the course and speed over ground the
Main Display (Python and C) reads for its NAV section.

It publishes the same JSON message topics used by main.c / imu_interface.c:
  IMU/NAV_PARA1
  IMU/NAV_PARA2
  IMU/SENS_PARA
  IMU/GPS_PARA
  IMU/PURE_INS

Run:
  python imu_exact_multicast_simulator.py
  python imu_exact_multicast_simulator.py --iface 169.254.214.172
  python imu_exact_multicast_simulator.py --rate 10 --loopback
"""

from __future__ import annotations

import argparse
import json
import math
import random
import socket
import struct
import time
from dataclasses import dataclass
from datetime import datetime, timezone
from typing import Dict, Tuple

UMC_MAGIC = 0x554D4331  # ASCII: UMC1
UMC_VERSION = 1
UMC_HEADER_LEN_FIXED = 26  # uint32 + uint8 + uint8 + uint16 + uint16 + uint32 + uint64 + uint32

EARTH_RADIUS_M = 6378137.0
KNOTS_TO_MPS = 0.514444
DEG_TO_RAD = math.pi / 180.0
RAD_TO_DEG = 180.0 / math.pi


@dataclass(frozen=True)
class MotionProfile:
    roll_amp_deg: float = 4.5
    pitch_amp_deg: float = 2.2
    yaw_amp_deg: float = 3.0
    roll_period_s: float = 11.0
    pitch_period_s: float = 14.0
    yaw_period_s: float = 19.0
    heave_amp_m: float = 0.65
    surge_amp_mps: float = 0.20
    sway_amp_mps: float = 0.15
    accel_amp_mps2: float = 0.18
    base_sog_kn: float = 11.5


class UMC1Publisher:
    def __init__(self, group: str, port: int, ttl: int = 1, iface: str = "", loopback: bool = True) -> None:
        self.group = group
        self.port = port
        self.seq = 0
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
        self.sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, struct.pack("B", ttl))
        self.sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_LOOP, struct.pack("B", 1 if loopback else 0))
        if iface:
            self.sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(iface))

    def publish_json(self, full_topic: str, payload: dict) -> None:
        topic_b = full_topic.encode("utf-8")
        payload_b = json.dumps(payload, separators=(",", ":")).encode("utf-8")
        self.seq += 1
        unix_ms = int(time.time() * 1000)
        header_len = UMC_HEADER_LEN_FIXED + len(topic_b)

        # transport_mcast.c umc_header_t, network byte order / big-endian
        header = struct.pack(
            "!IBBHHIQI",
            UMC_MAGIC,          # magic_be
            UMC_VERSION,        # version
            0,                  # flags
            header_len,         # header_len_be
            len(topic_b),       # topic_len_be
            len(payload_b),     # payload_len_be
            unix_ms,            # unix_ms_be
            self.seq,           # seq_be
        )
        self.sock.sendto(header + topic_b + payload_b, (self.group, self.port))

    def close(self) -> None:
        self.sock.close()


def time_parts() -> Dict[str, object]:
    epoch = time.time()
    epoch_s = int(epoch)
    usec = int((epoch - epoch_s) * 1_000_000)
    dt = datetime.fromtimestamp(epoch_s + (usec / 1_000_000.0), tz=timezone.utc)
    iso = dt.strftime("%Y-%m-%dT%H:%M:%S.") + f"{usec:06d}Z"
    return {
        "epoch": epoch_s,
        "usec": usec,
        "iso": iso,
        "date": dt.strftime("%Y-%m-%d"),
        "time": dt.strftime("%H:%M:%S.") + f"{usec:06d}",
    }


def norm360(angle: float) -> float:
    return angle % 360.0


def clamp(value: float, lo: float, hi: float) -> float:
    return max(lo, min(hi, value))


def wave(t: float, amplitude: float, period_s: float, phase: float) -> Tuple[float, float]:
    omega = (2.0 * math.pi) / period_s
    value = amplitude * math.sin((omega * t) + phase)
    derivative = amplitude * omega * math.cos((omega * t) + phase)
    return value, derivative


def jitter(value: float, pct: float, floor: float = 0.0) -> float:
    span = max(abs(value), floor) * (pct / 100.0)
    return value + random.uniform(-span, span)


def euler_to_quaternion(roll_deg: float, pitch_deg: float, yaw_deg: float) -> Tuple[float, float, float, float]:
    cr = math.cos(math.radians(roll_deg) * 0.5)
    sr = math.sin(math.radians(roll_deg) * 0.5)
    cp = math.cos(math.radians(pitch_deg) * 0.5)
    sp = math.sin(math.radians(pitch_deg) * 0.5)
    cy = math.cos(math.radians(yaw_deg) * 0.5)
    sy = math.sin(math.radians(yaw_deg) * 0.5)
    return (
        cr * cp * cy + sr * sp * sy,
        sr * cp * cy - cr * sp * sy,
        cr * sp * cy + sr * cp * sy,
        cr * cp * sy - sr * sp * cy,
    )


def make_payloads(t: float, lat: float, lon: float, alt: float, base_cog: float, base_sog_kn: float, jitter_pct: float) -> Tuple[Dict[str, dict], float, float, float, float, float]:
    p = MotionProfile(base_sog_kn=base_sog_kn)

    roll, roll_rate = wave(t, p.roll_amp_deg, p.roll_period_s, 0.2)
    pitch, pitch_rate = wave(t, p.pitch_amp_deg, p.pitch_period_s, 1.1)
    yaw_exc, yaw_rate = wave(t, p.yaw_amp_deg, p.yaw_period_s, 0.6)
    heave, heave_rate = wave(t, p.heave_amp_m, max(p.pitch_period_s, 1.0), 0.8)
    surge, _surge_rate = wave(t, p.surge_amp_mps, p.roll_period_s, 0.4)
    sway, _sway_rate = wave(t, p.sway_amp_mps, p.pitch_period_s, 0.9)

    roll = jitter(roll, jitter_pct, 0.15)
    pitch = jitter(pitch, jitter_pct, 0.15)
    heading = norm360(jitter(base_cog + yaw_exc, jitter_pct, 0.25))
    cog_deg = norm360(jitter(base_cog + yaw_exc * 0.7 + sway * 6.0, jitter_pct, 0.25))
    sog_kn = max(0.0, jitter(base_sog_kn + surge * 1.8, jitter_pct, 0.1))
    sog_mps = sog_kn * KNOTS_TO_MPS

    vn = sog_mps * math.cos(math.radians(cog_deg))
    ve = sog_mps * math.sin(math.radians(cog_deg))
    vd = -heave_rate
    current_alt = alt + heave

    q0, q1, q2, q3 = euler_to_quaternion(roll, pitch, heading)
    ts = time_parts()

    # Strings match publish_*_json() output style after C status decoding.
    ins_status = "POS:GNSS|ATT:INER|HDG:GNSS|VEL:GNSS|ALT:GNSS"
    hw_status = "OK"
    gps_status = 0x00000033

    ang_x = jitter(roll_rate, jitter_pct, 0.02)
    ang_y = jitter(pitch_rate, jitter_pct, 0.02)
    ang_z = jitter(yaw_rate, jitter_pct, 0.02)
    acc_x = jitter(p.accel_amp_mps2 * math.sin((2.0 * math.pi * t) / p.roll_period_s), jitter_pct, 0.03)
    acc_y = jitter(p.accel_amp_mps2 * 0.7 * math.cos((2.0 * math.pi * t) / p.pitch_period_s), jitter_pct, 0.03)
    acc_z = jitter(9.81 + p.accel_amp_mps2 * 0.5 * math.sin((2.0 * math.pi * t) / p.yaw_period_s), jitter_pct, 0.05)

    # EXACT JSON shapes used in imu_interface.c publish_*_json().
    nav_para1 = {
        "t": ts,
        "ins": ins_status,
        "hw": hw_status,
        "euler_deg": [round(roll, 6), round(pitch, 6), round(heading, 6)],
        "vned": [round(vn, 3), round(ve, 3), round(vd, 3)],
        "wgs84": {"lat": round(lat, 8), "lon": round(lon, 8), "alt": round(current_alt, 3)},
    }

    nav_para2 = {
        "t": ts,
        "ins": ins_status,
        "hw": hw_status,
        "q": [round(q0, 6), round(q1, 6), round(q2, 6), round(q3, 6)],
        "v": [round(jitter(surge, jitter_pct, 0.02), 6), round(jitter(sway, jitter_pct, 0.02), 6), round(jitter(heave_rate, jitter_pct, 0.02), 6)],
        "ecef": [round(vn * 100.0, 3), round(ve * 100.0, 3), round(EARTH_RADIUS_M + current_alt, 3)],
    }

    sens_para = {
        "t": ts,
        "temp": round(jitter(43.0, jitter_pct, 0.1), 3),
        "ang_dps": [round(ang_x, 6), round(ang_y, 6), round(ang_z, 6)],
        "acc_mps2": [round(acc_x, 6), round(acc_y, 6), round(acc_z, 6)],
        "mag_mg": [round(jitter(312.0, jitter_pct, 1.0), 3), round(jitter(44.0, jitter_pct, 1.0), 3), round(jitter(-128.0, jitter_pct, 1.0), 3)],
        "euler_rate_dps": [round(ang_x, 6), round(ang_y, 6), round(ang_z, 6)],
        "baro": {"p_pa": round(jitter(101325.0 - (current_alt * 12.0), jitter_pct, 2.0), 2), "t_c": round(jitter(38.0, jitter_pct, 0.1), 3), "alt_m": round(current_alt, 3)},
    }

    gps_para = {
        "t": ts,
        "wgs84": {"lat": round(lat, 8), "lon": round(lon, 8), "alt": round(current_alt, 3)},
        "undulation_m": round(jitter(24.5, jitter_pct, 0.05), 3),
        "dop": {"pdop": round(jitter(1.2, jitter_pct, 0.02), 3), "hdop": round(jitter(0.8, jitter_pct, 0.02), 3), "gdop": round(jitter(1.6, jitter_pct, 0.02), 3)},
        "status": gps_status,
        # Course / speed over ground read by the display ([imu_hud] NAV rows
        # gps_para.cog_deg / gps_para.sog_kn, and the receiver's cog/sog keys).
        "cog_deg": round(cog_deg, 3),
        "sog_kn": round(sog_kn, 3),
    }

    pure_ins = {
        "t": ts,
        "ins": ins_status,
        "hw": hw_status,
        "angles_deg": [round(roll, 6), round(pitch, 6), round(heading, 6)],
        "angles_rad": [round(roll * DEG_TO_RAD, 6), round(pitch * DEG_TO_RAD, 6), round(heading * DEG_TO_RAD, 6)],
        "vel_mps": [round(vn, 6), round(ve, 6), round(vd, 6)],
        "pos_m": [round(lat * 111320.0, 3), round(lon * 111320.0 * math.cos(math.radians(lat)), 3), round(current_alt, 3)],
    }

    return {
        "NAV_PARA1": nav_para1,
        "NAV_PARA2": nav_para2,
        "SENS_PARA": sens_para,
        "GPS_PARA": gps_para,
        "PURE_INS": pure_ins,
    }, vn, ve, current_alt, roll, pitch


def main() -> int:
    parser = argparse.ArgumentParser(description="Exact IMU-MULTICAST UMC1 JSON simulator")
    parser.add_argument("--group", default="239.255.0.20", help="Multicast group")
    parser.add_argument("--port", type=int, default=50020, help="Multicast port")
    parser.add_argument("--root", default="IMU", help="Root topic")
    parser.add_argument("--iface", default="0.0.0.0",
                        help="Local interface IPv4; empty string uses the OS default")
    parser.add_argument("--ttl", type=int, default=1)
    parser.add_argument("--loopback", dest="loopback", action="store_true", default=True,
                        help="Enable same-PC multicast reception (default)")
    parser.add_argument("--no-loopback", dest="loopback", action="store_false",
                        help="Disable loopback when sending only to external hardware")
    parser.add_argument("--rate", type=float, default=10.0, help="Message set rate Hz. One set = all 5 IMU topics")
    parser.add_argument("--lat", type=float, default=12.971598)
    parser.add_argument("--lon", type=float, default=77.594566)
    parser.add_argument("--alt", type=float, default=8.0)
    parser.add_argument("--heading", type=float, default=90.0)
    parser.add_argument("--sog-kn", type=float, default=11.5)
    parser.add_argument("--jitter", type=float, default=3.0, help="Random jitter percent")
    args = parser.parse_args()

    pub = UMC1Publisher(args.group, args.port, args.ttl, args.iface, args.loopback)
    interval = 1.0 / max(args.rate, 0.1)
    lat, lon, base_alt = args.lat, args.lon, args.alt
    start = time.monotonic()

    print(f"Sending UMC1 IMU multicast to {args.group}:{args.port} root={args.root} rate={args.rate}Hz")
    print("Topics: NAV_PARA1, NAV_PARA2, SENS_PARA, GPS_PARA, PURE_INS")
    print("Press Ctrl+C to stop.\n")

    try:
        while True:
            t = time.monotonic() - start
            payloads, vn, ve, current_alt, roll, pitch = make_payloads(
                t, lat, lon, base_alt, args.heading, args.sog_kn, args.jitter
            )

            # Update WGS84 position for the next cycle.
            lat += (vn / EARTH_RADIUS_M) * RAD_TO_DEG * interval
            lon_denom = EARTH_RADIUS_M * max(math.cos(math.radians(lat)), 0.01)
            lon = ((lon + ((ve / lon_denom) * RAD_TO_DEG * interval) + 180.0) % 360.0) - 180.0
            lat = clamp(lat, -89.999999, 89.999999)

            for leaf in ("NAV_PARA1", "NAV_PARA2", "SENS_PARA", "GPS_PARA", "PURE_INS"):
                pub.publish_json(f"{args.root}/{leaf}", payloads[leaf])

            heading = payloads["NAV_PARA1"]["euler_deg"][2]
            print(
                f"seq={pub.seq:08d} lat={lat:.8f} lon={lon:.8f} alt={current_alt:.2f} "
                f"roll={roll:.3f} pitch={pitch:.3f} heading={heading:.3f}",
                end="\r",
                flush=True,
            )
            time.sleep(interval)
    except KeyboardInterrupt:
        print("\nStopped.")
    finally:
        pub.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""
Panel I/O multicast simulator for MainDisplayCpp.

Author: Abhay Gadge
Reserved for Scropion Advanced System

Publishes compact JSON to 239.255.2.3:50103 using the buttons, switches,
and knobs schema decoded by PanelIoController (Python modules/panel_io.py and
C src/panel_io.c), which only accept channel "button_led" with type
"button_led_snapshot".  Input names are the JSON keys: SKR reads
TARGET_SPEED_FAST/SLOW, CHASE_HEAD/TAIL and HEAT_FILTER_ON; the launch pill
reads LAUNCH_KEY_EN (ARMD/SAFE).
"""

from __future__ import annotations

import argparse
import json
import random
import socket
import struct
import time


class PanelPublisher:
    def __init__(self, group: str, port: int, iface: str, ttl: int, loopback: bool) -> None:
        self.destination = (group, port)
        self.socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
        self.socket.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, struct.pack("B", ttl))
        self.socket.setsockopt(
            socket.IPPROTO_IP, socket.IP_MULTICAST_LOOP, struct.pack("B", 1 if loopback else 0)
        )
        if iface:
            self.socket.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(iface))

    def publish(self, payload: dict) -> None:
        self.socket.sendto(
            json.dumps(payload, separators=(",", ":")).encode("utf-8"), self.destination
        )

    def close(self) -> None:
        self.socket.close()


def element(identifier: int, value: int) -> dict:
    return {"id": identifier, "value": value}


def main() -> int:
    parser = argparse.ArgumentParser(description="MainDisplayCpp panel I/O simulator")
    parser.add_argument("--group", default="239.255.2.3")
    parser.add_argument("--port", type=int, default=50103)
    parser.add_argument("--rate", type=float, default=10.0, help="Packets per second")
    parser.add_argument("--iface", default="0.0.0.0",
                        help="Local interface IPv4; empty string uses the OS default")
    parser.add_argument("--ttl", type=int, default=1)
    parser.add_argument("--no-loopback", action="store_true", help="Disable same-PC reception")
    parser.add_argument("--seed", type=int, default=None)
    args = parser.parse_args()

    if args.seed is not None:
        random.seed(args.seed)
    publisher = PanelPublisher(
        args.group, args.port, args.iface, max(0, min(255, args.ttl)), not args.no_loopback
    )
    interval = 1.0 / max(1.0, args.rate)
    sequence = 0
    speed = "OFF"
    chase = "OFF"
    heat_filter = False
    combat = False
    launch_key = False
    brightness = 50
    contrast = 50
    drop_until = 0.0
    next_state_change = 0.0
    next_drop = time.monotonic() + random.uniform(6.0, 12.0)

    print(f"Sending panel I/O to {args.group}:{args.port} at {args.rate:.1f} Hz")
    print("Format: compact UTF-8 JSON button_led_snapshot with buttons, switches, and knobs")
    print("Press Ctrl+C to stop.\n")

    try:
        while True:
            now = time.monotonic()
            if now >= next_state_change:
                speed = random.choice(("OFF", "SLOW", "FAST"))
                chase = random.choice(("OFF", "HEAD", "TAIL"))
                heat_filter = random.choice((False, True))
                combat = random.choice((False, True))
                launch_key = random.choice((False, True))
                brightness = random.randint(20, 90)
                contrast = random.randint(20, 90)
                next_state_change = now + random.uniform(2.0, 5.0)
            if now >= next_drop:
                drop_until = now + 0.30
                next_drop = now + random.uniform(6.0, 12.0)
            drop = now < drop_until

            buttons = {
                "DROP": element(5, int(drop)),
                "RESET": element(6, 0),
            }
            switches = {
                "TARGET_SPEED_FAST": element(10, int(speed == "FAST")),
                "TARGET_SPEED_SLOW": element(11, int(speed == "SLOW")),
                "CHASE_HEAD": element(12, int(chase == "HEAD")),
                "CHASE_TAIL": element(13, int(chase == "TAIL")),
                "HEAT_FILTER_ON": element(14, int(heat_filter)),
                "COMBAT": element(15, int(combat)),
                "LAUNCH_KEY_EN": element(16, int(launch_key)),
            }
            knobs = {
                "BRIGHTNESS": element(20, brightness),
                "CONTRAST": element(21, contrast),
            }
            sequence += 1
            payload = {
                "channel": "button_led",
                "type": "button_led_snapshot",
                "source": "panel_io_simulator",
                "seq": sequence,
                "timestamp_ms": int(time.time() * 1000),
                "buttons": buttons,
                "switches": switches,
                "knobs": knobs,
            }
            publisher.publish(payload)
            print(
                f"seq={sequence:08d} speed={speed:4s} chase={chase:4s} "
                f"heat={int(heat_filter)} combat={int(combat)} armed={int(launch_key)} "
                f"drop={int(drop)} bright={brightness:02d} contrast={contrast:02d}",
                end="\r",
                flush=True,
            )
            time.sleep(interval)
    except KeyboardInterrupt:
        print("\nStopped.")
    finally:
        publisher.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

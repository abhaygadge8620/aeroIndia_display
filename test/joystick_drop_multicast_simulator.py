#!/usr/bin/env python3
"""
Joystick/drop multicast simulator for MainDisplayCpp.

Author: Abhay Gadge
Reserved for Scropion Advanced System

Publishes compact JSON to 239.255.2.2:50101. Buttons 3, 4, 5 and 6 switch
on and off together every 5 seconds (--toggle-buttons / --toggle-sec).
"""

from __future__ import annotations

import argparse
import json
import socket
import struct
import time


class JoystickPublisher:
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


def main() -> int:
    parser = argparse.ArgumentParser(description="MainDisplayCpp joystick drop simulator")
    parser.add_argument("--group", default="239.255.2.2")
    parser.add_argument("--port", type=int, default=50101)
    parser.add_argument("--rate", type=float, default=20.0, help="Packets per second")
    parser.add_argument("--iface", default="0.0.0.0",
                        help="Local interface IPv4; empty string uses the OS default")
    parser.add_argument("--ttl", type=int, default=1)
    parser.add_argument("--no-loopback", action="store_true", help="Disable same-PC reception")
    parser.add_argument("--buttons", type=int, default=8, help="Total simulated buttons")
    parser.add_argument("--toggle-buttons", default="3,4,5,6",
                        help="Comma-separated buttons switched on/off together")
    parser.add_argument("--toggle-sec", type=float, default=5.0,
                        help="Seconds between each on/off change")
    args = parser.parse_args()

    try:
        toggle_buttons = sorted({int(item) for item in args.toggle_buttons.split(",") if item.strip()})
    except ValueError:
        parser.error("--toggle-buttons must be comma-separated integers, e.g. 3,4,5,6")
    if args.buttons <= 0 or any(index < 0 for index in toggle_buttons):
        parser.error("buttons must be positive and toggle buttons non-negative")

    publisher = JoystickPublisher(
        args.group, args.port, args.iface, max(0, min(255, args.ttl)), not args.no_loopback
    )
    interval = 1.0 / max(1.0, args.rate)
    toggle_seconds = max(0.1, args.toggle_sec)
    sequence = 0
    pressed = False
    next_toggle = time.monotonic() + toggle_seconds
    button_count = max([args.buttons] + [index + 1 for index in toggle_buttons])
    toggle_names = ",".join(str(index) for index in toggle_buttons)

    print(f"Sending joystick input to {args.group}:{args.port} at {args.rate:.1f} Hz")
    print(f"Buttons {toggle_names} switch on/off every {toggle_seconds:.1f} s")
    print("Format: compact UTF-8 JSON with a buttons object")
    print("Press Ctrl+C to stop.\n")

    try:
        while True:
            now = time.monotonic()
            if now >= next_toggle:
                pressed = not pressed
                next_toggle += toggle_seconds
            buttons = {f"button_{index}": 0 for index in range(button_count)}
            for index in toggle_buttons:
                buttons[f"button_{index}"] = 1 if pressed else 0

            sequence += 1
            payload = {
                "type": "joystick",
                "source": "joystick_drop_simulator",
                "seq": sequence,
                "timestamp_ms": int(time.time() * 1000),
                "buttons": buttons,
            }
            publisher.publish(payload)
            print(
                f"seq={sequence:08d} buttons {toggle_names}={'ON ' if pressed else 'OFF'} "
                f"next_change_in={max(0.0, next_toggle - now):4.1f}s",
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

#!/usr/bin/env python3
"""
CCE/launcher status multicast simulator for Main Display.

Author: Abhay Gadge
Reserved for Scropion Advanced System

Publishes compact JSON to 239.255.0.8:50108 in the CCE state snapshot schema
read by the Python display (modules/multicast_telemetry.py
CceStatusMulticastReceiver) and the C display (src/multicast_telemetry.c
mt_cce_*):

    body.event                         "state_snapshot"
    body.cce.availability.tier1|tier2  {left|right: {bcus, articles}, stations: {slot: state}}
    body.cce.selected_article_location article slot, e.g. "M1.1"
    body.cce.selected_article_status   NONE | AVL | ACTIVE | MISFIRE
    body.cce.article_available / article_active / article_ready / bcu_available / bcu_request
    body.fcs.requested_mode / confirmed_mode   STANDBY | COMBAT

Article slots follow the display's ARTICLE_SLOT_LAYOUT:
    tier1 (First):  left M1.4 (outer), M1.2 (inner)  right M1.1 (inner), M1.3 (outer)
    tier2 (Second): left M2.4 (outer), M2.2 (inner)  right M2.1 (inner), M2.3 (outer)

The animated scenario drives every HUD state: slots load (NONE -> AVL), a launch
holds bcu_request on an AVL slot and then releases it while that slot goes
ACTIVE (this starts the display's 27 s BCU Life timer), slots misfire and clear,
BCU counts change, and FCS requests COMBAT before confirming it.
"""

from __future__ import annotations

import argparse
import json
import random
import socket
import struct
import time


TIERS = {
    "tier1": {"left": ("M1.4", "M1.2"), "right": ("M1.1", "M1.3")},
    "tier2": {"left": ("M2.4", "M2.2"), "right": ("M2.1", "M2.3")},
}
SLOTS = [slot for sides in TIERS.values() for side in sides.values() for slot in side]
STATES = ("NONE", "AVL", "ACTIVE", "MISFIRE")


class CcePublisher:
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
        packet = json.dumps(payload, separators=(",", ":")).encode("utf-8")
        self.socket.sendto(packet, self.destination)

    def close(self) -> None:
        self.socket.close()


class CceScenario:
    """Launcher state that changes the way the display expects to see it."""

    def __init__(self, static: bool) -> None:
        self.stations = {slot: "NONE" for slot in SLOTS}
        self.bcus = {(tier, side): 0 for tier in TIERS for side in ("left", "right")}
        self.selected = "NONE"
        self.bcu_request = False
        self.fcs_requested = "STANDBY"
        self.fcs_confirmed = "STANDBY"
        self.launch_slot: str | None = None
        self.launch_release_at = 0.0
        self.next_change = 0.0
        if static:
            # One of every state, for checking the HUD colours.
            self.stations.update({"M1.4": "AVL", "M1.2": "MISFIRE", "M1.1": "ACTIVE",
                                  "M2.2": "AVL", "M2.3": "ACTIVE"})
            self.bcus.update({("tier1", "left"): 3, ("tier1", "right"): 1,
                              ("tier2", "left"): 2, ("tier2", "right"): 4})
            self.selected = "M1.1"
        else:
            for slot in random.sample(SLOTS, 5):
                self.stations[slot] = "AVL"
            for key in self.bcus:
                self.bcus[key] = random.randint(1, 4)

    def step(self, now: float) -> None:
        if self.launch_slot is not None:
            if now >= self.launch_release_at:
                # Release the BCU request while the slot goes AVL -> ACTIVE.
                self.stations[self.launch_slot] = "ACTIVE"
                self.selected = self.launch_slot
                self.bcu_request = False
                self.launch_slot = None
                self.next_change = now + random.uniform(3.0, 5.0)
            return
        if now < self.next_change:
            return
        self.next_change = now + random.uniform(2.0, 4.0)
        if self.fcs_requested != self.fcs_confirmed:
            self.fcs_confirmed = self.fcs_requested
        # Loads and clears outweigh launches so slots keep cycling through AVL.
        event = random.choice(("launch", "launch", "load", "load", "load",
                               "clear", "clear", "clear", "misfire", "bcus", "fcs"))
        available = [slot for slot, state in self.stations.items() if state == "AVL"]
        empty = [slot for slot, state in self.stations.items() if state == "NONE"]
        done = [slot for slot, state in self.stations.items() if state in ("ACTIVE", "MISFIRE")]
        if event == "launch" and available:
            self.launch_slot = random.choice(available)
            self.selected = self.launch_slot
            self.bcu_request = True
            self.launch_release_at = now + random.uniform(1.5, 3.0)
        elif event == "misfire" and available:
            self.selected = random.choice(available)
            self.stations[self.selected] = "MISFIRE"
        elif event == "clear" and done:
            self.stations[random.choice(done)] = "NONE"
        elif event == "fcs":
            self.fcs_requested = "STANDBY" if self.fcs_requested == "COMBAT" else "COMBAT"
        elif event == "bcus":
            key = random.choice(list(self.bcus))
            self.bcus[key] = max(0, min(4, self.bcus[key] + random.choice((-1, 1))))
        elif empty:
            self.stations[random.choice(empty)] = "AVL"

    def selected_status(self) -> str:
        return self.stations.get(self.selected, "NONE")

    def payload(self, sequence: int) -> dict:
        availability = {}
        for tier, sides in TIERS.items():
            entry = {"stations": {slot: self.stations[slot] for side in sides.values() for slot in side}}
            for side, slots in sides.items():
                entry[side] = {
                    "bcus": self.bcus[(tier, side)],
                    "articles": sum(1 for slot in slots if self.stations[slot] != "NONE"),
                }
            availability[tier] = entry
        status = self.selected_status()
        cce = {
            "availability": availability,
            "selected_article_location": self.selected,
            "selected_article_status": status,
            "article_available": status in ("AVL", "ACTIVE"),
            "article_active": status == "ACTIVE",
            "article_ready": status == "AVL" and self.bcu_request,
            "bcu_available": any(count > 0 for count in self.bcus.values()),
            "bcu_request": self.bcu_request,
        }
        return {
            "v": 1,
            "id": f"cce-status-{sequence}",
            "type": "Event",
            "name": "CceStatus",
            "src": "cce_status_simulator",
            "body": {
                "event": "state_snapshot",
                "cce": cce,
                "fcs": {"requested_mode": self.fcs_requested, "confirmed_mode": self.fcs_confirmed},
            },
            "meta": {"seq": sequence, "timestamp_ms": int(time.time() * 1000)},
        }

    def summary(self) -> str:
        short = {"NONE": "-", "AVL": "A", "ACTIVE": "X", "MISFIRE": "M"}
        tiers = " ".join(
            f"{tier[-1]}:" + "".join(short[self.stations[slot]] for side in sides.values() for slot in side)
            for tier, sides in TIERS.items()
        )
        bcus = "".join(str(count) for count in self.bcus.values())
        return (f"sel={self.selected:4s}/{self.selected_status():7s} bcu_req={int(self.bcu_request)} "
                f"fcs={self.fcs_requested[:3]}/{self.fcs_confirmed[:3]} {tiers} bcus={bcus}")


def main() -> int:
    parser = argparse.ArgumentParser(description="Main Display CCE status simulator")
    parser.add_argument("--group", default="239.255.0.8")
    parser.add_argument("--port", type=int, default=50108)
    parser.add_argument("--rate", type=float, default=2.0, help="Packets per second")
    parser.add_argument("--iface", default="0.0.0.0",
                        help="Local interface IPv4; empty string uses the OS default")
    parser.add_argument("--ttl", type=int, default=1)
    parser.add_argument("--no-loopback", action="store_true", help="Disable same-PC reception")
    parser.add_argument("--seed", type=int, default=None)
    parser.add_argument("--static", action="store_true",
                        help="Fixed state with one slot in every state (no animation)")
    parser.add_argument("--print-json", action="store_true", help="Print every JSON payload")
    args = parser.parse_args()

    if args.seed is not None:
        random.seed(args.seed)
    publisher = CcePublisher(
        args.group, args.port, args.iface, max(0, min(255, args.ttl)), not args.no_loopback
    )
    interval = 1.0 / max(0.1, args.rate)
    scenario = CceScenario(static=args.static)
    sequence = 0

    print(f"Sending CCE status to {args.group}:{args.port} at {args.rate:.1f} Hz")
    print("Format: compact UTF-8 JSON, body.event=state_snapshot with body.cce and body.fcs")
    print("Slots: 1:M1.4 M1.2 M1.1 M1.3  2:M2.4 M2.2 M2.1 M2.3  (- NONE, A AVL, X ACTIVE, M MISFIRE)")
    print("Press Ctrl+C to stop.\n")

    try:
        while True:
            if not args.static:
                scenario.step(time.monotonic())
            sequence += 1
            payload = scenario.payload(sequence)
            publisher.publish(payload)
            if args.print_json:
                print(json.dumps(payload, separators=(",", ":")))
            else:
                print(f"seq={sequence:08d} {scenario.summary()}", end="\r", flush=True)
            time.sleep(interval)
    except KeyboardInterrupt:
        print("\nStopped.")
    finally:
        publisher.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

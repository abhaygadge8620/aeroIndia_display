#!/usr/bin/env python3
"""Synthetic sensor feeds for integration tests of the diagnostic services.

Sends read-only telemetry in the formats the receivers parse:
  * camera / IMU / drive / panel JSON over UDP multicast (groups from the ini)
  * ADS-B BaseStation (SBS-1) lines over UDP
  * radar JSON served over HTTP on the configured host:port/path

Only standard-library modules are used.  Values are synthetic; nothing here
models or commands any real equipment.

  python3 synthetic_sensors.py --config tests/integration/synthetic.ini --duration 30
"""
import argparse
import configparser
import http.server
import json
import math
import socket
import threading
import time


def read_config(path):
    parser = configparser.ConfigParser(inline_comment_prefixes=("#", ";"), strict=False)
    parser.optionxform = str.lower
    with open(path, encoding="utf-8") as handle:
        parser.read_file(handle)
    return parser


def multicast_sender(iface):
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
    sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, 1)
    sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_LOOP, 1)
    if iface:
        sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(iface))
    return sock


class RadarHandler(http.server.BaseHTTPRequestHandler):
    started = time.time()
    origin = (12.97, 77.59)

    def do_GET(self):  # noqa: N802 (http.server API)
        t = time.time() - self.started
        lat0, lon0 = self.origin
        tracks = []
        for index in range(3):
            angle = t * 0.05 + index * 2.0
            tracks.append({
                "drone_id": f"R{index + 1}",
                "target_name": f"SYN-{index + 1}",
                "target_type": "synthetic",
                "received_data_timestamp": int(time.time() * 1000),
                "position": {
                    "latitude": lat0 + 0.02 * math.cos(angle) * (index + 1),
                    "longitude": lon0 + 0.02 * math.sin(angle) * (index + 1),
                    "altitude": 120 + 40 * index,
                },
            })
        body = json.dumps({"tracks": tracks}).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass


def sbs_line(icao, callsign, lat, lon, alt_ft, msg_type=3):
    now = time.gmtime()
    date = time.strftime("%Y/%m/%d", now)
    clock = time.strftime("%H:%M:%S.000", now)
    fields = ["MSG", str(msg_type), "1", "1", icao, "1", date, clock, date, clock,
              callsign if msg_type == 1 else "", "" if msg_type == 1 else str(int(alt_ft)),
              "", "", "" if msg_type == 1 else f"{lat:.5f}", "" if msg_type == 1 else f"{lon:.5f}",
              "", "", "", "", "", "0"]
    return ",".join(fields)


def main():
    arguments = argparse.ArgumentParser(description=__doc__)
    arguments.add_argument("--config", required=True)
    arguments.add_argument("--duration", type=float, default=30.0)
    arguments.add_argument("--rate", type=float, default=20.0, help="telemetry Hz")
    arguments.add_argument("--no-radar", action="store_true")
    options = arguments.parse_args()
    config = read_config(options.config)

    def endpoint(section):
        return (config[section]["group_ip"].strip(), int(config[section]["port"]),
                config[section].get("iface", "").strip())

    cam, imu, drive, panel = (endpoint(name) for name in
                              ("camera_telemetry", "imu_telemetry", "drive_telemetry", "panel_io"))
    sender = multicast_sender(cam[2])
    adsb_port = int(config["adsb"]["udp_port"])
    adsb_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

    try:
        center = (float(config["nav_override"]["lat"]), float(config["nav_override"]["lon"]))
    except (KeyError, ValueError):
        center = RadarHandler.origin
    RadarHandler.origin = center

    server = None
    if not options.no_radar and config["radar"].get("enabled", "false").strip().lower() == "true":
        host = config["radar"]["host"].strip()
        port = int(config["radar"]["port"])
        server = http.server.ThreadingHTTPServer((host, port), RadarHandler)
        threading.Thread(target=server.serve_forever, daemon=True).start()

    started = time.time()
    period = 1.0 / max(1.0, options.rate)
    tick = 0
    while time.time() - started < options.duration:
        t = time.time() - started
        pan = 30.0 * math.sin(t * 0.2)
        tilt = 5.0 * math.sin(t * 0.3)
        sender.sendto(json.dumps({
            "type": "tracker_telemetry", "seq": tick, "camera_id": 1,
            "pan_deg": round(pan, 3), "tilt_deg": round(tilt, 3), "lrf_range": 850.0 + t,
            "day_fov_deg": 3.25, "low_light_fov_deg": 7.5, "thermal_fov_deg": 12.5,
        }).encode(), (cam[0], cam[1]))
        sender.sendto(json.dumps({"topic": "ins/nav_para1", "body": {
            "euler_deg": [1.5 * math.sin(t), -2.0 + 0.5 * math.cos(t), (t * 3.0) % 360.0],
            "wgs84": {"lat": center[0], "lon": center[1], "alt_m": 6.0}}}).encode(), (imu[0], imu[1]))
        sender.sendto(json.dumps({"topic": "nav/gps_para", "body": {
            "wgs84": {"lat": center[0], "lon": center[1], "alt_m": 6.0},
            "cog_deg": 45.0, "sog_kn": 0.0}}).encode(), (imu[0], imu[1]))
        sender.sendto(json.dumps({"type": "continuous", "axis": 2,
                                  "angle_feedback": int(pan * 100)}).encode(), (drive[0], drive[1]))
        sender.sendto(json.dumps({"type": "continuous", "axis": 1,
                                  "angle_feedback": int(tilt * 100)}).encode(), (drive[0], drive[1]))
        if tick % 5 == 0:
            sender.sendto(json.dumps({
                "channel": "button_led", "type": "button_led_snapshot",
                "buttons": {"Menu": {"id": 1, "value": int(t) % 2}, "Select": {"id": 2, "value": 0}},
                "switches": {"Mode": {"id": 10, "value": 1}},
                "knobs": {"Brightness": {"id": 20, "value": 50}},
            }).encode(), (panel[0], panel[1]))
        if tick % 10 == 0:
            lines = []
            for index, (icao, callsign) in enumerate((("4CA2D6", "SYN101"), ("71C011", "SYN202"))):
                angle = t * 0.02 + index * 3.0
                lat = center[0] + 0.1 * math.cos(angle)
                lon = center[1] + 0.1 * math.sin(angle)
                lines.append(sbs_line(icao, callsign, lat, lon, 0, msg_type=1))
                lines.append(sbs_line(icao, callsign, lat, lon, 9000 + 2000 * index))
            adsb_sock.sendto(("\r\n".join(lines) + "\r\n").encode(), ("127.0.0.1", adsb_port))
        tick += 1
        time.sleep(period)
    if server is not None:
        server.shutdown()


if __name__ == "__main__":
    main()

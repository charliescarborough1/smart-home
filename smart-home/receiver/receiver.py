#!/usr/bin/env python3
"""Receives reports from the ESP32 Wi-Fi sniffer over UDP and logs them.

Run on the home server:   python3 receiver.py
Writes a CSV to ./logs/ and prints a live per-device table every 30 s.
Ctrl+C prints a final summary.
"""
import argparse
import csv
import os
import socket
import time
from datetime import datetime

MANUF_PATHS = [
    "/Applications/Wireshark.app/Contents/Resources/share/wireshark/manuf",
    "/usr/share/wireshark/manuf",
    "manuf",
]


def load_oui():
    """Load the vendor list that ships with Wireshark, if present."""
    for path in MANUF_PATHS:
        if os.path.exists(path):
            table = {}
            with open(path, encoding="utf-8", errors="replace") as f:
                for line in f:
                    if line.startswith("#") or not line.strip():
                        continue
                    parts = [p.strip() for p in line.rstrip("\n").split("\t")]
                    if len(parts) >= 2 and len(parts[0]) == 8:
                        table[parts[0].upper()] = parts[2] if len(parts) > 2 and parts[2] else parts[1]
            return table
    return {}


def is_private(mac):
    """Locally administered bit set => randomized/private address (phones, etc.)."""
    return bool(int(mac[1], 16) & 0x2)


def human(n):
    for unit in ("B", "KB", "MB", "GB"):
        if n < 1024:
            return f"{n:.0f} {unit}" if unit == "B" else f"{n:.1f} {unit}"
        n /= 1024
    return f"{n:.1f} TB"


def print_table(totals, oui, title):
    print(f"\n=== {title} ({datetime.now():%H:%M:%S}) ===")
    print(f"{'MAC':<18}{'Vendor':<28}{'Up':>10}{'Down':>10}{'Frames':>9}{'RSSI':>6}  Note")
    rows = sorted(totals.items(), key=lambda kv: kv[1]["up"] + kv[1]["down"], reverse=True)
    for mac, t in rows[:25]:
        vendor = oui.get(mac[:8].upper(), "?")[:26]
        note = "private/random MAC" if is_private(mac) else ""
        rssi = f"{t['rssi_sum'] / t['rssi_n']:.0f}" if t["rssi_n"] else "-"
        print(f"{mac:<18}{vendor:<28}{human(t['up']):>10}{human(t['down']):>10}"
              f"{t['frames']:>9}{rssi:>6}  {note}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=5514)
    ap.add_argument("--logdir", default="logs")
    ap.add_argument("--table-every", type=int, default=30, help="seconds between tables")
    args = ap.parse_args()

    oui = load_oui()
    print(f"Vendor list: {len(oui)} entries" if oui else
          "No vendor list found (install Wireshark or place 'manuf' here); vendors will show '?'")

    os.makedirs(args.logdir, exist_ok=True)
    path = os.path.join(args.logdir, f"wifi_{datetime.now():%Y%m%d_%H%M%S}.csv")
    f = open(path, "w", newline="")
    w = csv.writer(f)
    w.writerow(["time", "mac", "vendor", "private_mac", "frames", "up_bytes",
                "down_bytes", "data_frames", "mgmt_frames", "avg_rssi"])

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(("0.0.0.0", args.port))
    sock.settimeout(1.0)
    print(f"Listening on UDP {args.port}; logging to {path}")

    totals = {}
    last_table = time.time()
    try:
        while True:
            try:
                data, addr = sock.recvfrom(4096)
            except socket.timeout:
                data = None
            if data:
                now = datetime.now().isoformat(timespec="seconds")
                for line in data.decode("ascii", errors="replace").splitlines():
                    parts = line.split(",")
                    try:
                        if parts[0] == "D" and len(parts) == 8:
                            mac = parts[1].lower()
                            frames, up, down, dat, mgmt, rssi = (int(x) for x in parts[2:8])
                            w.writerow([now, mac, oui.get(mac[:8].upper(), "?"),
                                        int(is_private(mac)), frames, up, down, dat, mgmt, rssi])
                            t = totals.setdefault(mac, {"frames": 0, "up": 0, "down": 0,
                                                        "rssi_sum": 0, "rssi_n": 0})
                            t["frames"] += frames
                            t["up"] += up
                            t["down"] += down
                            if rssi:
                                t["rssi_sum"] += rssi
                                t["rssi_n"] += 1
                        elif parts[0] == "H" and len(parts) == 5:
                            print(f"[{now}] heartbeat from {addr[0]}: uptime {parts[1]}s, "
                                  f"channel {parts[2]}, {parts[3]} devices, {parts[4]} dropped")
                    except ValueError:
                        continue  # ignore malformed lines
                f.flush()
            if time.time() - last_table >= args.table_every:
                last_table = time.time()
                if totals:
                    print_table(totals, oui, "Running totals")
    except KeyboardInterrupt:
        pass
    finally:
        f.close()
        if totals:
            print_table(totals, oui, "FINAL")
        print(f"\nSaved: {path}")


if __name__ == "__main__":
    main()
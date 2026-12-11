#!/usr/bin/env python3
"""
TKADD / LPEnv — Phase 6 Offline Characterization Data Collector
Collects environmental samples from ESP32-S3 WebServer (/api/data) into a CSV file.

Usage:
    python tools/analysis/collect_csv.py --url http://192.168.1.81/api/data --samples 500 --interval 1.0 --out docs/samples.csv
"""

import argparse
import csv
import json
import time
import urllib.request
from datetime import datetime
from pathlib import Path


def main() -> None:
    parser = argparse.ArgumentParser(description="Collect TKADD sensor samples to CSV")
    parser.add_argument("--url", default="http://192.168.1.81/api/data", help="ESP32 /api/data URL")
    parser.add_argument("--samples", type=int, default=30, help="Number of samples to collect (use 2000+ for full report)")
    parser.add_argument("--interval", type=float, default=1.0, help="Polling interval in seconds")
    parser.add_argument("--out", default="docs/samples.csv", help="Output CSV path")
    args = parser.parse_args()

    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)

    fieldnames = ["timestamp", "t_rel_s", "seq", "temp_c", "rh_pct", "press_hpa", "dew_c", "ah_gm3", "alt_m", "rssi"]
    t0 = time.monotonic()
    last_seq = None
    collected = 0

    print(f"Collecting {args.samples} samples from {args.url} -> {out_path} ...")
    with out_path.open("w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=fieldnames)
        writer.writeheader()

        while collected < args.samples:
            try:
                with urllib.request.urlopen(args.url, timeout=3) as resp:
                    data = json.loads(resp.read().decode("utf-8"))
                seq = data.get("seq")
                if seq != last_seq:
                    last_seq = seq
                    collected += 1
                    row = {
                        "timestamp": datetime.now().isoformat(timespec="seconds"),
                        "t_rel_s": round(time.monotonic() - t0, 3),
                        "seq": seq,
                        "temp_c": data.get("t", 0.0),
                        "rh_pct": data.get("rh", 0.0),
                        "press_hpa": data.get("p", 0.0),
                        "dew_c": data.get("dew", 0.0),
                        "ah_gm3": data.get("ah", 0.0),
                        "alt_m": data.get("alt", 0.0),
                        "rssi": data.get("rssi", 0),
                    }
                    writer.writerow(row)
                    f.flush()
                    if collected % 10 == 0 or collected == 1 or collected == args.samples:
                        print(f"  [{collected}/{args.samples}] seq={seq} T={row['temp_c']:.2f}C RH={row['rh_pct']:.2f}% P={row['press_hpa']:.2f}hPa")
            except Exception as exc:
                print(f"  [WARN] fetch error: {exc}")
            time.sleep(args.interval)

    print(f"Done! Saved {collected} samples to {out_path}")


if __name__ == "__main__":
    main()

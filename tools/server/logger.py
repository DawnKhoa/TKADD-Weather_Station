#!/usr/bin/env python3
"""TKADD v2.0 MQTT Logger: subscribes to <prefix>/+/data and logs to CSV + SQLite."""

import argparse
import csv
import json
import os
import sqlite3
from datetime import datetime, timezone

import paho.mqtt.client as mqtt


def init_sqlite(db_path: str) -> sqlite3.Connection:
    conn = sqlite3.connect(db_path)
    conn.execute(
        """
        CREATE TABLE IF NOT EXISTS samples (
            ts_utc TEXT NOT NULL,
            device_id TEXT,
            seq INTEGER,
            temp_c REAL,
            rh REAL,
            press_hpa REAL,
            dew_c REAL,
            flags INTEGER,
            rssi INTEGER,
            t_rel_s INTEGER
        )
        """
    )
    conn.commit()
    return conn


def append_csv(csv_path: str, row: list) -> None:
    file_exists = os.path.exists(csv_path)
    with open(csv_path, "a", newline="", encoding="utf-8") as f:
        writer = csv.writer(f)
        if not file_exists:
            writer.writerow(
                ["ts_utc", "device_id", "seq", "temp_c", "rh", "press_hpa", "dew_c", "flags", "rssi", "t_rel_s"]
            )
        writer.writerow(row)


def main() -> None:
    parser = argparse.ArgumentParser(description="TKADD v2.0 MQTT CSV/SQLite Logger")
    parser.add_argument("--host", default="broker.hivemq.com", help="MQTT broker hostname")
    parser.add_argument("--port", type=int, default=1883, help="MQTT broker port")
    parser.add_argument("--prefix", default="lpenv", help="MQTT topic prefix")
    parser.add_argument("--username", default=None, help="Optional MQTT username")
    parser.add_argument("--password", default=None, help="Optional MQTT password")
    parser.add_argument("--csv", default="tkadd_log.csv", help="Output CSV path")
    parser.add_argument("--db", default="tkadd_log.db", help="Output SQLite DB path")
    args = parser.parse_args()

    conn = init_sqlite(args.db)
    topic = f"{args.prefix}/+/data"

    def on_connect(client, _userdata, _flags, reason_code, _properties=None):
        print(f"[MQTT] Connected (rc={reason_code}), subscribing to {topic}")
        client.subscribe(topic, qos=1)

    def on_message(_client, _userdata, msg):
        try:
            d = json.loads(msg.payload.decode("utf-8"))
        except Exception as exc:
            print(f"[WARN] Non-JSON message on {msg.topic}: {exc}")
            return

        ts_utc = datetime.now(timezone.utc).isoformat()
        row = [
            ts_utc,
            d.get("id", ""),
            d.get("seq", 0),
            d.get("t", 0.0),
            d.get("rh", 0.0),
            d.get("p", 0.0),
            d.get("dew", 0.0),
            d.get("ev", 0),
            d.get("rssi", 0),
            d.get("t_rel", 0),
        ]
        append_csv(args.csv, row)
        conn.execute(
            "INSERT INTO samples VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
            row,
        )
        conn.commit()
        print(f"[{ts_utc}] {row[1]} #{row[2]} T={row[3]}C RH={row[4]}% P={row[5]}hPa ev=0x{row[7]:X}")

    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    if args.username:
        client.username_pw_set(args.username, args.password)
    client.on_connect = on_connect
    client.on_message = on_message
    client.connect(args.host, args.port, keepalive=60)

    try:
        client.loop_forever()
    except KeyboardInterrupt:
        print("\n[MQTT] Stopped.")
    finally:
        conn.close()


if __name__ == "__main__":
    main()

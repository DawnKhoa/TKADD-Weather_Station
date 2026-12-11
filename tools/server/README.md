# TKADD v2.0 Server Tools (Cloud MQTT Dashboard & Logger)

## 1. Static Web Dashboard (`index.html`)
- Open `tools/server/index.html` directly in any browser (or host on GitHub Pages).
- Connects to your MQTT broker over WebSocket (default: `wss://broker.hivemq.com:8884/mqtt`) and subscribes to `<prefix>/<device_id>/data`.
- Because ESP32 publishes with `retain=1`, the latest sample appears immediately even when the node is in deep sleep.

## 2. Python CSV + SQLite Logger (`logger.py`)
```bash
pip install paho-mqtt
python tools/server/logger.py --host broker.hivemq.com --port 1883 --prefix lpenv
```
Logs incoming samples to `tkadd_log.csv` and `tkadd_log.db`.

"""
Polls all configured sensors over WiFi and writes latest readings to data.json.
Run this on the PC: python poller.py
Your frontend reads data.json.
"""

import json
import time
import logging
from datetime import datetime, timezone
from pathlib import Path

import requests

# ── Configuration ────────────────────────────────────────
SENSORS = [
    "http://sensor-0.local/data",
    "http://sensor-1.local/data",   # add more sensors here
]

POLL_INTERVAL_S = 15          # how often to poll each sensor
OUTPUT_FILE = Path(__file__).parent / "data.json"
TIMEOUT_S = 5

# Must match API_KEY in firmware config.h
API_KEY = "api key here"  # <-- same value as API_KEY in include/config.h
# ─────────────────────────────────────────────────────────

logging.basicConfig(
    level=logging.INFO,
    format="%(asctime)s  %(levelname)s  %(message)s",
    datefmt="%H:%M:%S",
)
log = logging.getLogger(__name__)


HEADERS = {"X-API-Key": API_KEY}


def poll_sensor(url: str) -> dict | None:
    try:
        r = requests.get(url, headers=HEADERS, timeout=TIMEOUT_S)
        r.raise_for_status()
        return r.json()
    except requests.exceptions.ConnectionError:
        log.warning("Cannot reach %s", url)
    except requests.exceptions.Timeout:
        log.warning("Timeout: %s", url)
    except Exception as e:
        log.error("Error polling %s: %s", url, e)
    return None


def main():
    log.info("Poller started — writing to %s", OUTPUT_FILE)
    log.info("Polling %d sensor(s) every %d s", len(SENSORS), POLL_INTERVAL_S)

    while True:
        readings = []
        for url in SENSORS:
            data = poll_sensor(url)
            if data:
                data["timestamp"] = datetime.now(timezone.utc).isoformat()
                data["url"] = url
                readings.append(data)
                log.info(
                    "[%s] CO2: %.0f ppm | Temp: %.1f C | RH: %.1f %%",
                    data.get("sensor_name", url),
                    data.get("co2", 0),
                    data.get("temperature", 0),
                    data.get("humidity", 0),
                )

        if readings:
            OUTPUT_FILE.write_text(json.dumps(readings, indent=2))

        time.sleep(POLL_INTERVAL_S)


if __name__ == "__main__":
    main()

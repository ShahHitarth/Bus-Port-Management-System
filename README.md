# Bus Port Management System

An IoT and machine-learning smart-bus prototype: a bus-side ESP32 reports location, speed, passenger count and motion data, and a bus-port controller identifies arriving buses, assigns platforms and announces them.

**[Portfolio](https://shahhitarth.github.io/)**

| Bus unit | Dashboard: route and location | Dashboard: announcements and event log |
|---|---|---|
| ![Bus unit](docs/images/bus-unit.webp) | ![Map](docs/images/dashboard-map.webp) | ![Log](docs/images/dashboard-log.webp) |

## The problem
At a bus station, passengers often do not know where a bus is, when it will arrive or which platform it will use, and operators have little data on occupancy or driving. This prototype brings those signals together at the bus port.

## Architecture
```mermaid
flowchart LR
  S[IR x2, GPS, MPU6050, RTC] --> B[Bus unit: ESP32]
  B -- "Wi-Fi: POST /data every 2 s" --> A[Bus port: AtomS3]
  R[RC522 RFID reader] --> A
  A --> O[OLED]
  A -- UART --> H[HC-05] -- Bluetooth --> P[MIT App Inventor app]
  D[Dashboard] <-- "HTTP API" --> A
```

## What the firmware does
- **Passenger counting:** two IR sensors; the trigger order (A then B, or B then A) gives entry or exit, with a 1.5 s timeout.
- **Non-blocking telemetry:** a separate FreeRTOS task sends packets, so a slow Wi-Fi request cannot stall counting or GPS reading.
- **Platform allocation:** the RFID card UID maps to a bus, route and platform through a fixed table in the firmware. Allocation based on which platforms are free is planned, not implemented.
- **Announcements:** `SAY:` messages over Bluetooth are read aloud by the phone app.

## Mobile application
**[Download BusPortVoice.apk](mobile-app/BusPortVoice.apk?raw=true)** speaks arrival and platform announcements received over Bluetooth. [Setup notes](mobile-app/README.md)

## Hardware
[Component list and wiring diagrams](hardware/README.md)

## Build
- **Bus unit libraries:** RTClib, TinyGPSPlus
- **Bus port libraries:** MFRC522, ArduinoJson (v7), Adafruit GFX, Adafruit SSD1306
- Set the same access-point password (8+ characters) in both sketches, then flash the bus port first.

## Machine learning and web app
A FastAPI server (`backend/`) loads two Random Forest models and serves a dashboard with live hardware data and manual prediction inputs.

![Prediction dashboard](docs/images/ml-dashboard.png)

| Model | Predicts | Test result (offline) |
|---|---|---|
| ETA | Travel time for one route segment (public Astana dataset) | MAE 57.6 s |
| Driver behaviour | Excellent / Good / Moderate / Poor | 80.12% accuracy on **synthetic** data |

These are results on datasets, not on this hardware: the driver figure comes entirely from synthetic data. See [models/README.md](models/README.md).

```bash
pip install -r requirements.txt
cd backend
uvicorn main:app
```
Open http://127.0.0.1:8000/dashboard (API docs at `/docs`). Tests: `pip install pytest httpx`, then `python -m pytest tests` from the repository root.

### Live data
1. Power the bus port (AtomS3), then the bus unit.
2. Connect the laptop to the `SMART_BUS_STOP` Wi-Fi.
3. Start the server and open the dashboard. It refreshes every 2 seconds.

The AtomS3 address defaults to `http://192.168.4.1:8080`; set `ATOM_URL` to change it.

The server has no authentication, so keep it on a trusted local network.

## Testing
| Check | Result |
|---|---|
| API tests (models, predictions, input validation, live-data endpoint) | Automated: `tests/test_api.py` |
| Live dashboard | Checked against a simulated AtomS3 |

## Limitations
- Platform assignment is a fixed card-to-platform table.
- ETA and driver predictions use typed inputs; they are not computed from live readings.
- The ETA model predicts one route segment, not a full-route arrival time.
- No measured hardware results (counting accuracy, GPS, range) are reported.

## Repository contents
| Folder | Contents |
|---|---|
| `firmware/` | Bus unit and bus port sketches (v2) |
| `backend/`, `models/`, `tests/` | Prediction API, live dashboard, trained models, tests |
| `mobile-app/` | BusPortVoice Android app |
| `hardware/` | Component list and wiring diagrams |
| `legacy/` | Earlier Streamlit/Supabase telemetry viewer |

The dashboard in the photos is a demonstration build whose source is not part of this repository, and neither are the model training scripts.

API details: [docs/api.md](docs/api.md)

## Team
Hitarth Shah, Khushi Shah, Krishna Patel

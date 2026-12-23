# Bus port HTTP API (AtomS3, 192.168.4.1:8080)

| Method | Path | Purpose |
|---|---|---|
| POST | `/data` | Bus unit sends telemetry JSON |
| GET | `/api/state` (alias `/api/buses`) | Latest bus data, platform allocation, last 10 RFID events |
| POST | `/announce` | `{"text": "..."}` spoken by the phone app (1-150 characters), optional `line1`-`line3` for the OLED |
| POST | `/display` | `{"line1","line2","line3"}` shown on the OLED |

## Telemetry fields
`bus_id, seq, rssi, timestamp, gps_valid, gps_chars, latitude, longitude, speed_kmph, passenger_count, accel_x, accel_y, accel_z, satellites`

Accelerometer values are raw MPU6050 counts.

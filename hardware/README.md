# Hardware

## Components
| Unit | Component | Role |
|---|---|---|
| Bus | ESP32 development board | Telemetry controller |
| Bus | 2 x IR sensor | Passenger entry and exit |
| Bus | NEO-6M GPS | Location and speed |
| Bus | MPU6050 | Acceleration |
| Bus | DS1307 RTC | Timestamps |
| Bus | RFID card or tag | Bus identity |
| Bus port | M5Stack AtomS3 (ESP32-S3) | Station controller and Wi-Fi access point |
| Bus port | RC522 RFID reader | Arrival detection |
| Bus port | SSD1306 128 x 64 OLED | Local display |
| Bus port | HC-05 Bluetooth module | Link to the phone |
| Bus port | Android phone | Spoken announcements |

## Bus unit
![Bus unit wiring](bus-unit-wiring.svg)

## Bus port
![Station wiring](station-wiring.svg)

Signal connections only, drawn from the pin assignments in the firmware. Power and ground are not shown; check module voltage levels before wiring.

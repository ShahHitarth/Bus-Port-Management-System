/*
 * Smart Bus - bus ESP32 node (v2)
 *
 * What changed:
 *  - Sending runs in its own FreeRTOS task, so a slow/failed Wi-Fi POST
 *    can no longer block passenger counting or GPS reading.
 *  - Sends every 2 s (was 5 s). Latest packet always wins.
 *  - Every packet carries seq, rssi and gps_chars for diagnosis.
 *  - Wi-Fi sleep disabled + auto-reconnect.
 *  - RTC failure is no longer fatal.
 *  - Serial prints one [TX] line per packet with OK/FAIL counters.
 */

#include <WiFi.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <RTClib.h>
#include <TinyGPSPlus.h>

const char* BUS_ID = "BUS_01";

const char* WIFI_SSID = "SMART_BUS_STOP";
const char* WIFI_PASSWORD = "CHANGE_ME_123";
const char* SERVER_URL = "http://192.168.4.1:8080/data";

const byte MPU_ADDR = 0x68;
const int IR_A = 27;
const int IR_B = 26;

RTC_DS1307 rtc;
bool rtcOk = false;
TinyGPSPlus gps;
HardwareSerial GPSserial(2);

int passengerCount = 0;

enum PassageState { IDLE, A_FIRST, B_FIRST };
PassageState passageState = IDLE;

unsigned long sequenceStart = 0;
const unsigned long sequenceTimeout = 1500;
bool previousA = HIGH;
bool previousB = HIGH;

unsigned long lastSend = 0;
const unsigned long SEND_INTERVAL = 2000;
unsigned long packetSeq = 0;

// Hand-over between loop() (builds packets) and senderTask() (sends them)
String pendingJson = "";
unsigned long pendingSeq = 0;
volatile bool hasPending = false;
SemaphoreHandle_t jsonMutex;

unsigned long sentOk = 0;
unsigned long sentFail = 0;

int16_t readWord(byte reg) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return 0;
  if (Wire.requestFrom(MPU_ADDR, (uint8_t)2) != 2) return 0;
  uint8_t hi = Wire.read();
  uint8_t lo = Wire.read();
  return (int16_t)((hi << 8) | lo);
}

String makeJson() {
  char timestamp[25] = "invalid";
  if (rtcOk) {
    DateTime t = rtc.now();
    if (t.year() >= 2024 && t.year() <= 2100 &&
        t.hour() < 24 && t.minute() < 60 && t.second() < 60) {
      snprintf(timestamp, sizeof(timestamp),
               "%04d-%02d-%02d %02d:%02d:%02d",
               t.year(), t.month(), t.day(),
               t.hour(), t.minute(), t.second());
    }
  }

  int pax = passengerCount;

  String j = "{";
  j += "\"bus_id\":\"" + String(BUS_ID) + "\",";
  j += "\"seq\":" + String(packetSeq) + ",";
  j += "\"rssi\":" + String(WiFi.RSSI()) + ",";
  j += "\"timestamp\":\"" + String(timestamp) + "\",";
  j += "\"gps_valid\":";
  j += gps.location.isValid() ? "true" : "false";
  j += ",\"gps_chars\":" + String(gps.charsProcessed());
  j += ",\"latitude\":";
  j += gps.location.isValid() ? String(gps.location.lat(), 6) : "null";
  j += ",\"longitude\":";
  j += gps.location.isValid() ? String(gps.location.lng(), 6) : "null";
  j += ",\"speed_kmph\":";
  j += gps.speed.isValid() ? String(gps.speed.kmph(), 2) : "null";
  j += ",\"passenger_count\":" + String(pax);
  j += ",\"accel_x\":" + String(readWord(0x3B));
  j += ",\"accel_y\":" + String(readWord(0x3D));
  j += ",\"accel_z\":" + String(readWord(0x3F));
  j += ",\"satellites\":";
  j += gps.satellites.isValid() ? String(gps.satellites.value()) : "null";
  j += "}";
  return j;
}

// Runs on core 0. Never touches I2C, GPS or the IR sensors.
void senderTask(void* param) {
  unsigned long lastReconnect = 0;

  for (;;) {
    if (WiFi.status() != WL_CONNECTED) {
      if (millis() - lastReconnect > 5000) {
        lastReconnect = millis();
        Serial.println("[WiFi] down - reconnecting");
        WiFi.reconnect();
      }
    }

    String json = "";
    unsigned long seq = 0;
    if (hasPending) {
      xSemaphoreTake(jsonMutex, portMAX_DELAY);
      json = pendingJson;
      seq = pendingSeq;
      hasPending = false;
      xSemaphoreGive(jsonMutex);
    }

    if (json.length() > 0) {
      int code = -999;
      if (WiFi.status() == WL_CONNECTED) {
        HTTPClient http;
        http.setConnectTimeout(1500);
        http.setTimeout(1500);
        http.begin(SERVER_URL);
        http.addHeader("Content-Type", "application/json");
        code = http.POST(json);
        http.end();
      }

      if (code == 200) sentOk++;
      else sentFail++;

      Serial.printf("[TX] seq=%lu code=%d ok=%lu fail=%lu rssi=%d\n",
                    seq, code, sentOk, sentFail, WiFi.RSSI());
    }

    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  Wire.begin(21, 22);
  delay(200);

  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x6B);
  Wire.write(0x00);
  Wire.endTransmission();

  rtcOk = rtc.begin();
  if (!rtcOk) Serial.println("RTC not detected - continuing without it");

  pinMode(IR_A, INPUT);
  pinMode(IR_B, INPUT);
  previousA = digitalRead(IR_A);
  previousB = digitalRead(IR_B);

  // GPS TX -> GPIO 16; GPS RX -> GPIO 17
  GPSserial.begin(9600, SERIAL_8N1, 16, 17);

  jsonMutex = xSemaphoreCreateMutex();

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("Connecting to bus-stop platform");
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    delay(500);
    Serial.print(".");
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("\nConnected. IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("\nNot connected yet; sender task will keep retrying.");
  }

  xTaskCreatePinnedToCore(senderTask, "sender", 8192, NULL, 1, NULL, 0);
  Serial.println("Bus ESP32 ready.");
}

void loop() {
  while (GPSserial.available()) {
    gps.encode(GPSserial.read());
  }

  unsigned long ms = millis();
  bool a = digitalRead(IR_A);
  bool b = digitalRead(IR_B);

  bool aTrig = previousA == HIGH && a == LOW;
  bool bTrig = previousB == HIGH && b == LOW;

  if (passageState == IDLE) {
    if (aTrig && !bTrig) {
      passageState = A_FIRST;
      sequenceStart = ms;
    } else if (bTrig && !aTrig) {
      passageState = B_FIRST;
      sequenceStart = ms;
    }
  } else if (passageState == A_FIRST) {
    if (bTrig) {
      passengerCount++;
      Serial.println("ENTRY: +1");
      passageState = IDLE;
    } else if (ms - sequenceStart > sequenceTimeout) {
      passageState = IDLE;
    }
  } else if (passageState == B_FIRST) {
    if (aTrig) {
      if (passengerCount > 0) {
        passengerCount--;
        Serial.println("EXIT: -1");
      } else {
        Serial.println("EXIT: count remains 0");
      }
      passageState = IDLE;
    } else if (ms - sequenceStart > sequenceTimeout) {
      passageState = IDLE;
    }
  }

  previousA = a;
  previousB = b;

  // Build a fresh packet; the sender task ships the latest one.
  if (ms - lastSend >= SEND_INTERVAL) {
    lastSend = ms;
    String json = makeJson();
    xSemaphoreTake(jsonMutex, portMAX_DELAY);
    pendingJson = json;
    pendingSeq = packetSeq;
    hasPending = true;
    xSemaphoreGive(jsonMutex);
    packetSeq++;
  }

  delay(5);
}

/*
 * Smart Bus Stop - Atom S3 platform controller (v2)
 *
 * What changed from v1:
 *  - No blocking HTTP forward to Python. The backend PULLS data from
 *    GET /api/state, so RFID polling is never starved.
 *  - Card table: RFID UID -> bus ID -> route -> platform.
 *  - Scan events are logged with a sequence number so the backend
 *    never misses a scan.
 *  - POST /announce  : speak text on the phone (HC-05) + show on OLED
 *  - POST /display   : show 3 lines on OLED only (ETA, driver score...)
 *  - RC522 health check + auto re-init.
 */

#include <WiFi.h>
#include <WebServer.h>
#include <SPI.h>
#include <MFRC522.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ===================== Wi-Fi ACCESS POINT =====================
const char* AP_SSID = "SMART_BUS_STOP";
const char* AP_PASSWORD = "CHANGE_ME_123";
WebServer server(8080);

// ===================== HC-05 BLUETOOTH =====================
#define BT_RX_PIN 17  // Atom receives from HC-05 TX
#define BT_TX_PIN 18  // Atom transmits to HC-05 RX
HardwareSerial BTSerial(1);
String btInput = "";
unsigned long lastBTMessage = 0;
const unsigned long BT_TIMEOUT_MS = 100;

// ===================== BUS TELEMETRY CACHE =====================
const int MAX_BUSES = 8;
struct BusRecord {
  String busId;
  String payload;
  String speed;
  String pax;
  long lastSeq;
  unsigned long lastSeen;
  bool used;
};
BusRecord buses[MAX_BUSES];
unsigned long receivedCount = 0;

// ===================== CARD / BUS / PLATFORM TABLE =====================
// EDIT THIS TABLE to change which card means which bus and platform.
struct CardEntry {
  byte uid[4];
  const char* busId;
  const char* label;   // what the phone speaks
  const char* route;
  int platform;
};
const CardEntry CARDS[] = {
  {{0x11, 0xA4, 0x0B, 0x64}, "BUS_01", "Bus 1", "Route A", 2},
  {{0x21, 0x6E, 0x6D, 0x66}, "BUS_02", "Bus 2", "Route B", 1},
};
const int CARD_COUNT = sizeof(CARDS) / sizeof(CARDS[0]);

const int NUM_PLATFORMS = 2;
String platformBus[NUM_PLATFORMS + 1];   // index 1..NUM_PLATFORMS
String lastAssignment = "";

// ===================== SCAN EVENT LOG =====================
struct ScanEvent {
  unsigned long seq;
  unsigned long atMs;
  String uid;
  String busId;
  String route;
  int platform;
  bool known;
};
const int MAX_EVENTS = 10;
ScanEvent events[MAX_EVENTS];
unsigned long eventSeq = 0;

// ===================== RFID (RC522) =====================
#define RFID_SS   4
#define RFID_SCK  5
#define RFID_MOSI 6
#define RFID_MISO 7
#define RFID_RST  10
MFRC522 rfid(RFID_SS, RFID_RST);

String lastUidStr = "";
unsigned long lastScanTime = 0;
const unsigned long SCAN_COOLDOWN = 2000;

// ===================== OLED =====================
#define OLED_SDA 8
#define OLED_SCL 9
#define OLED_ADDRESS 0x3C
Adafruit_SSD1306 display(128, 64, &Wire, -1);
bool oledReady = false;
unsigned long displayHoldUntil = 0;

void showScreen(String l1, String l2, String l3, unsigned long holdMs) {
  if (holdMs > 0) displayHoldUntil = millis() + holdMs;
  if (!oledReady) return;
  l1 = l1.substring(0, 21);
  l2 = l2.substring(0, 21);
  l3 = l3.substring(0, 21);
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("SMART BUS STOP");
  display.drawLine(0, 12, 127, 12, SSD1306_WHITE);
  display.setCursor(0, 20);
  display.println(l1);
  display.setCursor(0, 34);
  display.println(l2);
  display.setCursor(0, 48);
  display.println(l3);
  display.display();
}

// ===================== BLUETOOTH =====================
void bluetoothSend(const String &message) {
  BTSerial.println(message);
  Serial.print("[BT TX] ");
  Serial.println(message);
}

void bluetoothAnnouncement(const String &message) {
  // The MIT App Inventor app reads out every "SAY:" message.
  bluetoothSend("SAY:" + message);
}

void handleBluetooth() {
  while (BTSerial.available()) {
    char c = (char)BTSerial.read();
    if (c == '\r') continue;

    if (c == '\n') {
      btInput.trim();
      if (btInput.length() > 0) {
        Serial.print("[BT RX] ");
        Serial.println(btInput);

        if (btInput.equalsIgnoreCase("STATUS")) {
          bluetoothSend("STATUS:OK");
          bluetoothSend("RECORDS:" + String(receivedCount));
        } else if (btInput.equalsIgnoreCase("HELP")) {
          bluetoothSend("COMMANDS: STATUS, HELP, ANNOUNCE:<text>");
        } else if (btInput.startsWith("ANNOUNCE:")) {
          String a = btInput.substring(9);
          a.trim();
          if (a.length() > 0) {
            bluetoothSend("ACK:ANNOUNCEMENT_RECEIVED");
            showScreen("Bluetooth message", a, "Command received", 3000);
          }
        } else {
          bluetoothSend("ERROR:UNKNOWN_COMMAND");
        }
      }
      btInput = "";
      lastBTMessage = millis();
    } else if (btInput.length() < 200) {
      btInput += c;
      lastBTMessage = millis();
    }
  }

  if (btInput.length() > 0 && millis() - lastBTMessage > BT_TIMEOUT_MS) {
    btInput = "";
  }
}

// ===================== PLATFORM / EVENTS =====================
void assignPlatform(const String &busId, int platform) {
  for (int p = 1; p <= NUM_PLATFORMS; p++) {
    if (platformBus[p] == busId) platformBus[p] = "";
  }
  if (platform >= 1 && platform <= NUM_PLATFORMS) {
    platformBus[platform] = busId;
  }
}

void logEvent(const String &uid, const String &busId, const String &route,
              int platform, bool known) {
  eventSeq++;
  ScanEvent &e = events[eventSeq % MAX_EVENTS];
  e.seq = eventSeq;
  e.atMs = millis();
  e.uid = uid;
  e.busId = busId;
  e.route = route;
  e.platform = platform;
  e.known = known;
}

// ===================== RFID =====================
String uidToString() {
  String s = "";
  for (byte i = 0; i < rfid.uid.size; i++) {
    if (rfid.uid.uidByte[i] < 0x10) s += "0";
    s += String(rfid.uid.uidByte[i], HEX);
    if (i < rfid.uid.size - 1) s += " ";
  }
  s.toUpperCase();
  return s;
}

int findCard() {
  if (rfid.uid.size != 4) return -1;
  for (int c = 0; c < CARD_COUNT; c++) {
    bool same = true;
    for (byte i = 0; i < 4; i++) {
      if (rfid.uid.uidByte[i] != CARDS[c].uid[i]) {
        same = false;
        break;
      }
    }
    if (same) return c;
  }
  return -1;
}

void handleRFID() {
  unsigned long now = millis();

  // Health check: RC522 sometimes stops answering. Re-init if so.
  static unsigned long lastHealth = 0;
  if (now - lastHealth > 5000) {
    lastHealth = now;
    byte v = rfid.PCD_ReadRegister(MFRC522::VersionReg);
    if (v == 0x00 || v == 0xFF) {
      Serial.println("RC522 not responding - re-initialising");
      rfid.PCD_Init();
      rfid.PCD_SetAntennaGain(MFRC522::RxGain_max);
    }
  }

  if (!rfid.PICC_IsNewCardPresent()) return;
  if (!rfid.PICC_ReadCardSerial()) return;

  String uid = uidToString();

  // Ignore the same card repeated within the cooldown
  if (uid == lastUidStr && now - lastScanTime < SCAN_COOLDOWN) {
    rfid.PICC_HaltA();
    rfid.PCD_StopCrypto1();
    return;
  }
  lastUidStr = uid;
  lastScanTime = now;

  Serial.print("Card UID: ");
  Serial.println(uid);

  int c = findCard();
  if (c >= 0) {
    String busId = CARDS[c].busId;
    int platform = CARDS[c].platform;
    String route = CARDS[c].route;

    assignPlatform(busId, platform);
    lastAssignment = busId + " -> PLATFORM " + String(platform);
    logEvent(uid, busId, route, platform, true);

    Serial.println("Assigned: " + lastAssignment);
    showScreen(busId + " arrived", "PLATFORM " + String(platform), route, 4000);
    bluetoothAnnouncement(String(CARDS[c].label) +
                          " will arrive at platform number " +
                          String(platform));
  } else {
    logEvent(uid, "", "", 0, false);
    Serial.println("UNKNOWN CARD");
    showScreen("Unknown card", "Not registered", uid, 4000);
    bluetoothAnnouncement("Unknown bus card detected");
  }

  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
}

// ===================== HTTP HANDLERS =====================
String fieldText(JsonVariantConst value) {
  if (value.isNull()) return "";
  if (value.is<bool>()) return value.as<bool>() ? "true" : "false";
  if (value.is<const char*>()) return String(value.as<const char*>());
  return value.as<String>();
}

int findBus(const String &id) {
  for (int i = 0; i < MAX_BUSES; i++) {
    if (buses[i].used && buses[i].busId == id) return i;
  }
  return -1;
}

int findFreeSlot() {
  for (int i = 0; i < MAX_BUSES; i++) {
    if (!buses[i].used) return i;
  }
  return -1;
}

// Bus -> Atom
void handleData() {
  if (!server.hasArg("plain")) {
    server.send(400, "application/json",
                "{\"ok\":false,\"error\":\"Missing JSON body\"}");
    return;
  }

  String body = server.arg("plain");
  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, body);

  if (error || !doc["bus_id"].is<const char*>()) {
    server.send(400, "application/json",
                "{\"ok\":false,\"error\":\"Invalid telemetry JSON\"}");
    return;
  }

  String busId = doc["bus_id"].as<String>();
  busId.trim();
  if (busId.length() == 0 || busId.length() > 32) {
    server.send(400, "application/json",
                "{\"ok\":false,\"error\":\"Invalid bus ID\"}");
    return;
  }

  int slot = findBus(busId);
  if (slot < 0) slot = findFreeSlot();
  if (slot < 0) {
    server.send(503, "application/json",
                "{\"ok\":false,\"error\":\"Bus table full\"}");
    return;
  }

  long seq = doc["seq"] | -1L;
  if (!buses[slot].used) buses[slot].lastSeq = -1;
  if (seq >= 0 && buses[slot].lastSeq >= 0 && seq != buses[slot].lastSeq + 1) {
    Serial.print("!! GAP: expected seq ");
    Serial.print(buses[slot].lastSeq + 1);
    Serial.print(" got ");
    Serial.println(seq);
  }
  if (seq >= 0) buses[slot].lastSeq = seq;
  buses[slot].busId = busId;
  buses[slot].payload = body;
  buses[slot].speed = fieldText(doc["speed_kmph"]);
  buses[slot].pax = fieldText(doc["passenger_count"]);
  buses[slot].lastSeen = millis();
  buses[slot].used = true;
  receivedCount++;

  Serial.print("Telemetry #");
  Serial.print(receivedCount);
  Serial.print(" from ");
  Serial.print(busId);
  Serial.print(" seq=");
  Serial.print(seq);
  Serial.print(" rssi=");
  Serial.println(fieldText(doc["rssi"]));

  server.send(200, "application/json",
              "{\"ok\":true,\"bus_id\":\"" + busId + "\"}");
}

// Backend <- Atom (polled about once per second)
void handleState() {
  unsigned long now = millis();
  String o = "{\"uptime_ms\":" + String(now);
  o += ",\"received\":" + String(receivedCount);
  o += ",\"stations\":" + String(WiFi.softAPgetStationNum());

  o += ",\"buses\":[";
  bool first = true;
  for (int i = 0; i < MAX_BUSES; i++) {
    if (!buses[i].used) continue;
    String item = buses[i].payload;
    item.trim();
    if (!item.endsWith("}")) continue;
    item.remove(item.length() - 1);
    item += ",\"age_ms\":" + String(now - buses[i].lastSeen) + "}";
    if (!first) o += ",";
    o += item;
    first = false;
  }

  o += "],\"platforms\":[";
  for (int p = 1; p <= NUM_PLATFORMS; p++) {
    if (p > 1) o += ",";
    o += "{\"platform\":" + String(p) + ",\"bus_id\":";
    o += platformBus[p].length() ? "\"" + platformBus[p] + "\"" : "null";
    o += "}";
  }

  o += "],\"event_seq\":" + String(eventSeq);
  o += ",\"events\":[";
  unsigned long n = eventSeq < (unsigned long)MAX_EVENTS ? eventSeq : MAX_EVENTS;
  for (unsigned long s = eventSeq - n + 1; s <= eventSeq && eventSeq > 0; s++) {
    ScanEvent &e = events[s % MAX_EVENTS];
    if (s != eventSeq - n + 1) o += ",";
    o += "{\"seq\":" + String(e.seq);
    o += ",\"age_ms\":" + String(now - e.atMs);
    o += ",\"uid\":\"" + e.uid + "\"";
    o += ",\"known\":" + String(e.known ? "true" : "false");
    o += ",\"bus_id\":\"" + e.busId + "\"";
    o += ",\"route\":\"" + e.route + "\"";
    o += ",\"platform\":" + String(e.platform) + "}";
  }
  o += "]}";

  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", o);
}

// Shared by /announce and /display. Returns true if any line was given.
bool applyDisplayLines(JsonDocument &doc, unsigned long holdMs) {
  const char* a = doc["line1"] | "";
  const char* b = doc["line2"] | "";
  const char* c = doc["line3"] | "";
  if (a[0] == 0 && b[0] == 0 && c[0] == 0) return false;
  showScreen(String(a), String(b), String(c), holdMs);
  return true;
}

// Backend -> Atom: speak on the phone and show on OLED
void handleAnnounce() {
  if (!server.hasArg("plain")) {
    server.send(400, "application/json",
                "{\"ok\":false,\"error\":\"Missing JSON body\"}");
    return;
  }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) {
    server.send(400, "application/json",
                "{\"ok\":false,\"error\":\"Invalid JSON\"}");
    return;
  }

  String text = String(doc["text"] | "");
  text.trim();
  if (text.length() == 0 || text.length() > 150) {
    server.send(400, "application/json",
                "{\"ok\":false,\"error\":\"text must be 1-150 chars\"}");
    return;
  }

  bluetoothAnnouncement(text);
  if (!applyDisplayLines(doc, 8000)) {
    showScreen("Announcement", text, "", 4000);
  }
  server.send(200, "application/json", "{\"ok\":true}");
}

// Backend -> Atom: OLED only (ETA, driver score, ...)
void handleDisplay() {
  if (!server.hasArg("plain")) {
    server.send(400, "application/json",
                "{\"ok\":false,\"error\":\"Missing JSON body\"}");
    return;
  }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain")) || !applyDisplayLines(doc, 8000)) {
    server.send(400, "application/json",
                "{\"ok\":false,\"error\":\"Need line1/line2/line3\"}");
    return;
  }
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleRoot() {
  server.send(200, "text/plain",
              "Smart Bus Stop gateway. Data: /api/state");
}

// ===================== IDLE OLED SCREEN =====================
void updateIdleScreen() {
  static unsigned long last = 0;
  unsigned long now = millis();
  if (now - last < 1000 || now < displayHoldUntil) return;
  last = now;

  String l1 = lastAssignment.length() ? lastAssignment : "Scan bus card";
  String l2 = "No bus data";
  String l3 = "";

  int best = -1;
  for (int i = 0; i < MAX_BUSES; i++) {
    if (!buses[i].used) continue;
    if (best < 0 || buses[i].lastSeen > buses[best].lastSeen) best = i;
  }
  if (best >= 0 && now - buses[best].lastSeen < 15000) {
    l2 = "Spd:" + buses[best].speed + " Pax:" + buses[best].pax;
    l3 = buses[best].busId + " LIVE";
  }
  showScreen(l1, l2, l3, 0);
}

// ===================== SETUP =====================
void setup() {
  Serial.begin(115200);
  delay(1200);

  BTSerial.begin(9600, SERIAL_8N1, BT_RX_PIN, BT_TX_PIN);
  bluetoothSend("SMART_BUS_STOP:READY");

  Wire.begin(OLED_SDA, OLED_SCL);
  Wire.setClock(100000);
  oledReady = display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS);
  showScreen("Starting...", "", "", 0);

  for (int i = 0; i < MAX_BUSES; i++) buses[i].used = false;

  WiFi.mode(WIFI_AP);
  IPAddress localIP(192, 168, 4, 1);
  IPAddress gateway(192, 168, 4, 1);
  IPAddress subnet(255, 255, 255, 0);
  WiFi.softAPConfig(localIP, gateway, subnet);
  if (WiFi.softAP(AP_SSID, AP_PASSWORD, 6, false, 8)) {
    Serial.print("AP started. IP: ");
    Serial.println(WiFi.softAPIP());
  } else {
    Serial.println("AP failed.");
  }

  WiFi.setSleep(false);   // keep the radio awake so packets are not delayed

  // RFID - initialise once
  pinMode(RFID_SS, OUTPUT);
  digitalWrite(RFID_SS, HIGH);
  SPI.begin(RFID_SCK, RFID_MISO, RFID_MOSI, RFID_SS);
  delay(50);
  rfid.PCD_Init();
  rfid.PCD_SetAntennaGain(MFRC522::RxGain_max);
  delay(100);
  Serial.print("RC522 version: 0x");
  Serial.println(rfid.PCD_ReadRegister(MFRC522::VersionReg), HEX);

  server.on("/", HTTP_GET, handleRoot);
  server.on("/data", HTTP_POST, handleData);
  server.on("/api/state", HTTP_GET, handleState);
  server.on("/api/buses", HTTP_GET, handleState);   // old name still works
  server.on("/announce", HTTP_POST, handleAnnounce);
  server.on("/display", HTTP_POST, handleDisplay);
  server.onNotFound([]() { server.send(404, "text/plain", "Not found"); });
  server.begin();

  showScreen("Ready", "Scan your bus card", "", 0);
  Serial.println("HTTP server on port 8080.");
}

// ===================== LOOP =====================
void loop() {
  server.handleClient();
  handleBluetooth();
  handleRFID();
  updateIdleScreen();
  delay(2);
}

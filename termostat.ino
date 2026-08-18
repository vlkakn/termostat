// ============================================================
//  ESP32 + 2x DS18B20 Buzdolabı Termostat
//  Kompresör koruması + ThingSpeak + Web arayüz
// ============================================================
//  Donanım:
//    - ESP-WROOM-32 DevKit
//    - 2x DS18B20 (su geçirmez, 1-Wire bus üzerinde)
//    - 5V opto-izoleli röle modülü (10A / 250VAC)
//    - 4.7kΩ pull-up (DATA ile 3.3V arasında)
//
//  Bağlantı:
//    GPIO 4  -> DS18B20 DATA (her iki sensör aynı hat)
//    GPIO 26 -> Röle IN
//
//  Kompresör koruması:
//    - Histerezis (varsayılan ±0.5°C)
//    - Min. Açık Süre (3 dk)
//    - Min. Kapalı Süre (5 dk)
//    - Sensör arızası güvenli kapatma
// ============================================================

#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "secrets.h"

// ============================================================
//  PIN TANIMLARI
// ============================================================
#define ONE_WIRE_BUS      4
#define RELAY_PIN         26
#define RELAY_ACTIVE_LOW  0          // 0 = aktif-yüksek (transistörlü sürücü için)

// ============================================================
//  THINGSPEAK
// ============================================================
const char* TS_HOST = "api.thingspeak.com";

// ============================================================
//  TERMOSTAT PARAMETRELERİ
// ============================================================
float setpoint           = 10.0;     // başlangıç hedef (°C)
float hysteresis         = 0.5;      // ±0.5°C bandı
const unsigned long MIN_ON_TIME     = 3UL * 60UL * 1000UL;   // 3 dk
const unsigned long MIN_OFF_TIME    = 5UL * 60UL * 1000UL;   // 5 dk
const unsigned long SENSOR_INTERVAL = 5UL * 1000UL;         // 5 sn
const unsigned long PUBLISH_INTERVAL = 60UL * 1000UL;        // 60 sn
const unsigned long READ_INTERVAL    = 60UL * 1000UL;        // 60 sn
const unsigned long SENSOR_TIMEOUT   = 90UL * 1000UL;        // 90 sn
const unsigned long LOCAL_OVERRIDE   = 2UL * 60UL * 1000UL;  // 2 dk
const float    SETPOINT_MIN = 10.0;
const float    SETPOINT_MAX = 25.0;

// ============================================================
//  GLOBAL DEĞİŞKENLER
// ============================================================
OneWire            oneWire(ONE_WIRE_BUS);
DallasTemperature  sensors(&oneWire);
DeviceAddress      insideSensor, outsideSensor;
WebServer          server(80);

float        insideTemp = NAN, outsideTemp = NAN;
bool         relayState = false;
unsigned long relayChangedAt = 0;
unsigned long cycleCount = 0;
unsigned long lastValidInside = 0;
unsigned long lastSensorRead = 0;
unsigned long lastPublish    = 0;
unsigned long lastReadRemote = 0;
unsigned long lastLocalSet   = 0;

// ============================================================
//                       HTML ARAYÜZ (flash'ta tutulur)
// ============================================================
static const char HTML_PAGE[] = R"HTML(<!DOCTYPE html>
<html lang="tr"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Buzdolabı Termostat</title>
<style>
*{box-sizing:border-box}
body{font-family:-apple-system,BlinkMacSystemFont,sans-serif;margin:0;padding:16px;background:#f0f2f5;color:#1f2937}
h1{margin:0 0 16px;font-size:20px}
.card{background:#fff;border-radius:12px;padding:16px;margin-bottom:12px;box-shadow:0 1px 3px rgba(0,0,0,.06)}
.row{display:flex;justify-content:space-between;align-items:center;gap:12px;flex-wrap:wrap}
.temp-big{font-size:42px;font-weight:600;line-height:1}
.temp-big sup{font-size:18px;font-weight:400;color:#6b7280}
.label{color:#6b7280;font-size:11px;text-transform:uppercase;letter-spacing:1px}
.setpoint{font-size:26px;font-weight:600}
.badge{display:inline-block;padding:4px 12px;border-radius:999px;font-size:12px;font-weight:500;color:#fff}
.badge.on{background:#10b981}.badge.off{background:#9ca3af}
.alert{background:#fef3c7;border-left:3px solid #f59e0b;padding:8px 12px;border-radius:4px;font-size:13px;margin-top:10px}
input[type=number]{flex:1;padding:12px;font-size:18px;border:1px solid #d1d5db;border-radius:8px;-moz-appearance:textfield}
input::-webkit-outer-spin-button,input::-webkit-inner-spin-button{-webkit-appearance:none;margin:0}
button{padding:12px 18px;background:#2563eb;color:#fff;border:0;border-radius:8px;font-size:14px;font-weight:500;cursor:pointer}
small{color:#6b7280;font-size:12px}
</style></head><body>
<h1>🧊 Buzdolabı Termostat</h1>

<div class="card">
  <div class="row">
    <div>
      <div class="label">İç Sıcaklık</div>
      <div class="temp-big"><span id="tIn">--</span><sup>°C</sup></div>
    </div>
    <div style="text-align:right">
      <div class="label">Dış</div>
      <div style="font-size:24px;font-weight:500"><span id="tOut">--</span><sup style="font-size:13px">°C</sup></div>
    </div>
  </div>
</div>

<div class="card">
  <div class="row">
    <div class="label">Hedef</div>
    <div class="setpoint"><span id="sp">--</span>°C</div>
  </div>
  <form onsubmit="return setSp()" style="margin-top:10px">
    <div style="display:flex;gap:8px">
      <input type="number" id="v" step="0.5" min="10" max="25" value="10" required>
      <button type="submit">Ayarla</button>
    </div>
    <small>10 – 25 °C arası</small>
  </form>
</div>

<div class="card">
  <div class="row">
    <div class="label">Kompresör</div>
    <span id="relay" class="badge off">--</span>
  </div>
  <div class="row" style="margin-top:10px">
    <div class="label">Çevrim sayısı</div>
    <span id="cyc">--</span>
  </div>
  <div class="row" style="margin-top:10px">
    <div class="label">Son veri</div>
    <span id="age">--</span>
  </div>
  <div id="msg"></div>
</div>

<script>
async function refresh(){
  try{
    const r=await fetch('/status');const j=await r.json();
    document.getElementById('tIn').textContent=j.inside.toFixed(1);
    document.getElementById('tOut').textContent=j.outside.toFixed(1);
    document.getElementById('sp').textContent=j.setpoint.toFixed(1);
    document.getElementById('v').value=j.setpoint.toFixed(1);
    const r_=document.getElementById('relay');
    r_.textContent=j.relay?'ÇALIŞIYOR':'DURMUŞ';
    r_.className='badge '+(j.relay?'on':'off');
    document.getElementById('cyc').textContent=j.cycles;
    document.getElementById('age').textContent=j.age+' sn önce';
    document.getElementById('msg').innerHTML=j.age>30?'<div class="alert">⚠️ Sensör verisi eski!</div>':'';
  }catch(e){console.error(e)}
}
async function setSp(){
  const v=parseFloat(document.getElementById('v').value);
  await fetch('/set?v='+v);refresh();return false;
}
refresh();setInterval(refresh,5000);
</script>
</body></html>)HTML";

// ============================================================
//                          SETUP
// ============================================================
void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println("=== Buzdolabı Termostat ===");
  Serial.println("ESP32 + 2x DS18B20 + Rôle");

  pinMode(RELAY_PIN, OUTPUT);
  setRelay(false);                         // güvenli başlangıç

  // Sensörler
  sensors.begin();
  int n = sensors.getDeviceCount();
  Serial.printf("Bulunan sensör: %d\n", n);
  if (n >= 2) {
    sensors.getAddress(insideSensor,  0);  // ilk bulunan = iç
    sensors.getAddress(outsideSensor, 1);  // ikinci = dış
    sensors.setResolution(insideSensor,  12);
    sensors.setResolution(outsideSensor, 12);
    Serial.print("İç : "); printAddress(insideSensor);  Serial.println();
    Serial.print("Dış: "); printAddress(outsideSensor); Serial.println();
  } else {
    Serial.println("HATA: 2 sensör gerekli!");
  }

  // WiFi
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.printf("WiFi: %s ", WIFI_SSID);
  int a = 0;
  while (WiFi.status() != WL_CONNECTED && a++ < 60) {
    delay(500); Serial.print(".");
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("\nBağlandı: %s\n", WiFi.localIP().toString().c_str());
    if (MDNS.begin("termostat")) {
      Serial.println("mDNS: http://termostat.local");
    }
  } else {
    // Bağlantı kurulamadı -> AP moduna geç (yerel kontrol hâlâ mümkün)
    Serial.println("\nWiFi BAŞARISIZ! AP moduna geçiliyor...");
    WiFi.mode(WIFI_AP);
    WiFi.softAP("Termostat-Setup", "12345678");
    Serial.printf("AP IP: %s\n", WiFi.softAPIP().toString().c_str());
    Serial.println("Telefonla 'Termostat-Setup' ağına bağlan,");
    Serial.println("şifre: 12345678 -> http://192.168.4.1");
  }

  // Web sunucu
  server.on("/",       HTTP_GET, handleRoot);
  server.on("/set",    HTTP_GET, handleSet);
  server.on("/status", HTTP_GET, handleStatus);
  server.onNotFound([](){ server.send(404, "text/plain", "404"); });
  server.begin();
  Serial.println("Web hazır.");
}

// ============================================================
//                           LOOP
// ============================================================
void loop() {
  server.handleClient();
  unsigned long now = millis();

  // Sensör oku (yumuşatılmış - ani sıçramaları bastırır)
  if (now - lastSensorRead >= SENSOR_INTERVAL) {
    lastSensorRead = now;
    sensors.requestTemperatures();
    float t1 = sensors.getTempC(insideSensor);
    float t2 = sensors.getTempC(outsideSensor);
    if (t1 != DEVICE_DISCONNECTED_C && t1 > -50 && t1 < 100) {
      // Exponential smoothing: %70 eski değer + %30 yeni okuma
      if (isnan(insideTemp)) insideTemp = t1;
      else insideTemp = insideTemp * 0.7f + t1 * 0.3f;
      lastValidInside = now;
    } else {
      Serial.println("İç sensör okunamadı!");
    }
    if (t2 != DEVICE_DISCONNECTED_C && t2 > -50 && t2 < 100) {
      if (isnan(outsideTemp)) outsideTemp = t2;
      else outsideTemp = outsideTemp * 0.7f + t2 * 0.3f;
    } else {
      Serial.println("Dış sensör okunamadı!");
    }
  }

  controlThermostat();

  if (WiFi.status() == WL_CONNECTED) {
    if (now - lastPublish >= PUBLISH_INTERVAL) {
      lastPublish = now;
      publishThingSpeak();
    }
    if (now - lastReadRemote >= READ_INTERVAL) {
      lastReadRemote = now;
      readRemoteSetpoint();
    }
  }
}

// ============================================================
//                  TERMOSTAT KONTROLÜ
// ============================================================
void controlThermostat() {
  unsigned long now = millis();
  unsigned long elapsed = now - relayChangedAt;

  // Sensör arızası -> güvenli kapat
  if (isnan(insideTemp) || (now - lastValidInside > SENSOR_TIMEOUT)) {
    if (relayState) {
      setRelay(false);
      relayState = false;
      relayChangedAt = now;
      Serial.println("Sensör arızası -> rôlé KAPALI.");
    }
    return;
  }

  float turnOn  = setpoint + hysteresis;
  float turnOff = setpoint - hysteresis;

  if (!relayState) {
    // Kapalıyken: iç sıcaklık setpoint+hysteresis üstüne çıktıysa AÇ
    if (insideTemp > turnOn) {
      if (elapsed >= MIN_OFF_TIME) {
        setRelay(true);
        relayState = true;
        relayChangedAt = now;
        cycleCount++;
        Serial.printf("RÔLÉ AÇ   %.2f > %.2f\n", insideTemp, turnOn);
      } else {
        Serial.printf("Min. bekleme: %lu sn\n", (MIN_OFF_TIME - elapsed)/1000);
      }
    }
  } else {
    // Açıkken: iç sıcaklık setpoint-hysteresis altına düştüyse KAPAT
    if (insideTemp < turnOff) {
      if (elapsed >= MIN_ON_TIME) {
        setRelay(false);
        relayState = false;
        relayChangedAt = now;
        Serial.printf("RÔLÉ KAPAT %.2f < %.2f\n", insideTemp, turnOff);
      } else {
        Serial.printf("Min. çalışma: %lu sn\n", (MIN_ON_TIME - elapsed)/1000);
      }
    }
  }
}

void setRelay(bool on) {
#if RELAY_ACTIVE_LOW
  digitalWrite(RELAY_PIN, on ? LOW : HIGH);
#else
  digitalWrite(RELAY_PIN, on ? HIGH : LOW);
#endif
}

void printAddress(DeviceAddress a) {
  for (int i = 0; i < 8; i++) {
    if (a[i] < 16) Serial.print("0");
    Serial.print(a[i], HEX);
  }
}

// ============================================================
//                       THINGSPEAK
// ============================================================
void publishThingSpeak() {
  if (isnan(insideTemp) || isnan(outsideTemp)) return;

  HTTPClient http;
  String url = String("http://") + TS_HOST + "/update";
  http.begin(url);
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");

  String post = "api_key=" + String(TS_WRITE_KEY)
              + "&field1=" + String(insideTemp, 2)
              + "&field2=" + String(outsideTemp, 2)
              + "&field3=" + String(setpoint, 2)
              + "&field4=" + String(relayState ? 1 : 0);

  int code = http.POST(post);
  Serial.printf("ThingSpeak publish: HTTP %d\n", code);
  http.end();
}

void readRemoteSetpoint() {
  // Son 2 dk içinde web'den ayarlandıysa cloud'a öncelik verme
  if (millis() - lastLocalSet < LOCAL_OVERRIDE) return;

  HTTPClient http;
  String url = String("http://") + TS_HOST + "/channels/" + String(TS_CHANNEL)
             + "/fields/3/last.txt?api_key=" + String(TS_READ_KEY);
  http.begin(url);
  int code = http.GET();
  if (code == 200) {
    String body = http.getString(); body.trim();
    float v = body.toFloat();
    if (!isnan(v) && v >= SETPOINT_MIN && v <= SETPOINT_MAX
        && fabs(v - setpoint) > 0.05) {
      Serial.printf("Cloud setpoint: %.2f\n", v);
      setpoint = v;
    }
  }
  http.end();
}

// ============================================================
//                        WEB SUNUCU
// ============================================================
void handleRoot() {
  server.send(200, "text/html; charset=utf-8", HTML_PAGE);
}

void handleSet() {
  if (!server.hasArg("v")) {
    server.send(400, "text/plain", "Eksik 'v'");
    return;
  }
  float v = server.arg("v").toFloat();
  if (v < SETPOINT_MIN || v > SETPOINT_MAX) {
    server.send(400, "text/plain", "Aralık dışı");
    return;
  }
  setpoint = v;
  lastLocalSet = millis();
  Serial.printf("Web setpoint: %.2f\n", setpoint);
  server.send(200, "text/plain", "OK");
}

void handleStatus() {
  StaticJsonDocument<256> doc;
  doc["inside"]   = isnan(insideTemp)  ? -127.0 : insideTemp;
  doc["outside"]  = isnan(outsideTemp) ? -127.0 : outsideTemp;
  doc["setpoint"] = setpoint;
  doc["relay"]    = relayState;
  doc["age"]      = (millis() - lastValidInside) / 1000;
  doc["cycles"]   = cycleCount;
  doc["ip"]       = WiFi.localIP().toString();
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}


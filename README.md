# 🧊 Buzdolabı Termostat — ESP32 + 2× DS18B20

ESP-WROOM-32 tabanlı, 2 sensörlü (iç + dış), kompresör korumalı, WiFi kontrollü ve ThingSpeak üzerinden uzaktan izlenebilen buzdolabı termostat.

## 📁 Dosyalar

| Dosya | Açıklama |
|------|----------|
| `termostat.ino` | Ana Arduino kodu — ESP32'ye yüklenecek |
| `secrets.h` | WiFi ve ThingSpeak kimlik bilgileri (kendinizinkiyle değiştirin) |
| `README.md` | Bu dosya |

## 🛠 Donanım

- ESP-WROOM-32 DevKit
- 2× DS18B20 (su geçirmez prob)
- 5V opto-izoleli röle modülü (en az 10A / 250VAC)
- 4.7 kΩ direnç (1-Wire pull-up)
- 5V micro-USB adaptör

## 🔌 Bağlantı

| Pin | Bileşen |
|-----|---------|
| **GPIO 4** | DS18B20 DATA (her iki sensör aynı hat) |
| **GPIO 26** | Röle IN |
| **3.3V** | DS18B20 VCC + 4.7kΩ pull-up |
| **GND** | Ortak toprak |
| **5V** | Röle modülü VCC |

## ⚙️ Kurulum

1. **Arduino IDE** → `Tools → Board → ESP32 Dev Module`
2. **Kütüphaneler** (Library Manager):
   - `OneWire` (Paul Stoffregen)
   - `DallasTemperature` (Miles Burton)
   - `ArduinoJson` v6.x (Benoit Blanchon)
3. **`secrets.h`** dosyasını aç ve şunları doldur:
   - `WIFI_SSID`, `WIFI_PASSWORD`
   - `TS_WRITE_KEY`, `TS_READ_KEY`, `TS_CHANNEL`
4. **Yükle** ve Serial Monitor'u aç (115200 baud).
5. İlk çalıştırmada sensör adresleri yazılır. İç/dış ters olduysa `termostat.ino` içinde `sensors.getAddress(insideSensor, 0)` ve `sensors.getAddress(outsideSensor, 1)` satırlarının 0/1'ini yer değiştir.

## ☁️ ThingSpeak Kurulumu

1. https://thingspeak.com adresinden ücretsiz hesap aç
2. **Channels → New Channel** → 4 alanı etkinleştir:
   - Field 1: İç sıcaklık
   - Field 2: Dış sıcaklık
   - Field 3: Setpoint (uzaktan ayarlanabilir)
   - Field 4: Röle durumu
3. **API Keys** sekmesinden Write Key, Read Key ve Channel ID'yi `secrets.h`'e yaz

## 📱 Erişim

- **Yerel ağ:** `http://termostat.local` (mDNS) veya IP adresi
- **Uzaktan:** `https://api.thingspeak.com/channels/CHANNEL_ID/feeds.json?api_key=READ_KEY&results=1`

## 🛡 Kompresör Koruması

| Katman | Parametre | Açıklama |
|--------|-----------|----------|
| Histerezis | ±0.5°C | Setpoint ± 0.5 bandında gereksiz salınımı önler |
| Min. Açık Süre | 3 dk | Kısa döngü önleme |
| Min. Kapalı Süre | 5 dk | Kalkış akımı soğuma süresi |
| Sensör Arızası | 90 sn | Sensör verisi yoksa röle KAPALI |

## 📱 iPhone Kestirmeleri

### Sıcaklık Görüntüleme
- **Get Contents of URL**
  - URL: `https://api.thingspeak.com/channels/CHANNEL_ID/feeds.json?api_key=READ_KEY&results=1`
- **Get Dictionary Value** → `feeds[0].field1`, `feeds[0].field2`
- **Show Alert** → "İç: %{iç}°C, Dış: %{dış}°C"

### Uzaktan Sıcaklık Ayarı
- **Ask for Input** (Number)
- **Get Contents of URL**
  - URL: `https://api.thingspeak.com/update`
  - Method: POST
  - Headers: `Content-Type: application/x-www-form-urlencoded`
  - Body: `api_key=WRITE_KEY&field3=15.0`

### Otomatik Alarm (Personal Automation)
- **Time of Day** → her saat başı
- **Get Contents of URL** (yukarıdaki sıcaklık okuma)
- **If** `feeds[0].field1 > 15` → **Send Notification** "⚠️ Sıcaklık yüksek!"

## ⚠️ Güvenlik

- 220V bağlantıları yaparken elektriği kes
- Röle kontakları için en az 10A / 250VAC modül kullan
- ESP32 + röle dolap **dışında** kalmalı; sensör kablosu kapak contasından geçirilebilir
- Bu proje WiFi kaybında yerel kontrolü sürdürür, ancak uzaktan izleme yapılamaz

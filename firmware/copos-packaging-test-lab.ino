/*
 * copos-packaging-test-lab.ino
 * CoPoS 封裝測試實驗室 — ESP32 量測治具韌體 (MIT)
 * 量測: MAX31855 熱電偶(封裝表面溫), SHT31 環境溫濕, INA219 加熱功率,
 *       位移/翹曲類比感測, 門開關聯鎖; 計算熱阻估算與翹曲變化
 * 通訊: Wi-Fi + MQTT, 序列埠 CSV 輸出 (t_ms,temp_c,rh,warpage_um,power_w)
 * 函式庫: Adafruit MAX31855/SHT31/INA219, PubSubClient
 * 安全: 加熱治具須有獨立過溫切斷與聯鎖; 本韌體不取代實驗室 SOP/校正。
 */
#include <WiFi.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <Adafruit_SHT31.h>
#include <Adafruit_INA219.h>
#include <Adafruit_MAX31855.h>

const char* WIFI_SSID = "YOUR_SSID";
const char* WIFI_PASS = "YOUR_PASSWORD";
const char* MQTT_HOST = "192.168.1.10";
const char* TOPIC = "copos/test-lab";
#define PIN_TC_CS 5
#define PIN_TC_DO 19
#define PIN_TC_CLK 18
#define PIN_WARP 34      // 位移感測類比, 依治具校正 um/V
#define PIN_DOOR 26      // 門開關, LOW=關閉
#define PIN_HEATER_EN 27 // 加熱致能 (經固態繼電器, 需硬體聯鎖)
const float TEMP_LIMIT_C = 150.0;   // 依封裝/治具規格
const float WARP_UM_PER_VOLT = 100.0;
const float AMBIENT_REF_C = 25.0;

Adafruit_SHT31 sht31; Adafruit_INA219 ina219;
Adafruit_MAX31855 tc(PIN_TC_CLK, PIN_TC_CS, PIN_TC_DO);
WiFiClient net; PubSubClient mqtt(net);
unsigned long lastReport = 0; float warpZeroV = -1;

void setup() {
  Serial.begin(115200); Wire.begin();
  pinMode(PIN_DOOR, INPUT_PULLUP);
  pinMode(PIN_HEATER_EN, OUTPUT); digitalWrite(PIN_HEATER_EN, LOW);
  sht31.begin(0x44); ina219.begin(); tc.begin();
  WiFi.mode(WIFI_STA); WiFi.begin(WIFI_SSID, WIFI_PASS);
  mqtt.setServer(MQTT_HOST, 1883);
  Serial.println("t_ms,temp_c,amb_c,rh,warpage_um,power_w,rth_c_per_w");
}
void loop() {
  if (WiFi.status() == WL_CONNECTED && !mqtt.connected()) mqtt.connect("copos-lab");
  mqtt.loop();
  if (millis() - lastReport < 1000) return;
  lastReport = millis();
  double tempC = tc.readCelsius();
  float ambC = sht31.readTemperature(), rh = sht31.readHumidity();
  float warpV = analogRead(PIN_WARP) / 4095.0 * 3.3;
  if (warpZeroV < 0) warpZeroV = warpV; // 開機歸零, 正式量測前以標準片校正
  float warpageUm = (warpV - warpZeroV) * WARP_UM_PER_VOLT;
  float powerW = ina219.getBusVoltage_V() * ina219.getCurrent_mA() / 1000.0;
  float rth = (powerW > 0.1) ? (tempC - ambC) / powerW : -1; // 熱阻估算 C/W
  bool doorClosed = digitalRead(PIN_DOOR) == LOW;
  bool fault = isnan(tempC) || tempC > TEMP_LIMIT_C || !doorClosed;
  digitalWrite(PIN_HEATER_EN, fault ? LOW : HIGH); // 異常立即斷加熱
  char msg[256];
  snprintf(msg, sizeof(msg),
    "{\"temp_c\":%.1f,\"amb_c\":%.1f,\"rh\":%.1f,\"warpage_um\":%.1f,\"power_w\":%.2f,\"rth\":%.2f,\"fault\":%s}",
    tempC, ambC, rh, warpageUm, powerW, rth, fault ? "true" : "false");
  Serial.printf("%lu,%.1f,%.1f,%.1f,%.1f,%.2f,%.2f\n",
    millis(), tempC, ambC, rh, warpageUm, powerW, rth);
  if (mqtt.connected()) mqtt.publish(TOPIC, msg);
}

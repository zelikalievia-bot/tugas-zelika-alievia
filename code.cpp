#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#define PIN_GAS 34
#define PIN_BUZZER 25

Adafruit_SSD1306 oled(128, 64, &Wire, -1);

float gas = 0, arus = 0, filterAdc = 0;
bool bahaya = false;
unsigned long waktu = 0;

void bacaGas() {
  int adc = analogRead(PIN_GAS);
  filterAdc = filterAdc + (adc - filterAdc) * 0.25;   // perhalus noise
  gas = filterAdc * 100.0 / 4095.0;

  if (gas < 3) gas = 0;                                // deadzone bawah
  if (gas > 97) gas = 100;                             // deadzone atas
}

void hitungArus() {
  float target = gas * 0.3;                            // maks 30 A saat gas 100%
  arus = arus + (target - arus) * 0.15;                // efek lag arus
  if (gas == 0 && arus < 0.1) arus = 0;
}

void cekAlarm() {
  if (arus > 25) bahaya = true;                        // nyala di > 25 A
  if (arus < 22) bahaya = false;                       // mati di < 22 A
}

void bunyiAlarm() {
  if (bahaya && (millis() / 200) % 2 == 0) {
    tone(PIN_BUZZER, 2200);
  } else {
    noTone(PIN_BUZZER);
  }
}

void tampilOLED() {
  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(2);
  oled.setCursor(0, 0);
  oled.print((int)gas);
  oled.println("%");

  oled.setTextSize(1);
  oled.print("Arus: ");
  oled.print(arus, 1);
  oled.println(" A");
  oled.println(bahaya ? "OVER CURRENT!" : "AMAN");
  oled.display();
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUZZER, OUTPUT);
  analogReadResolution(12);
  Wire.begin(21, 22);
  oled.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  Serial.println("waktu_ms,gas,arus,status");
}

void loop() {
  if (millis() - waktu >= 100) {
    waktu = millis();
    bacaGas();
    hitungArus();
    cekAlarm();
    bunyiAlarm();
    tampilOLED();

    Serial.print(waktu);
    Serial.print(",");
    Serial.print(gas, 1);
    Serial.print(",");
    Serial.print(arus, 1);
    Serial.println(bahaya ? ",OVER_CURRENT" : ",NORMAL");
  }
}
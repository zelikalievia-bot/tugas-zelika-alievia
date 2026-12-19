#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ===================== KONSTANTA KONFIGURASI =====================
constexpr uint8_t PIN_THROTTLE      = 34;     // ADC1 input-only (SIG potensiometer)
constexpr uint8_t PIN_BUZZER        = 25;     // Pin PWM/frekuensi (kabel merah buzzer +)
constexpr uint8_t PIN_I2C_SDA       = 21;     // SDA OLED
constexpr uint8_t PIN_I2C_SCL       = 22;     // SCL OLED

constexpr uint8_t SCREEN_WIDTH      = 128;
constexpr uint8_t SCREEN_HEIGHT     = 64;
constexpr int8_t  OLED_RESET        = -1;
constexpr uint8_t OLED_ADDR         = 0x3C;   // Ganti ke 0x3D jika layar tidak muncul

constexpr int     ADC_MAX_VALUE     = 4095;   // Resolusi ADC 12-bit ESP32
constexpr uint8_t ADC_SAMPLES       = 16;     // Jumlah sampel rata-rata
constexpr float   DEADZONE_LOW_PCT  = 3.0f;   // Di bawah ini dianggap 0%
constexpr float   DEADZONE_HIGH_PCT = 97.0f;  // Di atas ini dianggap 100%

constexpr float   MAX_CURRENT_A     = 30.0f;  // Arus puncak saat throttle 100%
constexpr float   CURRENT_LAG_ALPHA = 0.12f;  // Faktor efek lag (0..1)
constexpr float   OVERCURRENT_ON_A  = 25.0f;  // Ambang aktif alarm
constexpr float   OVERCURRENT_OFF_A = 22.0f;  // Ambang mati alarm (histeresis)

constexpr unsigned long SAMPLE_INTERVAL_MS  = 50;    // Baca & hitung tiap 50 ms
constexpr unsigned long DISPLAY_INTERVAL_MS = 100;   // Refresh OLED tiap 100 ms
constexpr unsigned long SERIAL_INTERVAL_MS  = 250;   // Kirim CSV tiap 250 ms
constexpr unsigned long BUZZER_TOGGLE_MS    = 180;   // Pola putus-putus buzzer
constexpr unsigned int  BUZZER_FREQ_HZ      = 2200;  // Frekuensi alarm (Hz)

// ===================== STATE GLOBAL =====================
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

float throttlePct       = 0.0f;
float batteryCurrentA   = 0.0f;
bool  overCurrentActive = false;

bool  buzzerToneOn      = false;
bool  blinkBannerState  = false;

unsigned long lastSampleMs  = 0;
unsigned long lastDisplayMs = 0;
unsigned long lastSerialMs  = 0;
unsigned long lastBuzzerMs  = 0;

// ===================== DEKLARASI FUNGSI =====================
float terapkanDeadzone(float rawPct);
float bacaThrottlePersen();
float hitungArusBertahap(float targetCurrentA, float currentPrevA, float throttleNowPct);
void  cekOverCurrentHisteresis(float currentA, bool &alarmState);
void  aturBuzzer(bool alarmState, unsigned long nowMs);
void  gambarLayarOLED(float throttle, float currentA, bool alarmState, bool blinkOn);
void  kirimSerialCSV(unsigned long nowMs, float throttle, float currentA, bool alarmState);

void setup() {
  Serial.begin(115200);
  pinMode(PIN_THROTTLE, INPUT);
  pinMode(PIN_BUZZER, OUTPUT);

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);

  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    Serial.println("ERROR: OLED SSD1306 tidak terdeteksi");
    while (true) {
      delay(1000);
    }
  }

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 24);
  display.println("ECO-THROTTLE READY");
  display.display();

  Serial.println("waktu_ms,throttle_pct,arus_a,status");
}

void loop() {
  const unsigned long nowMs = millis();

  if (nowMs - lastSampleMs >= SAMPLE_INTERVAL_MS) {
    lastSampleMs = nowMs;
    throttlePct = bacaThrottlePersen();
    const float targetCurrentA = (throttlePct / 100.0f) * MAX_CURRENT_A;
    batteryCurrentA = hitungArusBertahap(targetCurrentA, batteryCurrentA, throttlePct);
    cekOverCurrentHisteresis(batteryCurrentA, overCurrentActive);
  }

  aturBuzzer(overCurrentActive, nowMs);

  if (nowMs - lastDisplayMs >= DISPLAY_INTERVAL_MS) {
    lastDisplayMs = nowMs;
    gambarLayarOLED(throttlePct, batteryCurrentA, overCurrentActive, blinkBannerState);
  }

  if (nowMs - lastSerialMs >= SERIAL_INTERVAL_MS) {
    lastSerialMs = nowMs;
    kirimSerialCSV(nowMs, throttlePct, batteryCurrentA, overCurrentActive);
  }
}

// ===================== IMPLEMENTASI FUNGSI =====================
float terapkanDeadzone(float rawPct) {
  if (rawPct <= DEADZONE_LOW_PCT) {
    return 0.0f;
  }
  if (rawPct >= DEADZONE_HIGH_PCT) {
    return 100.0f;
  }
  return ((rawPct - DEADZONE_LOW_PCT) / (DEADZONE_HIGH_PCT - DEADZONE_LOW_PCT)) * 100.0f;
}

float bacaThrottlePersen() {
  uint32_t sumAdc = 0;
  for (uint8_t i = 0; i < ADC_SAMPLES; i++) {
    sumAdc += static_cast<uint32_t>(analogRead(PIN_THROTTLE));
  }
  const float avgAdc = static_cast<float>(sumAdc) / static_cast<float>(ADC_SAMPLES);
  const float rawPct = (avgAdc / static_cast<float>(ADC_MAX_VALUE)) * 100.0f;
  return terapkanDeadzone(rawPct);
}

float hitungArusBertahap(float targetCurrentA, float currentPrevA, float throttleNowPct) {
  float nextCurrentA = currentPrevA + CURRENT_LAG_ALPHA * (targetCurrentA - currentPrevA);
  if (throttleNowPct <= 0.0f && nextCurrentA < 0.05f) {
    nextCurrentA = 0.0f;
  }
  return nextCurrentA;
}

void cekOverCurrentHisteresis(float currentA, bool &alarmState) {
  if (!alarmState && currentA > OVERCURRENT_ON_A) {
    alarmState = true;
  } else if (alarmState && currentA < OVERCURRENT_OFF_A) {
    alarmState = false;
  }
}

void aturBuzzer(bool alarmState, unsigned long nowMs) {
  if (!alarmState) {
    if (buzzerToneOn) {
      noTone(PIN_BUZZER);
      buzzerToneOn = false;
    }
    blinkBannerState = false;
    return;
  }

  if (nowMs - lastBuzzerMs >= BUZZER_TOGGLE_MS) {
    lastBuzzerMs = nowMs;
    buzzerToneOn = !buzzerToneOn;
    blinkBannerState = buzzerToneOn;

    if (buzzerToneOn) {
      tone(PIN_BUZZER, BUZZER_FREQ_HZ);
    } else {
      noTone(PIN_BUZZER);
    }
  }
}

void gambarLayarOLED(float throttle, float currentA, bool alarmState, bool blinkOn) {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  // Baris atas: arus baterai (1 desimal) & status
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print("I: ");
  display.print(currentA, 1);
  display.print(" A");

  display.setCursor(86, 0);
  display.print(alarmState ? "OC!" : "OK");

  // Angka throttle besar
  display.setTextSize(3);
  display.setCursor(0, 13);
  display.print(static_cast<int>(round(throttle)));
  display.print("%");

  // Bar visual throttle
  constexpr int barX = 0;
  constexpr int barY = 42;
  constexpr int barW = 128;
  constexpr int barH = 8;
  display.drawRect(barX, barY, barW, barH, SSD1306_WHITE);

  const int fillW = static_cast<int>((throttle / 100.0f) * (barW - 4));
  if (fillW > 0) {
    display.fillRect(barX + 2, barY + 2, fillW, barH - 4, SSD1306_WHITE);
  }

  // Banner OVER CURRENT berkedip
  if (alarmState && blinkOn) {
    display.fillRect(0, 53, 128, 11, SSD1306_WHITE);
    display.setTextColor(SSD1306_BLACK);
    display.setTextSize(1);
    display.setCursor(22, 55);
    display.print("OVER CURRENT!");
  }

  display.display();
}

void kirimSerialCSV(unsigned long nowMs, float throttle, float currentA, bool alarmState) {
  Serial.print(nowMs);
  Serial.print(",");
  Serial.print(throttle, 1);
  Serial.print(",");
  Serial.print(currentA, 1);
  Serial.print(",");
  Serial.println(alarmState ? "OVER_CURRENT" : "NORMAL");
}
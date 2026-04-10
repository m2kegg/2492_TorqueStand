/*
 * Управление шаговым двигателем через аппаратный Timer1 (CTC + Toggle)
 * CLK = пин 9 (OC1A) — аппаратный, loop() не нагружается
 * 150 кГц: OCR1A = (16 000 000 / (2 * 150 000)) - 1 = 52
 */

#define EN_PIN      4
#define DIR_PIN     10
#define MS1_PIN     5
#define MS2_PIN     6
#define SENSOR_PIN  A0
#define BUT_EN      2
#define BUT_DIR     3
#define BTN_DEB_MS  50

const bool EN_ACTIVE_LEVEL = LOW;

// Диапазон частот (Гц)
const uint32_t FREQ_MIN = 0;       // ~0.5 RPM при 200 шагах
const uint32_t FREQ_MAX = 50000;    // 150 кГц

bool motorEnabled = false;
bool dirState     = true;

struct ButtonState {
  bool lastRaw = false;
  bool stable  = false;
  unsigned long tmr = 0;
};
ButtonState btnEnState;
ButtonState btnDirState;

// ---------- Таймер ----------

void timerStop() {
  TCCR1A = 0;
  TCCR1B = 0;
  TCNT1  = 0;
  // Пин 9 в LOW вручную
  PORTB &= ~(1 << 1);
}

void timerSetFreq(uint32_t freqHz) {
  // OCR1A = F_CPU / (2 * prescaler * freq) - 1
  // prescaler = 1 → диапазон 122 Гц … 8 МГц
  if (freqHz < 1) { timerStop(); return; }

  uint32_t ocr = (F_CPU / (2UL * freqHz)) - 1;

  if (ocr > 65535) ocr = 65535;   // ниже минимума — просто медленно
  if (ocr < 1)     ocr = 1;       // выше 8 МГц — ограничиваем

  TCCR1A = (1 << COM1A0);                      // Toggle OC1A (пин 9)
  TCCR1B = (1 << WGM12) | (1 << CS10);        // CTC, prescaler = 1
  OCR1A  = (uint16_t)ocr;
}

// ---------- Кнопки ----------

bool readButtonPressed(uint8_t pin, ButtonState &btn) {
  bool raw = !digitalRead(pin);
  if (raw != btn.lastRaw) {
    btn.lastRaw = raw;
    btn.tmr = millis();
  }
  if ((millis() - btn.tmr) >= BTN_DEB_MS) {
    if (btn.stable != raw) {
      btn.stable = raw;
      if (btn.stable) return true;
    }
  }
  return false;
}

// ---------- Мотор ----------

void setEnable(bool en) {
  digitalWrite(EN_PIN, en ? EN_ACTIVE_LEVEL : !EN_ACTIVE_LEVEL);
}

void setDirection(bool dir) {
  digitalWrite(DIR_PIN, dir ? HIGH : LOW);
}

// ---------- Setup ----------

void setup() {
  pinMode(9,        OUTPUT);   // OC1A — CLK (Timer1 управляет этим пином)
  pinMode(DIR_PIN,  OUTPUT);
  pinMode(EN_PIN,   OUTPUT);
  pinMode(MS1_PIN,  OUTPUT);
  pinMode(MS2_PIN,  OUTPUT);
  pinMode(BUT_EN,   INPUT_PULLUP);
  pinMode(BUT_DIR,  INPUT_PULLUP);

  digitalWrite(MS1_PIN, LOW);
  digitalWrite(EN_PIN, HIGH);
  digitalWrite(MS2_PIN, LOW);
  digitalWrite(9,       LOW);

  setDirection(dirState);
  setEnable(false);
  timerStop();

  Serial.begin(9600);
  Serial.println("Ready. EN=OFF");
}

// ---------- Loop ----------

void loop() {

  // Кнопка Enable
  if (readButtonPressed(BUT_EN, btnEnState)) {
    motorEnabled = !motorEnabled;
    setEnable(motorEnabled);
    if (!motorEnabled) {
      timerStop();
      Serial.println("Motor OFF");
    } else {
      Serial.println("Motor ON");
    }
  }

  // Кнопка Direction
  if (readButtonPressed(BUT_DIR, btnDirState)) {
    dirState = !dirState;
    setDirection(dirState);
    Serial.print("DIR=");
    Serial.println(dirState);
  }

  // Потенциометр → частота
  int adc = analogRead(SENSOR_PIN);
  uint32_t freqHz = FREQ_MIN + (uint32_t)((float)adc / 1023.0f * (FREQ_MAX - FREQ_MIN));

  if (motorEnabled) {
    timerSetFreq(freqHz);
  }

  // Редкий вывод
  static unsigned long lastPrintMs = 0;
  if (millis() - lastPrintMs >= 300) {
    lastPrintMs = millis();
    float rpm = (freqHz / 200.0f) * 60.0f;    // при 200 шагов/об
    Serial.print("EN="); Serial.print(motorEnabled);
    Serial.print(" DIR="); Serial.print(dirState);
    Serial.print(" ADC="); Serial.print(adc);
    Serial.print(" Hz="); Serial.print(freqHz);
    Serial.print(" RPM="); Serial.println(rpm, 1);
  }
}
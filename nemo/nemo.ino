/*
 * Stepper motor control via hardware Timer1 (CTC + toggle on OC1A / pin 9).
 * Manual mode: buttons + potentiometer.
 * Program mode: serial KEY=VALUE protocol, buttons and potentiometer are ignored.
 */

#include <Arduino.h>
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define OUT_PIN   9
#define EN_PIN    10
#define DIR_PIN   8

#define POT_PIN   A0
#define BTN_EN    13
#define BTN_DIR   12

static const bool EN_ACTIVE_LEVEL = LOW;
static const uint16_t DEFAULT_STEPS_PER_REV = 200;
static const uint32_t MAX_STEP_FREQ_HZ = 50000UL;
static const uint32_t BTN_DEB_MS = 50;

static const float RPM_DIFF_THRESHOLD = 20.0f;
static const float RPM_CORR_ALPHA = 0.25f;
static const float RPM_CORR_MIN = 0.25f;
static const float RPM_CORR_MAX = 4.0f;

enum ControlMode {
  MODE_MANUAL = 0,
  MODE_PROGRAM = 1
};

struct ButtonState {
  bool lastRaw = false;
  bool stable = false;
  unsigned long tmr = 0;
};

ControlMode controlMode = MODE_MANUAL;
bool motorEnabled = false;
bool dirState = true;

uint16_t stepsPerRev = DEFAULT_STEPS_PER_REV;
float filteredADC = 0.0f;
float rpmManualTarget = 0.0f;
float rpmProgramTarget = 0.0f;
float rpmEffectiveTarget = 0.0f;
float rpmReal = 0.0f;
float rpmCorrection = 1.0f;
uint32_t currentFreq = 0;

char serialLine[128];
uint8_t serialPos = 0;

ButtonState btnEnState;
ButtonState btnDirState;

float clampFloat(float value, float minValue, float maxValue) {
  if (value < minValue) return minValue;
  if (value > maxValue) return maxValue;
  return value;
}

float trimFloat(float value) {
  if (fabs(value) < 0.000001f) return 0.0f;
  return value;
}

char *trimInPlace(char *s) {
  while (*s && isspace((unsigned char)*s)) s++;

  char *end = s + strlen(s);
  while (end > s && isspace((unsigned char)*(end - 1))) end--;
  *end = '\0';
  return s;
}

void toUpperInPlace(char *s) {
  while (*s) {
    *s = (char)toupper((unsigned char)*s);
    s++;
  }
}

bool parseFloatValue(const char *s, float &outValue) {
  if (s == nullptr || *s == '\0') return false;

  bool hasDigit = false;
  for (const char *p = s; *p; ++p) {
    char c = *p;
    if (isdigit((unsigned char)c)) {
      hasDigit = true;
      continue;
    }
    if (c == '+' || c == '-' || c == '.' || c == 'e' || c == 'E') {
      continue;
    }
    return false;
  }

  if (!hasDigit) return false;

  outValue = (float)atof(s);
  return true;
}

bool parseLongValue(const char *s, long &outValue) {
  char *endPtr = nullptr;
  outValue = strtol(s, &endPtr, 10);
  return (endPtr != s);
}

uint32_t rpmToFreq(float rpm) {
  if (rpm <= 0.0f) return 0;

  float freq = (rpm * (float)stepsPerRev) / 60.0f;
  freq = clampFloat(freq, 0.0f, (float)MAX_STEP_FREQ_HZ);

  if (freq < 1.0f) return 0;
  return (uint32_t)(freq + 0.5f);
}

float freqToRpm(uint32_t freq) {
  if (freq == 0) return 0.0f;
  return ((float)freq * 60.0f) / (float)stepsPerRev;
}

void timerStop() {
  TCCR1A = 0;
  TCCR1B = 0;
  TCNT1 = 0;
  digitalWrite(OUT_PIN, LOW);
}

void timerSetFreq(uint32_t freqHz) {
  if (freqHz == 0) {
    timerStop();
    return;
  }

  uint32_t ocr = (F_CPU / (2UL * freqHz)) - 1;
  if (ocr < 1) ocr = 1;
  if (ocr > 65535UL) ocr = 65535UL;

  TCCR1A = (1 << COM1A0);
  TCCR1B = (1 << WGM12) | (1 << CS10);
  OCR1A = (uint16_t)ocr;
}

void setEnable(bool enabled) {
  digitalWrite(EN_PIN, enabled ? EN_ACTIVE_LEVEL : !EN_ACTIVE_LEVEL);
}

void setDirection(bool dir) {
  digitalWrite(DIR_PIN, dir ? HIGH : LOW);
}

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


void printStatus() {
  Serial.print("MODE=");
  Serial.print(controlMode == MODE_PROGRAM ? "PROGRAM" : "MANUAL");
  Serial.print(" EN=");
  Serial.print(motorEnabled ? 1 : 0);
  Serial.print(" DIR=");
  Serial.print(dirState ? 1 : 0);
  Serial.print(" STEPS=");
  Serial.print(stepsPerRev);
  Serial.print(" RPM_MAN=");
  Serial.print(rpmManualTarget, 1);
  Serial.print(" RPM_SET=");
  Serial.print(rpmProgramTarget, 1);
  Serial.print(" RPM_EFF=");
  Serial.print(rpmEffectiveTarget, 1);
  Serial.print(" RPM_REAL=");
  Serial.print(rpmReal, 1);
  Serial.print(" CORR=");
  Serial.print(rpmCorrection, 4);
  Serial.print(" HZ=");
  Serial.println(currentFreq);
}

void applyMotorOutput() {
  float targetRpm = (controlMode == MODE_PROGRAM)
                      ? (rpmProgramTarget * rpmCorrection)
                      : rpmManualTarget;

  rpmEffectiveTarget = trimFloat(targetRpm);

  if (!motorEnabled || rpmEffectiveTarget <= 0.0f) {
    currentFreq = 0;
    timerStop();
    return;
  }

  uint32_t freq = rpmToFreq(rpmEffectiveTarget);
  if (freq != currentFreq) {
    currentFreq = freq;
    timerSetFreq(currentFreq);
  }
}

void updateManualTarget() {
  int raw = analogRead(POT_PIN);
  filteredADC = filteredADC * 0.90f + (float)raw * 0.10f;

  float maxRpm = freqToRpm(MAX_STEP_FREQ_HZ);
  rpmManualTarget = ((float)filteredADC / 1023.0f) * maxRpm;
}

void updateRpmCorrection() {
  if (controlMode != MODE_PROGRAM) return;
  if (!motorEnabled) return;
  if (rpmProgramTarget <= 0.1f) return;
  if (rpmReal <= 0.1f) return;

  float diff = fabsf(rpmReal - rpmProgramTarget);
  if (diff <= RPM_DIFF_THRESHOLD) return;

  float desiredCorrection = rpmCorrection * (rpmProgramTarget / rpmReal);
  desiredCorrection = clampFloat(desiredCorrection, RPM_CORR_MIN, RPM_CORR_MAX);
  rpmCorrection += RPM_CORR_ALPHA * (desiredCorrection - rpmCorrection);
  rpmCorrection = clampFloat(rpmCorrection, RPM_CORR_MIN, RPM_CORR_MAX);

  applyMotorOutput();

  Serial.print("OK CORR=");
  Serial.println(rpmCorrection, 4);
}

void handleCommand(char *line) {
  char *cmd = trimInPlace(line);
  if (cmd[0] == '\0') return;

  toUpperInPlace(cmd);

  if (!strcmp(cmd, "HELP")) {
    Serial.println("CMD: MODE=MANUAL|PROGRAM, EN=0|1, DIR=0|1, RPM=<float>, REAL_RPM=<float>, STEPS=<int>, STATUS");
    return;
  }

  if (!strcmp(cmd, "STATUS")) {
    printStatus();
    return;
  }

  char *eq = strchr(cmd, '=');
  if (!eq) {
    Serial.println("ERR: use KEY=VALUE");
    return;
  }

  *eq = '\0';
  char *key = trimInPlace(cmd);
  char *val = trimInPlace(eq + 1);

  if (!strcmp(key, "MODE")) {
    if (!strcmp(val, "MANUAL")) {
      controlMode = MODE_MANUAL;
      rpmProgramTarget = 0.0f;
      rpmReal = 0.0f;
      rpmEffectiveTarget = 0.0f;
      rpmCorrection = 1.0f;
      applyMotorOutput();
      Serial.println("OK MODE=MANUAL");
      return;
    }

    if (!strcmp(val, "PROGRAM")) {
      controlMode = MODE_PROGRAM;
      rpmManualTarget = 0.0f;
      applyMotorOutput();
      Serial.println("OK MODE=PROGRAM");
      return;
    }

    Serial.println("ERR: MODE must be MANUAL or PROGRAM");
    return;
  }

  controlMode = MODE_PROGRAM;

  if (!strcmp(key, "EN")) {
    long v = 0;
    if (!parseLongValue(val, v) || (v != 0 && v != 1)) {
      Serial.println("ERR: EN must be 0 or 1");
      return;
    }

    motorEnabled = (v == 1);
    setEnable(motorEnabled);
    applyMotorOutput();
    Serial.print("OK EN=");
    Serial.println(motorEnabled ? 1 : 0);
    return;
  }

  if (!strcmp(key, "DIR")) {
    long v = 0;
    if (!parseLongValue(val, v) || (v != 0 && v != 1)) {
      Serial.println("ERR: DIR must be 0 or 1");
      return;
    }

    dirState = (v == 1);
    setDirection(dirState);
    Serial.print("OK DIR=");
    Serial.println(dirState ? 1 : 0);
    return;
  }

  if (!strcmp(key, "RPM")) {
    float v = 0.0f;
    if (!parseFloatValue(val, v) || v < 0.0f) {
      Serial.println("ERR: RPM must be >= 0");
      return;
    }

    // Reset correction when a new setpoint arrives — stale factor from
    // the previous step would cause immediate overshoot.
    if (fabsf(v - rpmProgramTarget) > 1.0f) {
      rpmCorrection = 1.0f;
      rpmReal = 0.0f;
    }
    rpmProgramTarget = v;
    applyMotorOutput();
    Serial.print("OK RPM=");
    Serial.println(rpmProgramTarget, 1);
    return;
  }

  if (!strcmp(key, "REAL_RPM")) {
    float v = 0.0f;
    if (!parseFloatValue(val, v) || v < 0.0f) {
      Serial.println("ERR: REAL_RPM must be >= 0");
      return;
    }

    rpmReal = v;
    updateRpmCorrection();
    Serial.print("OK REAL_RPM=");
    Serial.println(rpmReal, 1);
    return;
  }

  if (!strcmp(key, "STEPS")) {
    long v = 0;
    if (!parseLongValue(val, v) || v < 1 || v > 65535) {
      Serial.println("ERR: STEPS must be 1..65535");
      return;
    }

    stepsPerRev = (uint16_t)v;
    applyMotorOutput();
    Serial.print("OK STEPS=");
    Serial.println(stepsPerRev);
    return;
  }

  Serial.println("ERR: unknown command");
}

void pollSerial() {
  while (Serial.available() > 0) {
    char c = (char)Serial.read();

    if (c == '\n' || c == '\r') {
      if (serialPos > 0) {
        serialLine[serialPos] = '\0';
        handleCommand(serialLine);
        serialPos = 0;
      }
      continue;
    }

    if (serialPos < sizeof(serialLine) - 1) {
      serialLine[serialPos++] = c;
    } else {
      serialPos = 0;
      Serial.println("ERR: line too long");
    }
  }
}

void pollButtons() {
  if (controlMode != MODE_MANUAL) return;

  if (readButtonPressed(BTN_EN, btnEnState)) {
    motorEnabled = !motorEnabled;
    setEnable(motorEnabled);
    applyMotorOutput();
  }

  if (readButtonPressed(BTN_DIR, btnDirState)) {
    dirState = !dirState;
    setDirection(dirState);
  }
}

void setup() {
  pinMode(OUT_PIN, OUTPUT);
  pinMode(DIR_PIN, OUTPUT);
  pinMode(EN_PIN, OUTPUT);
  pinMode(BTN_EN, INPUT_PULLUP);
  pinMode(BTN_DIR, INPUT_PULLUP);
  digitalWrite(OUT_PIN, LOW);

  setDirection(dirState);
  setEnable(false);
  timerStop();

  Serial.begin(9600);
  Serial.println("READY MODE=MANUAL");
  Serial.println("Use HELP");
}

void loop() {
  pollSerial();

  if (controlMode == MODE_MANUAL) {
    updateManualTarget();
    pollButtons();
  }

  applyMotorOutput();
}

#include <Arduino.h>
#include "arm_math.h"
#include <math.h>
#include "Keyboard.h"

/*
  Purpose: Lightweight EEG/EOG feature extraction and control mapping.
  Notes: This sketch assumes stable sampling at 512 Hz and uses a modest
  FFT window (512) for bandpower estimation with exponential smoothing.
  The behavioral mapping is deliberately conservative (debounce + windows).
*/

// ------------------------- Key mapping -------------------------
#define KEY_FOCUS         'w'
#define KEY_DOUBLE_BLINK  'a'
#define KEY_TRIPLE_BLINK  'f'

// ---------------------- System configuration -------------------
#define SAMPLE_RATE       512
#define FFT_SIZE          512
#define BAUD_RATE         115200
#define INPUT_PIN         A0
#define LED_PIN           LED_BUILTIN
#define FW_VERSION        "0.2.0"

// #define DEBUG  // Compile-time switch for verbose segment telemetry

// -------------------- Envelope extraction ----------------------
#define ENVELOPE_WINDOW_MS 100
#define ENVELOPE_WINDOW_SIZE ((ENVELOPE_WINDOW_MS * SAMPLE_RATE) / 1000)

#define SEGMENT_SEC 1
#define SAMPLES_PER_SEGMENT (SAMPLE_RATE * SEGMENT_SEC)

// ------------------------ Detection gates ----------------------
// Focus trigger: lower = easier (earlier), higher = stricter (later).
// Typical range: ~5–20. Too low -> false focus; too high -> missed focus.
float betaThreshold = 3.3;
// Blink envelope window: widen or shift based on your EOG amplitude.
// Typical range: ~15–80 depending on electrode contact and gain.
// Lowering thresholds increases sensitivity (more blinks detected),
// but can also admit muscle artifacts.
float blinkLowerThreshold = 40.0;
float blinkUpperThreshold = 55.0;

// -------------------- Timing / debouncing ----------------------
// Focus debounce: larger = fewer repeat triggers; smaller = more responsive.
// Typical range: ~800–3000 ms depending on game/UI needs.
unsigned long focusDebounceMs = 2000;
// Blink debounce: larger = fewer double-counts; smaller = more sensitive.
// Typical range: ~100–300 ms.
unsigned long blinkDebounceMs = 200;
// Double/triple blink windows: larger = more forgiving timing; smaller = stricter.
// Typical range: ~300–900 ms.
unsigned long doubleBlinkWindowMs = 600;
unsigned long tripleBlinkWindowMs = 600;

// ------------------------ EEG band edges -----------------------
#define DELTA_LOW    0.5f
#define DELTA_HIGH   4.0f
#define THETA_LOW    4.0f
#define THETA_HIGH   8.0f
#define ALPHA_LOW    8.0f
#define ALPHA_HIGH   13.0f
#define BETA_LOW     13.0f
#define BETA_HIGH    30.0f
#define GAMMA_LOW    30.0f
#define GAMMA_HIGH   45.0f

// Smoothing: higher = smoother but slower; lower = faster but noisier.
#define SMOOTHING_FACTOR 0.63f
#define EPS              1e-7f

// -------------------- Optional instrumenting -------------------
#define ADC_CLIP_LOW   2
#define ADC_CLIP_HIGH  1021
#define BLINK_COOLDOWN_MS 150
#define EOG_SPIKE_LOG_DEBOUNCE_MS 200
#define FOCUS_TAP_DELAY_MS 50

// Calibration phases (seconds); used only when invoked via Serial.
#define CAL_RELAX_SEC 5
#define CAL_FOCUS_SEC 10
#define CAL_BLINK_SEC 10

// ---------------------- Ring buffer state ----------------------
#define BUFFER_SIZE 64
float eegRing[BUFFER_SIZE];
float eogRing[BUFFER_SIZE];
int ringWrite = 0;
int ringRead = 0;
int ringCount = 0;

// --------------------- Segment accumulation --------------------
float eegSegment[SAMPLES_PER_SEGMENT] = {0};
float eogSegment[SAMPLES_PER_SEGMENT] = {0};
uint16_t segmentIndex = 0;
unsigned long lastSegmentTimeMs = 0;

float eegAvg = 0, eogAvg = 0;
float eegMin = 0, eegMax = 0;
float eogMin = 0, eogMax = 0;

// ----------------------- Focus state ---------------------------
unsigned long lastFocusTime = 0;
bool focusKeyPressed = false;
float betaPercent = 0;

// ----------------------- Blink state ---------------------------
unsigned long lastBlinkTime = 0;
unsigned long firstBlinkTime = 0;
unsigned long secondBlinkTime = 0;
int blinkCount = 0;
float eogEnvelope = 0;

// -------------------- Envelope bookkeeping --------------------
float eogEnvelopeBuffer[ENVELOPE_WINDOW_SIZE] = {0};
int eogEnvelopeIndex = 0;
float eogEnvelopeSum = 0;

// ---------------------- FFT workspace --------------------------
float inputBuffer[FFT_SIZE];
float fftOutputBuffer[FFT_SIZE];
float powerSpectrum[FFT_SIZE / 2];

typedef struct {
  float delta, theta, alpha, beta, gamma, total;
} BandpowerResults;

BandpowerResults smoothedPowers = {0};
arm_rfft_fast_instance_f32 fftCtx;

// ----------------------- Debug controls ------------------------
bool debugForceFocus = false;
bool debugTelemetry = false;
bool debugEventLog = true;
bool debugCsvLog = false;
bool debugBlinkCooldown = false;

// ----------------------- Calibration ---------------------------
bool calibrationActive = false;
unsigned long calPhaseStartMs = 0;
float calMaxBeta = 0;
float calMaxEnvelope = 0;
enum CalibrationPhase { CAL_RELAX, CAL_FOCUS, CAL_BLINK };
CalibrationPhase calPhase = CAL_RELAX;

// ----------------------- Signal quality ------------------------
unsigned long segmentClipLow = 0;
unsigned long segmentClipHigh = 0;
unsigned long segmentSamples = 0;
unsigned long lastBlinkActionMs = 0;
unsigned long lastEogSpikeMs = 0;

// ------------------- Runtime-tunable params -------------------
float smoothingFactor = SMOOTHING_FACTOR;

// ========================== Filters ============================
// Band-stop Butterworth (48-52 Hz), Fs=512 Hz, order=2 (biquad).
float Notch(float input) {
  float output = input;
  {
    static float z1, z2;
    float x = output - -1.58696045 * z1 - 0.96505858 * z2;
    output = 0.96588529 * x + -1.57986211 * z1 + 0.96588529 * z2;
    z2 = z1;
    z1 = x;
  }
  {
    static float z1, z2;
    float x = output - -1.62761184 * z1 - 0.96671306 * z2;
    output = 1.00000000 * x + -1.63566226 * z1 + 1.00000000 * z2;
    z2 = z1;
    z1 = x;
  }
  return output;
}

// Low-pass Butterworth (45 Hz), Fs=512 Hz, order=2 (biquad).
float EEGFilter(float input) {
  float output = input;
  {
    static float z1, z2;
    float x = output - -1.24200128 * z1 - 0.45885207 * z2;
    output = 0.05421270 * x + 0.10842539 * z1 + 0.05421270 * z2;
    z2 = z1;
    z1 = x;
  }
  return output;
}

// High-pass Butterworth (5 Hz), Fs=512 Hz, order=2 (biquad).
float EOGFilter(float input) {
  float output = input;
  {
    static float z1, z2;
    float x = output - -1.91327599 * z1 - 0.91688335 * z2;
    output = 0.95753983 * x + -1.91507967 * z1 + 0.95753983 * z2;
    z2 = z1;
    z1 = x;
  }
  return output;
}

// ====================== Envelope estimator =====================
float updateEOGEnvelope(float sample) {
  float absSample = fabs(sample);
  eogEnvelopeSum -= eogEnvelopeBuffer[eogEnvelopeIndex];
  eogEnvelopeSum += absSample;
  eogEnvelopeBuffer[eogEnvelopeIndex] = absSample;
  eogEnvelopeIndex = (eogEnvelopeIndex + 1) % ENVELOPE_WINDOW_SIZE;
  return eogEnvelopeSum / ENVELOPE_WINDOW_SIZE;
}

// ====================== Bandpower metrics ======================
BandpowerResults calculateBandpower(float *ps, float binRes, int halfSize) {
  BandpowerResults r = {0};
  for (int i = 1; i < halfSize; i++) {
    float freq = i * binRes;
    float p = ps[i];
    r.total += p;
    if (freq >= DELTA_LOW && freq < DELTA_HIGH) r.delta += p;
    else if (freq >= THETA_LOW && freq < THETA_HIGH) r.theta += p;
    else if (freq >= ALPHA_LOW && freq < ALPHA_HIGH) r.alpha += p;
    else if (freq >= BETA_LOW && freq < BETA_HIGH) r.beta += p;
    else if (freq >= GAMMA_LOW && freq < GAMMA_HIGH) r.gamma += p;
  }
  return r;
}

void smoothBandpower(const BandpowerResults *raw, BandpowerResults *s) {
  s->delta = smoothingFactor * raw->delta + (1 - smoothingFactor) * s->delta;
  s->theta = smoothingFactor * raw->theta + (1 - smoothingFactor) * s->theta;
  s->alpha = smoothingFactor * raw->alpha + (1 - smoothingFactor) * s->alpha;
  s->beta  = smoothingFactor * raw->beta  + (1 - smoothingFactor) * s->beta;
  s->gamma = smoothingFactor * raw->gamma + (1 - smoothingFactor) * s->gamma;
  s->total = smoothingFactor * raw->total + (1 - smoothingFactor) * s->total;
}

// =========================== FFT ===============================
void initFFT() {
  arm_status status = arm_rfft_fast_init_f32(&fftCtx, FFT_SIZE);
  if (status != ARM_MATH_SUCCESS) {
    Serial.println("FFT init failed");
    while (1) delay(10);
  }
}

void processFFT() {
  arm_rfft_fast_f32(&fftCtx, inputBuffer, fftOutputBuffer, 0);

  const int half = FFT_SIZE / 2;
  powerSpectrum[0] = fftOutputBuffer[0] * fftOutputBuffer[0];
  for (int i = 1; i < half; i++) {
    const float re = fftOutputBuffer[2 * i];
    const float im = fftOutputBuffer[2 * i + 1];
    powerSpectrum[i] = re * re + im * im;
  }

  float binRes = float(SAMPLE_RATE) / FFT_SIZE;
  BandpowerResults raw = calculateBandpower(powerSpectrum, binRes, half);
  smoothBandpower(&raw, &smoothedPowers);
  betaPercent = (smoothedPowers.beta / (smoothedPowers.total + EPS)) * 100;
}

// ==================== IO / instrumentation =====================
void logEvent(const char *label) {
  if (!debugEventLog) return;
  Serial.print("[event] ");
  Serial.print(label);
  Serial.print(" @ ");
  Serial.print(millis());
  Serial.println(" ms");
}

void logSessionHeader() {
  Serial.println("----- session -----");
  Serial.print("fw="); Serial.println(FW_VERSION);
  Serial.print("sample_rate="); Serial.println(SAMPLE_RATE);
  Serial.print("fft_size="); Serial.println(FFT_SIZE);
  Serial.print("beta_threshold="); Serial.println(betaThreshold);
  Serial.print("blink_lower="); Serial.println(blinkLowerThreshold);
  Serial.print("blink_upper="); Serial.println(blinkUpperThreshold);
  Serial.print("focus_debounce_ms="); Serial.println(focusDebounceMs);
  Serial.print("blink_debounce_ms="); Serial.println(blinkDebounceMs);
  Serial.print("double_window_ms="); Serial.println(doubleBlinkWindowMs);
  Serial.print("triple_window_ms="); Serial.println(tripleBlinkWindowMs);
  Serial.print("smoothing="); Serial.println(smoothingFactor);
  Serial.println("-------------------");
}

void setFocusState(bool on) {
  // Tap-style focus (default): single press per focus entry.
  if (on && !focusKeyPressed) {
    focusKeyPressed = true;
    Keyboard.press(KEY_FOCUS);
    delay(FOCUS_TAP_DELAY_MS);
    Keyboard.release(KEY_FOCUS);
    digitalWrite(LED_PIN, HIGH);
    Serial.print("Focus - ");
    Serial.print(KEY_FOCUS);
    Serial.println(" pressed");
    logEvent("focus_on");
  } else if (!on && focusKeyPressed) {
    focusKeyPressed = false;
    digitalWrite(LED_PIN, LOW);
    logEvent("focus_off");
  }

  // Hold-style focus (alternative). Uncomment to restore press+release behavior.
  /*
  if (on && !focusKeyPressed) {
    focusKeyPressed = true;
    Keyboard.press(KEY_FOCUS);
    digitalWrite(LED_PIN, HIGH);
    Serial.print("Focus - ");
    Serial.print(KEY_FOCUS);
    Serial.println(" pressed");
    logEvent("focus_on");
  } else if (!on && focusKeyPressed) {
    focusKeyPressed = false;
    Keyboard.release(KEY_FOCUS);
    digitalWrite(LED_PIN, LOW);
    Serial.print(KEY_FOCUS);
    Serial.println(" released");
    logEvent("focus_off");
  }
  */
}

void triggerDoubleBlinkAction() {
  Serial.print("Double Blink - ");
  Serial.print(KEY_DOUBLE_BLINK);
  Serial.println(" pressed");
  Keyboard.press(KEY_DOUBLE_BLINK);
  delay(50);
  Keyboard.release(KEY_DOUBLE_BLINK);
  lastBlinkActionMs = millis();
  logEvent("double_blink");
}

void triggerTripleBlinkAction() {
  Serial.print("Triple Blink - ");
  Serial.print(KEY_TRIPLE_BLINK);
  Serial.println(" pressed");
  Keyboard.press(KEY_TRIPLE_BLINK);
  delay(50);
  Keyboard.release(KEY_TRIPLE_BLINK);
  lastBlinkActionMs = millis();
  logEvent("triple_blink");
}

void printSnapshot() {
  Serial.println("--- snapshot ---");
  Serial.print("betaPercent: "); Serial.println(betaPercent);
  Serial.print("eogEnvelope: "); Serial.println(eogEnvelope);
  Serial.print("eegAvg/Min/Max: ");
  Serial.print(eegAvg); Serial.print(" / ");
  Serial.print(eegMin); Serial.print(" / ");
  Serial.println(eegMax);
  Serial.print("eogAvg/Min/Max: ");
  Serial.print(eogAvg); Serial.print(" / ");
  Serial.print(eogMin); Serial.print(" / ");
  Serial.println(eogMax);
  Serial.print("blinkCount: "); Serial.println(blinkCount);
  Serial.println("----------------");
}

void printDebugHelp() {
  Serial.println("Debug commands:");
  Serial.println("  f = toggle forced focus on/off");
  Serial.println("  x = force focus off");
  Serial.println("  d = trigger double blink action");
  Serial.println("  t = trigger triple blink action");
  Serial.println("  c = start guided calibration");
  Serial.println("  s = snapshot of current metrics");
  Serial.println("  l = toggle segment telemetry");
  Serial.println("  e = toggle event log");
  Serial.println("  v = toggle CSV logging");
  Serial.println("  k = toggle blink->focus cooldown");
  Serial.println("  set <key>=<value> (beta, blink_low, blink_high, focus_debounce, blink_debounce, double_window, triple_window, smoothing)");
  Serial.println("  h/? = help");
}

void startCalibration() {
  calibrationActive = true;
  calPhase = CAL_RELAX;
  calPhaseStartMs = millis();
  calMaxBeta = 0;
  calMaxEnvelope = 0;
  Serial.println("[cal] begin");
  Serial.print("[cal] relax for ");
  Serial.print(CAL_RELAX_SEC);
  Serial.println("s; no intentional blinks");
  logEvent("cal_start");
}

void updateCalibration() {
  if (!calibrationActive) return;

  if (calPhase == CAL_RELAX) {
    if (millis() - calPhaseStartMs >= (CAL_RELAX_SEC * 1000UL)) {
      calPhase = CAL_FOCUS;
      calPhaseStartMs = millis();
      Serial.print("[cal] focus for ");
      Serial.print(CAL_FOCUS_SEC);
      Serial.println("s; sustain attention");
      logEvent("cal_focus");
    }
  } else if (calPhase == CAL_FOCUS) {
    if (betaPercent > calMaxBeta) calMaxBeta = betaPercent;
    if (millis() - calPhaseStartMs >= (CAL_FOCUS_SEC * 1000UL)) {
      calPhase = CAL_BLINK;
      calPhaseStartMs = millis();
      Serial.print("[cal] blink for ");
      Serial.print(CAL_BLINK_SEC);
      Serial.println("s; produce clean blinks");
      logEvent("cal_blink");
    }
  } else if (calPhase == CAL_BLINK) {
    if (eogEnvelope > calMaxEnvelope) calMaxEnvelope = eogEnvelope;
    if (millis() - calPhaseStartMs >= (CAL_BLINK_SEC * 1000UL)) {
      calibrationActive = false;
      Serial.println("[cal] complete");
      Serial.print("[cal] max_beta="); Serial.println(calMaxBeta);
      Serial.print("[cal] max_envelope="); Serial.println(calMaxEnvelope);
      float suggestedBeta = calMaxBeta * 0.5f;
      float suggestedBlinkLow = calMaxEnvelope * 0.8f;
      float suggestedBlinkHigh = calMaxEnvelope * 1.1f;
      Serial.print("[cal] suggested_beta_threshold~"); Serial.println(suggestedBeta);
      Serial.print("[cal] suggested_blink_lower~"); Serial.println(suggestedBlinkLow);
      Serial.print("[cal] suggested_blink_upper~"); Serial.println(suggestedBlinkHigh);
      betaThreshold = suggestedBeta;
      blinkLowerThreshold = suggestedBlinkLow;
      blinkUpperThreshold = suggestedBlinkHigh;
      Serial.println("[cal] applied suggested thresholds");
      logEvent("cal_done");
    }
  }
}

void logCsvHeader() {
  Serial.println("ts_ms,beta,eeg_avg,eeg_min,eeg_max,eog_avg,eog_min,eog_max,clip_low,clip_high");
}

void logCsvRow() {
  Serial.print(millis()); Serial.print(",");
  Serial.print(betaPercent); Serial.print(",");
  Serial.print(eegAvg); Serial.print(",");
  Serial.print(eegMin); Serial.print(",");
  Serial.print(eegMax); Serial.print(",");
  Serial.print(eogAvg); Serial.print(",");
  Serial.print(eogMin); Serial.print(",");
  Serial.print(eogMax); Serial.print(",");
  Serial.print(segmentClipLow); Serial.print(",");
  Serial.println(segmentClipHigh);
}

void applySetCommand(const String &line) {
  String trimmed = line;
  trimmed.trim();
  if (!trimmed.startsWith("set ")) return;

  int eq = trimmed.indexOf('=');
  if (eq < 0) return;

  String key = trimmed.substring(4, eq);
  String valueStr = trimmed.substring(eq + 1);
  key.trim();
  valueStr.trim();
  if (key.length() == 0 || valueStr.length() == 0) return;

  float value = valueStr.toFloat();
  bool updated = true;

  if (key == "beta") {
    betaThreshold = value;
  } else if (key == "blink_low") {
    blinkLowerThreshold = value;
  } else if (key == "blink_high") {
    blinkUpperThreshold = value;
  } else if (key == "focus_debounce") {
    focusDebounceMs = (unsigned long) value;
  } else if (key == "blink_debounce") {
    blinkDebounceMs = (unsigned long) value;
  } else if (key == "double_window") {
    doubleBlinkWindowMs = (unsigned long) value;
  } else if (key == "triple_window") {
    tripleBlinkWindowMs = (unsigned long) value;
  } else if (key == "smoothing") {
    smoothingFactor = value;
  } else {
    updated = false;
  }

  if (updated) {
    Serial.print("[set] ");
    Serial.print(key);
    Serial.print("=");
    Serial.println(valueStr);
  } else {
    Serial.print("[set] unknown key: ");
    Serial.println(key);
  }
}

void handleSerialDebug() {
  static String lineBuffer = "";
  while (Serial.available() > 0) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') {
      if (lineBuffer.length() > 0) {
        applySetCommand(lineBuffer);
        lineBuffer = "";
      }
      continue;
    }
    if (c == 's' && Serial.available() > 0 && Serial.peek() == 'e') {
      lineBuffer += c;
      continue;
    }
    if (lineBuffer.length() > 0 || (c != 'f' && c != 'x' && c != 'd' && c != 't' && c != 'c' && c != 's' && c != 'l' && c != 'e' && c != 'v' && c != 'k' && c != 'h' && c != '?')) {
      if (lineBuffer.length() < 80) {
        lineBuffer += c;
      }
      continue;
    }
    if (c == 'f') {
      debugForceFocus = !debugForceFocus;
      Serial.print("Forced focus: ");
      Serial.println(debugForceFocus ? "ON" : "OFF");
      logEvent(debugForceFocus ? "force_focus_on" : "force_focus_off");
    } else if (c == 'x') {
      debugForceFocus = false;
      setFocusState(false);
      Serial.println("Forced focus: OFF");
      logEvent("force_focus_off");
    } else if (c == 'd') {
      triggerDoubleBlinkAction();
    } else if (c == 't') {
      triggerTripleBlinkAction();
    } else if (c == 'c') {
      startCalibration();
    } else if (c == 's') {
      printSnapshot();
    } else if (c == 'l') {
      debugTelemetry = !debugTelemetry;
      Serial.print("Telemetry: ");
      Serial.println(debugTelemetry ? "ON" : "OFF");
    } else if (c == 'e') {
      debugEventLog = !debugEventLog;
      Serial.print("Event log: ");
      Serial.println(debugEventLog ? "ON" : "OFF");
    } else if (c == 'v') {
      debugCsvLog = !debugCsvLog;
      Serial.print("CSV log: ");
      Serial.println(debugCsvLog ? "ON" : "OFF");
      if (debugCsvLog) logCsvHeader();
    } else if (c == 'k') {
      debugBlinkCooldown = !debugBlinkCooldown;
      Serial.print("Blink cooldown: ");
      Serial.println(debugBlinkCooldown ? "ON" : "OFF");
    } else if (c == 'h' || c == '?') {
      printDebugHelp();
    }
  }
}

// ============================ Setup ============================
void setup() {
  Serial.begin(BAUD_RATE);
  delay(100);

  Keyboard.begin();

  pinMode(INPUT_PIN, INPUT);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH);
  delay(300);
  digitalWrite(LED_PIN, LOW);

  initFFT();
  lastSegmentTimeMs = millis();

  Serial.println("BCI Gaming Controller Started");
  logSessionHeader();
  printDebugHelp();
}

// ============================ Loop =============================
void loop() {
  static uint16_t idx = 0;
  static unsigned long lastMicros = 0;
  static long timer = 0;

  handleSerialDebug();
  digitalWrite(LED_PIN, LOW);

  unsigned long currentMicros = micros();
  unsigned long interval = currentMicros - lastMicros;
  lastMicros = currentMicros;

  timer -= interval;
  if (timer < 0) {
    timer += 1000000 / SAMPLE_RATE;

    int raw = analogRead(INPUT_PIN);
    segmentSamples++;
    if (raw <= ADC_CLIP_LOW) segmentClipLow++;
    if (raw >= ADC_CLIP_HIGH) segmentClipHigh++;
    float filtered = Notch(raw);
    float eeg = EEGFilter(filtered);
    float eog = EOGFilter(eeg);

    eegRing[ringWrite] = eeg;
    eogRing[ringWrite] = eog;

    ringWrite = (ringWrite + 1) % BUFFER_SIZE;
    ringCount++;
    if (ringCount > BUFFER_SIZE) {
      ringCount = BUFFER_SIZE;
      ringRead = (ringRead + 1) % BUFFER_SIZE;
    }
  }

  while (ringCount > 0) {
    float eeg = eegRing[ringRead];
    float eog = eogRing[ringRead];
    ringRead = (ringRead + 1) % BUFFER_SIZE;
    ringCount--;

    eogEnvelope = updateEOGEnvelope(eog);
    inputBuffer[idx++] = eeg;

    if (segmentIndex < SAMPLES_PER_SEGMENT) {
      eegSegment[segmentIndex] = betaPercent;
      eogSegment[segmentIndex] = eogEnvelope;
      segmentIndex++;
    }

    if (idx >= FFT_SIZE) {
      processFFT();
      idx = 0;
    }
  }

  unsigned long nowMs = millis();
  updateCalibration();

  // ---- Segment statistics: coarse summaries for logging ----
  if ((nowMs - lastSegmentTimeMs) >= (1000UL * SEGMENT_SEC)) {
    if (segmentIndex > 0) {
      eegMin = eegSegment[0];
      eegMax = eegSegment[0];
      eogMin = eogSegment[0];
      eogMax = eogSegment[0];

      float eegSum = 0, eogSum = 0;

      for (uint16_t i = 0; i < segmentIndex; i++) {
        float eegVal = eegSegment[i];
        float eogVal = eogSegment[i];

        if (eegVal < eegMin) eegMin = eegVal;
        if (eegVal > eegMax) eegMax = eegVal;
        eegSum += eegVal;

        if (eogVal < eogMin) eogMin = eogVal;
        if (eogVal > eogMax) eogMax = eogVal;
        eogSum += eogVal;
      }

      eegAvg = eegSum / segmentIndex;
      eogAvg = eogSum / segmentIndex;

#ifdef DEBUG
      Serial.print("Beta: "); Serial.print(betaPercent);
      Serial.print(" (Avg: "); Serial.print(eegAvg);
      Serial.print(", Min: "); Serial.print(eegMin);
      Serial.print(", Max: "); Serial.print(eegMax); Serial.print(")");
      Serial.print(" | EOG: (Avg: "); Serial.print(eogAvg);
      Serial.print(", Min: "); Serial.print(eogMin);
      Serial.print(", Max: "); Serial.print(eogMax); Serial.println(")");
#endif
      if (debugTelemetry) {
        Serial.print("[telemetry] beta="); Serial.print(betaPercent);
        Serial.print(" eeg(avg/min/max)=");
        Serial.print(eegAvg); Serial.print("/");
        Serial.print(eegMin); Serial.print("/");
        Serial.print(eegMax);
        Serial.print(" eog(avg/min/max)=");
        Serial.print(eogAvg); Serial.print("/");
        Serial.print(eogMin); Serial.print("/");
        Serial.println(eogMax);
      }
      if (debugCsvLog) logCsvRow();
    }

    lastSegmentTimeMs = nowMs;
    segmentIndex = 0;
    segmentClipLow = 0;
    segmentClipHigh = 0;
    segmentSamples = 0;
  }

  // ---- Focus detection ----
  if (calibrationActive) {
    // Suppress outputs during calibration to avoid contaminating data.
  } else if (debugForceFocus) {
    setFocusState(true);
  } else {
    if (debugBlinkCooldown && (nowMs - lastBlinkActionMs) < BLINK_COOLDOWN_MS) {
      setFocusState(false);
    } else if (betaPercent > betaThreshold) {
      if (!focusKeyPressed && (nowMs - lastFocusTime) >= focusDebounceMs) {
        lastFocusTime = nowMs;
        setFocusState(true);
      }
    } else {
      setFocusState(false);
    }
  }

  // ---- Blink detection ----
  if (!calibrationActive &&
      eogEnvelope > blinkLowerThreshold &&
      eogEnvelope < blinkUpperThreshold &&
      (nowMs - lastBlinkTime) >= blinkDebounceMs) {

    lastBlinkTime = nowMs;

    if (blinkCount == 0) {
      firstBlinkTime = nowMs;
      blinkCount = 1;
    } else if (blinkCount == 1 && (nowMs - firstBlinkTime) <= doubleBlinkWindowMs) {
      secondBlinkTime = nowMs;
      blinkCount = 2;
    } else if (blinkCount == 2 && (nowMs - secondBlinkTime) <= tripleBlinkWindowMs) {
      triggerTripleBlinkAction();
      blinkCount = 0;
    } else {
      firstBlinkTime = nowMs;
      blinkCount = 1;
    }
  }

  if (!calibrationActive &&
      blinkCount == 2 && (nowMs - secondBlinkTime) > tripleBlinkWindowMs) {
    triggerDoubleBlinkAction();
    blinkCount = 0;
  }

  if (blinkCount == 1 && (nowMs - firstBlinkTime) > doubleBlinkWindowMs) {
    blinkCount = 0;
  }

  if (eogEnvelope >= blinkUpperThreshold &&
      (nowMs - lastEogSpikeMs) >= EOG_SPIKE_LOG_DEBOUNCE_MS) {
    lastEogSpikeMs = nowMs;
    if (debugEventLog) {
      Serial.print("[event] eog_spike value=");
      Serial.print(eogEnvelope);
      Serial.print(" @ ");
      Serial.print(nowMs);
      Serial.println(" ms");
    }
  }
}

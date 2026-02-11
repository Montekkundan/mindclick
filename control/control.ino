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
String focusKey = "w";
String doubleBlinkKey = "a";
String tripleBlinkKey = "f";
bool focusHoldMode = false; // false = tap, true = hold
bool focusUseText = false;
bool doubleUseText = false;
bool tripleUseText = false;
String focusText = "";
String doubleBlinkText = "";
String tripleBlinkText = "";
String focusMods = "";
String doubleBlinkMods = "";
String tripleBlinkMods = "";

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
float betaThresholdOff = 2.7;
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
unsigned long focusMinOnMs = 700;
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
#define QUALITY_EMA_ALPHA 0.18f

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
uint8_t focusOnVotes = 0;
uint8_t focusOffVotes = 0;
uint8_t focusOnVotesRequired = 3;
uint8_t focusOffVotesRequired = 3;
unsigned long focusStateChangedMs = 0;
unsigned long focusBlockedUntilMs = 0;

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
bool detectionEnabled = false;

// ----------------------- Calibration ---------------------------
bool calibrationActive = false;
unsigned long calPhaseStartMs = 0;
float calMaxBeta = 0;
float calMaxEnvelope = 0;
float calRelaxBetaSum = 0;
float calRelaxBetaSqSum = 0;
float calRelaxBetaMax = 0;
uint32_t calRelaxSamples = 0;
uint32_t calRelaxRejected = 0;
float calFocusBetaSum = 0;
float calFocusBetaSqSum = 0;
float calFocusBetaMax = 0;
uint32_t calFocusSamples = 0;
uint32_t calFocusRejected = 0;
enum CalibrationPhase { CAL_RELAX, CAL_FOCUS, CAL_BLINK };
CalibrationPhase calPhase = CAL_RELAX;

// ----------------------- Signal quality ------------------------
unsigned long segmentClipLow = 0;
unsigned long segmentClipHigh = 0;
unsigned long segmentSamples = 0;
unsigned long lastBlinkActionMs = 0;
unsigned long lastEogSpikeMs = 0;
float qualityScoreEma = 75.0f;
bool qualityScoreInitialized = false;
enum SignalQualityStatus { QUALITY_POOR, QUALITY_FAIR, QUALITY_GOOD };
SignalQualityStatus qualityStatus = QUALITY_FAIR;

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
  Serial.print("detection="); Serial.println(detectionEnabled ? "on" : "off");
  Serial.print("sample_rate="); Serial.println(SAMPLE_RATE);
  Serial.print("fft_size="); Serial.println(FFT_SIZE);
  Serial.print("beta_threshold="); Serial.println(betaThreshold);
  Serial.print("beta_off_threshold="); Serial.println(betaThresholdOff);
  Serial.print("blink_lower="); Serial.println(blinkLowerThreshold);
  Serial.print("blink_upper="); Serial.println(blinkUpperThreshold);
  Serial.print("focus_debounce_ms="); Serial.println(focusDebounceMs);
  Serial.print("focus_min_on_ms="); Serial.println(focusMinOnMs);
  Serial.print("focus_votes_on/off="); Serial.print(focusOnVotesRequired); Serial.print("/"); Serial.println(focusOffVotesRequired);
  Serial.print("blink_debounce_ms="); Serial.println(blinkDebounceMs);
  Serial.print("double_window_ms="); Serial.println(doubleBlinkWindowMs);
  Serial.print("triple_window_ms="); Serial.println(tripleBlinkWindowMs);
  Serial.print("smoothing="); Serial.println(smoothingFactor);
  Serial.print("focus_key="); Serial.println(focusKey);
  Serial.print("double_key="); Serial.println(doubleBlinkKey);
  Serial.print("triple_key="); Serial.println(tripleBlinkKey);
  Serial.print("focus_mode="); Serial.println(focusHoldMode ? "hold" : "tap");
  Serial.println("-------------------");
}

String normalizeKeyToken(String token) {
  token.trim();
  token.toLowerCase();
  if (token == "spacebar") return "space";
  if (token == "esc") return "escape";
  if (token == "del") return "delete";
  if (token == "back") return "backspace";
  if (token == "fwd" || token == "forward_del") return "forwarddelete";
  return token;
}

String normalizeModifierList(String mods) {
  mods.trim();
  mods.toLowerCase();
  mods.replace(" ", "");
  return mods;
}

bool modifierTokenToCode(const String &token, uint8_t &codeOut) {
  if (token == "cmd" || token == "command" || token == "meta" || token == "win") {
    codeOut = KEY_LEFT_GUI;
    return true;
  }
  if (token == "ctrl" || token == "control") {
    codeOut = KEY_LEFT_CTRL;
    return true;
  }
  if (token == "opt" || token == "option" || token == "alt") {
    codeOut = KEY_LEFT_ALT;
    return true;
  }
  if (token == "shift") {
    codeOut = KEY_LEFT_SHIFT;
    return true;
  }
  return false;
}

void applyModifiers(const String &mods, bool press) {
  if (mods.length() == 0) return;
  int start = 0;
  while (start < (int)mods.length()) {
    int plus = mods.indexOf('+', start);
    String token = (plus < 0) ? mods.substring(start) : mods.substring(start, plus);
    token.trim();
    uint8_t code = 0;
    if (modifierTokenToCode(token, code)) {
      if (press) Keyboard.press(code);
      else Keyboard.release(code);
    }
    if (plus < 0) break;
    start = plus + 1;
  }
}

bool keyTokenToCode(const String &token, uint8_t &codeOut) {
  if (token.length() == 1) {
    codeOut = (uint8_t) token[0];
    return true;
  }

  if (token == "space") { codeOut = ' '; return true; }
  if (token == "tab") { codeOut = KEY_TAB; return true; }
  if (token == "return" || token == "enter") { codeOut = KEY_RETURN; return true; }
  if (token == "escape") { codeOut = KEY_ESC; return true; }
  if (token == "delete" || token == "backspace") { codeOut = KEY_BACKSPACE; return true; }
  if (token == "forwarddelete") { codeOut = KEY_DELETE; return true; }
  if (token == "up") { codeOut = KEY_UP_ARROW; return true; }
  if (token == "down") { codeOut = KEY_DOWN_ARROW; return true; }
  if (token == "left") { codeOut = KEY_LEFT_ARROW; return true; }
  if (token == "right") { codeOut = KEY_RIGHT_ARROW; return true; }
  if (token == "f1") { codeOut = KEY_F1; return true; }
  if (token == "f2") { codeOut = KEY_F2; return true; }
  if (token == "f3") { codeOut = KEY_F3; return true; }
  if (token == "f4") { codeOut = KEY_F4; return true; }
  if (token == "f5") { codeOut = KEY_F5; return true; }
  if (token == "f6") { codeOut = KEY_F6; return true; }
  if (token == "f7") { codeOut = KEY_F7; return true; }
  if (token == "f8") { codeOut = KEY_F8; return true; }
  if (token == "f9") { codeOut = KEY_F9; return true; }
  if (token == "f10") { codeOut = KEY_F10; return true; }
  if (token == "f11") { codeOut = KEY_F11; return true; }
  if (token == "f12") { codeOut = KEY_F12; return true; }

  return false;
}

bool pressKeyToken(const String &token) {
  uint8_t code = 0;
  if (!keyTokenToCode(token, code)) return false;
  Keyboard.press(code);
  return true;
}

bool releaseKeyToken(const String &token) {
  uint8_t code = 0;
  if (!keyTokenToCode(token, code)) return false;
  Keyboard.release(code);
  return true;
}

bool tapKeyToken(const String &token, const String &mods, unsigned long holdMs) {
  applyModifiers(mods, true);
  if (mods.length() > 0) delay(12);
  if (!pressKeyToken(token)) {
    applyModifiers(mods, false);
    return false;
  }
  delay(holdMs);
  bool ok = releaseKeyToken(token);
  if (mods.length() > 0) delay(8);
  applyModifiers(mods, false);
  // guard delay to avoid overlapping with subsequent gestures.
  delay(4);
  return ok;
}

void setFocusState(bool on) {
  if (on && !focusKeyPressed) {
    if (focusUseText) {
      focusKeyPressed = true;
      if (focusText.length() > 0) Keyboard.print(focusText);
      digitalWrite(LED_PIN, HIGH);
      Serial.println("Focus - text emitted");
      logEvent("focus_on");
      return;
    }

    focusKeyPressed = true;
    applyModifiers(focusMods, true);
    if (!pressKeyToken(focusKey)) {
      focusKeyPressed = false;
      applyModifiers(focusMods, false);
      Serial.print("[warn] invalid focus_key: ");
      Serial.println(focusKey);
      return;
    }
    if (!focusHoldMode) {
      releaseKeyToken(focusKey);
      applyModifiers(focusMods, false);
    }
    digitalWrite(LED_PIN, HIGH);
    Serial.print("Focus - ");
    Serial.print(focusKey);
    Serial.println(" pressed");
    focusStateChangedMs = millis();
    logEvent("focus_on");
  } else if (!on && focusKeyPressed) {
    focusKeyPressed = false;
    if (focusUseText) {
      digitalWrite(LED_PIN, LOW);
      logEvent("focus_off");
      return;
    }
    if (focusHoldMode) {
      releaseKeyToken(focusKey);
      applyModifiers(focusMods, false);
      Serial.print(focusKey);
      Serial.println(" released");
    }
    digitalWrite(LED_PIN, LOW);
    focusStateChangedMs = millis();
    focusBlockedUntilMs = focusStateChangedMs + focusDebounceMs;
    logEvent("focus_off");
  }
}

void triggerDoubleBlinkAction() {
  if (doubleUseText) {
    Serial.println("Double Blink - text emitted");
    if (doubleBlinkText.length() > 0) Keyboard.print(doubleBlinkText);
  } else {
    Serial.print("Double Blink - ");
    Serial.print(doubleBlinkKey);
    Serial.println(" pressed");
    if (!tapKeyToken(doubleBlinkKey, doubleBlinkMods, 50)) {
      Serial.print("[warn] invalid double_key: ");
      Serial.println(doubleBlinkKey);
      return;
    }
  }
  lastBlinkActionMs = millis();
  logEvent("double_blink");
}

void triggerTripleBlinkAction() {
  if (tripleUseText) {
    Serial.println("Triple Blink - text emitted");
    if (tripleBlinkText.length() > 0) Keyboard.print(tripleBlinkText);
  } else {
    Serial.print("Triple Blink - ");
    Serial.print(tripleBlinkKey);
    Serial.println(" pressed");
    if (!tapKeyToken(tripleBlinkKey, tripleBlinkMods, 50)) {
      Serial.print("[warn] invalid triple_key: ");
      Serial.println(tripleBlinkKey);
      return;
    }
  }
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
  Serial.println("    optional focus tuning: beta_off, focus_min_on, focus_on_votes, focus_off_votes");
  Serial.println("  set focus_key=<key_name> | set double_key=<key_name> | set triple_key=<key_name>");
  Serial.println("  set focus_mods=<mods> | set double_mods=<mods> | set triple_mods=<mods>");
  Serial.println("    mods examples: cmd, ctrl, opt, shift, cmd+shift");
  Serial.println("  set focus_output=key|text | set double_output=key|text | set triple_output=key|text");
  Serial.println("  set focus_text=<text> | set double_text=<text> | set triple_text=<text>");
  Serial.println("    key_name examples: w, space, tab, return, escape, left, right, up, down, f1..f12");
  Serial.println("  set focus_mode=tap|hold");
  Serial.println("  enable on|off");
  Serial.println("  trigger focus|double|triple");
  Serial.println("  get config");
  Serial.println("  h/? = help");
}

float calibrationStdDev(float sum, float sqSum, uint32_t n) {
  if (n < 2) return 0;
  float mean = sum / n;
  float variance = (sqSum / n) - (mean * mean);
  if (variance < 0) variance = 0;
  return sqrtf(variance);
}

bool shouldAcceptCalibrationBeta(float beta, float sum, float sqSum, uint32_t n) {
  if (n < 40) return true; // Warm-up period before outlier rejection.
  float mean = sum / n;
  float std = calibrationStdDev(sum, sqSum, n);
  float upperBound = mean + (fmax(std, 0.10f) * 3.5f);
  return beta <= upperBound;
}

SignalQualityStatus updateQualityStatus(float smoothedScore, SignalQualityStatus previous) {
  if (previous == QUALITY_GOOD) {
    if (smoothedScore < 74.0f) return QUALITY_FAIR;
    return QUALITY_GOOD;
  }
  if (previous == QUALITY_POOR) {
    if (smoothedScore > 56.0f) return QUALITY_FAIR;
    return QUALITY_POOR;
  }
  if (smoothedScore >= 84.0f) return QUALITY_GOOD;
  if (smoothedScore <= 48.0f) return QUALITY_POOR;
  return QUALITY_FAIR;
}

void startCalibration() {
  calibrationActive = true;
  calPhase = CAL_RELAX;
  calPhaseStartMs = millis();
  calMaxBeta = 0;
  calMaxEnvelope = 0;
  calRelaxBetaSum = 0;
  calRelaxBetaSqSum = 0;
  calRelaxBetaMax = 0;
  calRelaxSamples = 0;
  calRelaxRejected = 0;
  calFocusBetaSum = 0;
  calFocusBetaSqSum = 0;
  calFocusBetaMax = 0;
  calFocusSamples = 0;
  calFocusRejected = 0;
  Serial.println("[cal] begin");
  Serial.print("[cal] relax for ");
  Serial.print(CAL_RELAX_SEC);
  Serial.println("s; no intentional blinks");
  logEvent("cal_start");
}

void updateCalibration() {
  if (!calibrationActive) return;

  if (calPhase == CAL_RELAX) {
    // Ignore obvious eye-movement artifacts while estimating relax baseline.
    if (eogEnvelope < (blinkLowerThreshold * 0.6f) &&
        shouldAcceptCalibrationBeta(betaPercent, calRelaxBetaSum, calRelaxBetaSqSum, calRelaxSamples)) {
      calRelaxBetaSum += betaPercent;
      calRelaxBetaSqSum += (betaPercent * betaPercent);
      if (betaPercent > calRelaxBetaMax) calRelaxBetaMax = betaPercent;
      calRelaxSamples++;
    } else {
      calRelaxRejected++;
    }

    if (millis() - calPhaseStartMs >= (CAL_RELAX_SEC * 1000UL)) {
      calPhase = CAL_FOCUS;
      calPhaseStartMs = millis();
      Serial.print("[cal] focus for ");
      Serial.print(CAL_FOCUS_SEC);
      Serial.println("s; sustain attention");
      logEvent("cal_focus");
    }
  } else if (calPhase == CAL_FOCUS) {
    // Ignore eye/muscle spikes so focus target is based on stable EEG windows.
    if (eogEnvelope < (blinkLowerThreshold * 0.6f) &&
        shouldAcceptCalibrationBeta(betaPercent, calFocusBetaSum, calFocusBetaSqSum, calFocusSamples)) {
      calFocusBetaSum += betaPercent;
      calFocusBetaSqSum += (betaPercent * betaPercent);
      if (betaPercent > calFocusBetaMax) calFocusBetaMax = betaPercent;
      calFocusSamples++;
    } else {
      calFocusRejected++;
    }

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
      float relaxMean = calRelaxSamples > 0 ? (calRelaxBetaSum / calRelaxSamples) : 0;
      float focusMean = calFocusSamples > 0 ? (calFocusBetaSum / calFocusSamples) : calMaxBeta;
      float relaxStd = calibrationStdDev(calRelaxBetaSum, calRelaxBetaSqSum, calRelaxSamples);
      float focusStd = calibrationStdDev(calFocusBetaSum, calFocusBetaSqSum, calFocusSamples);
      float separation = focusMean - relaxMean;
      Serial.println("[cal] complete");
      Serial.print("[cal] relax_samples="); Serial.println(calRelaxSamples);
      Serial.print("[cal] focus_samples="); Serial.println(calFocusSamples);
      Serial.print("[cal] rejected_relax="); Serial.println(calRelaxRejected);
      Serial.print("[cal] rejected_focus="); Serial.println(calFocusRejected);
      Serial.print("[cal] relax_beta_mean="); Serial.println(relaxMean);
      Serial.print("[cal] relax_beta_std="); Serial.println(relaxStd);
      Serial.print("[cal] relax_beta_max="); Serial.println(calRelaxBetaMax);
      Serial.print("[cal] focus_beta_mean="); Serial.println(focusMean);
      Serial.print("[cal] focus_beta_std="); Serial.println(focusStd);
      Serial.print("[cal] focus_beta_max="); Serial.println(calFocusBetaMax);
      Serial.print("[cal] max_beta="); Serial.println(calMaxBeta);
      Serial.print("[cal] max_envelope="); Serial.println(calMaxEnvelope);

      float betaFromSeparation = relaxMean + (separation * 0.55f);
      float betaFromRelaxNoise = relaxMean + fmax(relaxStd * 1.2f, 0.10f);
      float suggestedBeta = fmax(betaFromSeparation, betaFromRelaxNoise);
      float minAllowed = fmax(relaxMean + 0.08f, 0.30f);
      float maxAllowed = (focusMean > 0) ? (focusMean - fmax(focusStd * 0.35f, 0.05f)) : suggestedBeta;
      if (maxAllowed < minAllowed) maxAllowed = minAllowed + 0.05f;
      if (suggestedBeta < minAllowed) suggestedBeta = minAllowed;
      if (suggestedBeta > maxAllowed) suggestedBeta = maxAllowed;
      if (suggestedBeta > 6.0f) {
        suggestedBeta = 6.0f;
        Serial.println("[cal] warning: threshold capped to 6.0 to suppress artifact-driven overflow");
      }
      bool poorSeparation = (
        calRelaxSamples < 80 ||
        calFocusSamples < 80 ||
        separation <= fmax(relaxStd * 1.5f, 0.18f)
      );
      if (poorSeparation) {
        Serial.println("[cal] warning: poor focus/relax separation; check electrode contact and rerun calibration");
      }
      float suggestedBlinkLow = calMaxEnvelope * 0.8f;
      float suggestedBlinkHigh = calMaxEnvelope * 1.1f;
      Serial.print("[cal] separation="); Serial.println(separation);
      Serial.print("[cal] suggested_beta_threshold~"); Serial.println(suggestedBeta);
      Serial.print("[cal] suggested_blink_lower~"); Serial.println(suggestedBlinkLow);
      Serial.print("[cal] suggested_blink_upper~"); Serial.println(suggestedBlinkHigh);
      betaThreshold = suggestedBeta;
      betaThresholdOff = fmax(suggestedBeta * 0.82f, 0.25f);
      blinkLowerThreshold = suggestedBlinkLow;
      blinkUpperThreshold = suggestedBlinkHigh;
      Serial.println("[cal] applied suggested thresholds");
      Serial.print("[cal] suggested_beta_off~"); Serial.println(betaThresholdOff);
      Serial.print("[cal] quality=");
      Serial.println(poorSeparation ? "poor" : "good");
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

void printConfig() {
  Serial.print("[config] detection="); Serial.println(detectionEnabled ? "on" : "off");
  Serial.print("[config] beta="); Serial.println(betaThreshold);
  Serial.print("[config] beta_off="); Serial.println(betaThresholdOff);
  Serial.print("[config] blink_low="); Serial.println(blinkLowerThreshold);
  Serial.print("[config] blink_high="); Serial.println(blinkUpperThreshold);
  Serial.print("[config] focus_debounce="); Serial.println(focusDebounceMs);
  Serial.print("[config] focus_min_on="); Serial.println(focusMinOnMs);
  Serial.print("[config] focus_on_votes="); Serial.println(focusOnVotesRequired);
  Serial.print("[config] focus_off_votes="); Serial.println(focusOffVotesRequired);
  Serial.print("[config] blink_debounce="); Serial.println(blinkDebounceMs);
  Serial.print("[config] double_window="); Serial.println(doubleBlinkWindowMs);
  Serial.print("[config] triple_window="); Serial.println(tripleBlinkWindowMs);
  Serial.print("[config] smoothing="); Serial.println(smoothingFactor);
  Serial.print("[config] focus_key="); Serial.println(focusKey);
  Serial.print("[config] double_key="); Serial.println(doubleBlinkKey);
  Serial.print("[config] triple_key="); Serial.println(tripleBlinkKey);
  Serial.print("[config] focus_mods="); Serial.println(focusMods);
  Serial.print("[config] double_mods="); Serial.println(doubleBlinkMods);
  Serial.print("[config] triple_mods="); Serial.println(tripleBlinkMods);
  Serial.print("[config] focus_output="); Serial.println(focusUseText ? "text" : "key");
  Serial.print("[config] double_output="); Serial.println(doubleUseText ? "text" : "key");
  Serial.print("[config] triple_output="); Serial.println(tripleUseText ? "text" : "key");
  Serial.print("[config] focus_text="); Serial.println(focusText);
  Serial.print("[config] double_text="); Serial.println(doubleBlinkText);
  Serial.print("[config] triple_text="); Serial.println(tripleBlinkText);
  Serial.print("[config] telemetry="); Serial.println(debugTelemetry ? "on" : "off");
  Serial.print("[config] focus_mode="); Serial.println(focusHoldMode ? "hold" : "tap");
}

void triggerFocusAction() {
  if (focusUseText) {
    if (focusText.length() > 0) Keyboard.print(focusText);
    Serial.println("Focus - text emitted");
  } else {
    if (!tapKeyToken(focusKey, focusMods, FOCUS_TAP_DELAY_MS)) {
      Serial.print("[warn] invalid focus_key: ");
      Serial.println(focusKey);
      return;
    }
    Serial.print("Focus - ");
    Serial.print(focusKey);
    Serial.println(" pressed");
  }
  logEvent("focus_trigger");
}

void resetDetectionTransientState() {
  blinkCount = 0;
  firstBlinkTime = 0;
  secondBlinkTime = 0;
  lastBlinkTime = millis();
  lastFocusTime = millis();
  focusOnVotes = 0;
  focusOffVotes = 0;
  focusStateChangedMs = millis();
  focusBlockedUntilMs = focusStateChangedMs + focusDebounceMs;
  debugForceFocus = false;
  setFocusState(false);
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

  bool updated = true;

  if (key == "beta") {
    betaThreshold = valueStr.toFloat();
  } else if (key == "beta_off") {
    betaThresholdOff = valueStr.toFloat();
  } else if (key == "blink_low") {
    blinkLowerThreshold = valueStr.toFloat();
  } else if (key == "blink_high") {
    blinkUpperThreshold = valueStr.toFloat();
  } else if (key == "focus_debounce") {
    focusDebounceMs = (unsigned long) valueStr.toFloat();
  } else if (key == "focus_min_on") {
    focusMinOnMs = (unsigned long) valueStr.toFloat();
  } else if (key == "focus_on_votes") {
    int v = valueStr.toInt();
    if (v >= 1 && v <= 8) focusOnVotesRequired = (uint8_t)v;
    else updated = false;
  } else if (key == "focus_off_votes") {
    int v = valueStr.toInt();
    if (v >= 1 && v <= 8) focusOffVotesRequired = (uint8_t)v;
    else updated = false;
  } else if (key == "blink_debounce") {
    blinkDebounceMs = (unsigned long) valueStr.toFloat();
  } else if (key == "double_window") {
    doubleBlinkWindowMs = (unsigned long) valueStr.toFloat();
  } else if (key == "triple_window") {
    tripleBlinkWindowMs = (unsigned long) valueStr.toFloat();
  } else if (key == "smoothing") {
    smoothingFactor = valueStr.toFloat();
  } else if (key == "telemetry") {
    String v = valueStr;
    v.toLowerCase();
    if (v == "on" || v == "1" || v == "true") debugTelemetry = true;
    else if (v == "off" || v == "0" || v == "false") debugTelemetry = false;
    else updated = false;
  } else if (key == "focus_key") {
    String normalized = normalizeKeyToken(valueStr);
    uint8_t code = 0;
    if (keyTokenToCode(normalized, code)) focusKey = normalized;
    else updated = false;
  } else if (key == "double_key") {
    String normalized = normalizeKeyToken(valueStr);
    uint8_t code = 0;
    if (keyTokenToCode(normalized, code)) doubleBlinkKey = normalized;
    else updated = false;
  } else if (key == "triple_key") {
    String normalized = normalizeKeyToken(valueStr);
    uint8_t code = 0;
    if (keyTokenToCode(normalized, code)) tripleBlinkKey = normalized;
    else updated = false;
  } else if (key == "focus_mods") {
    focusMods = normalizeModifierList(valueStr);
  } else if (key == "double_mods") {
    doubleBlinkMods = normalizeModifierList(valueStr);
  } else if (key == "triple_mods") {
    tripleBlinkMods = normalizeModifierList(valueStr);
  } else if (key == "focus_output") {
    String v = valueStr;
    v.toLowerCase();
    if (v == "text") focusUseText = true;
    else if (v == "key") focusUseText = false;
    else updated = false;
  } else if (key == "double_output") {
    String v = valueStr;
    v.toLowerCase();
    if (v == "text") doubleUseText = true;
    else if (v == "key") doubleUseText = false;
    else updated = false;
  } else if (key == "triple_output") {
    String v = valueStr;
    v.toLowerCase();
    if (v == "text") tripleUseText = true;
    else if (v == "key") tripleUseText = false;
    else updated = false;
  } else if (key == "focus_text") {
    focusText = valueStr;
  } else if (key == "double_text") {
    doubleBlinkText = valueStr;
  } else if (key == "triple_text") {
    tripleBlinkText = valueStr;
  } else if (key == "focus_mode") {
    if (valueStr == "hold") {
      focusHoldMode = true;
    } else if (valueStr == "tap") {
      focusHoldMode = false;
    } else {
      updated = false;
    }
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

void applyLineCommand(const String &line) {
  String trimmed = line;
  trimmed.trim();
  if (trimmed.length() == 0) return;

  if (trimmed == "f") {
    debugForceFocus = !debugForceFocus;
    Serial.print("Forced focus: ");
    Serial.println(debugForceFocus ? "ON" : "OFF");
    logEvent(debugForceFocus ? "force_focus_on" : "force_focus_off");
    return;
  }
  if (trimmed == "x") {
    debugForceFocus = false;
    setFocusState(false);
    Serial.println("Forced focus: OFF");
    logEvent("force_focus_off");
    return;
  }
  if (trimmed == "d") {
    triggerDoubleBlinkAction();
    return;
  }
  if (trimmed == "t") {
    triggerTripleBlinkAction();
    return;
  }
  if (trimmed == "c") {
    startCalibration();
    return;
  }
  if (trimmed == "s") {
    printSnapshot();
    return;
  }
  if (trimmed == "l") {
    debugTelemetry = !debugTelemetry;
    Serial.print("Telemetry: ");
    Serial.println(debugTelemetry ? "ON" : "OFF");
    return;
  }
  if (trimmed == "e") {
    debugEventLog = !debugEventLog;
    Serial.print("Event log: ");
    Serial.println(debugEventLog ? "ON" : "OFF");
    return;
  }
  if (trimmed == "v") {
    debugCsvLog = !debugCsvLog;
    Serial.print("CSV log: ");
    Serial.println(debugCsvLog ? "ON" : "OFF");
    if (debugCsvLog) logCsvHeader();
    return;
  }
  if (trimmed == "k") {
    debugBlinkCooldown = !debugBlinkCooldown;
    Serial.print("Blink cooldown: ");
    Serial.println(debugBlinkCooldown ? "ON" : "OFF");
    return;
  }
  if (trimmed == "h" || trimmed == "?") {
    printDebugHelp();
    return;
  }

  if (trimmed.startsWith("set ")) {
    applySetCommand(trimmed);
    return;
  }

  if (trimmed.startsWith("enable ")) {
    String valueStr = trimmed.substring(7);
    valueStr.trim();
    if (valueStr == "on") {
      detectionEnabled = true;
      resetDetectionTransientState();
      Serial.println("[enable] on");
    } else if (valueStr == "off") {
      detectionEnabled = false;
      resetDetectionTransientState();
      Serial.println("[enable] off");
    } else {
      Serial.println("[enable] usage: enable on|off");
    }
    return;
  }

  if (trimmed == "get config") {
    printConfig();
    return;
  }

  if (trimmed.startsWith("trigger ")) {
    String valueStr = trimmed.substring(8);
    valueStr.trim();
    if (valueStr == "focus") {
      triggerFocusAction();
    } else if (valueStr == "double") {
      triggerDoubleBlinkAction();
    } else if (valueStr == "triple") {
      triggerTripleBlinkAction();
    } else {
      Serial.println("[trigger] usage: trigger focus|double|triple");
    }
    return;
  }
}

void handleSerialDebug() {
  static String lineBuffer = "";
  while (Serial.available() > 0) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') {
      if (lineBuffer.length() > 0) {
        applyLineCommand(lineBuffer);
        lineBuffer = "";
      }
      continue;
    }
    if (lineBuffer.length() < 120) {
      lineBuffer += c;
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

        float clipPct = segmentSamples > 0 ? (100.0f * float(segmentClipLow + segmentClipHigh) / float(segmentSamples)) : 0.0f;
        float eegSpan = eegMax - eegMin;
        float eogSpan = eogMax - eogMin;
        int qualityScoreRaw = 100;
        if (clipPct > 0.5f) qualityScoreRaw -= 35;
        if (clipPct > 2.0f) qualityScoreRaw -= 25;
        if (eegSpan > 3.0f) qualityScoreRaw -= 20;
        if (eegSpan < 0.15f) qualityScoreRaw -= 20;
        if (eogSpan > 70.0f) qualityScoreRaw -= 20;
        if (eogSpan < 3.0f) qualityScoreRaw -= 20;
        if (qualityScoreRaw < 0) qualityScoreRaw = 0;

        if (!qualityScoreInitialized) {
          qualityScoreEma = qualityScoreRaw;
          qualityScoreInitialized = true;
        } else {
          qualityScoreEma = (QUALITY_EMA_ALPHA * qualityScoreRaw) + ((1.0f - QUALITY_EMA_ALPHA) * qualityScoreEma);
        }
        qualityStatus = updateQualityStatus(qualityScoreEma, qualityStatus);
        int qualityScore = int(qualityScoreEma + 0.5f);
        const char *qualityStatusStr = qualityStatus == QUALITY_GOOD ? "good" : (qualityStatus == QUALITY_FAIR ? "fair" : "poor");

        Serial.print("[quality] score="); Serial.print(qualityScore);
        Serial.print(" clip_pct="); Serial.print(clipPct);
        Serial.print(" eeg_span="); Serial.print(eegSpan);
        Serial.print(" eog_span="); Serial.print(eogSpan);
        Serial.print(" status="); Serial.println(qualityStatusStr);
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
  if (!detectionEnabled) {
    focusOnVotes = 0;
    focusOffVotes = 0;
    setFocusState(false);
  } else if (calibrationActive) {
    // Suppress outputs during calibration to avoid contaminating data.
  } else if (debugForceFocus) {
    focusOnVotes = 0;
    focusOffVotes = 0;
    setFocusState(true);
  } else {
    if (debugBlinkCooldown && (nowMs - lastBlinkActionMs) < BLINK_COOLDOWN_MS) {
      focusOnVotes = 0;
      if (focusKeyPressed) {
        bool holdElapsed = (nowMs - focusStateChangedMs) >= focusMinOnMs;
        if (holdElapsed) {
          focusOffVotes = focusOffVotes + 1;
          if (focusOffVotes >= focusOffVotesRequired) {
            focusOffVotes = 0;
            setFocusState(false);
          }
        }
      } else {
        focusOffVotes = 0;
      }
    } else {
      if (!focusKeyPressed) {
        focusOffVotes = 0;
        bool canEnter = nowMs >= focusBlockedUntilMs;
        if (canEnter && betaPercent >= betaThreshold) {
          focusOnVotes = focusOnVotes + 1;
          if (focusOnVotes >= focusOnVotesRequired) {
            focusOnVotes = 0;
            lastFocusTime = nowMs;
            setFocusState(true);
          }
        } else {
          focusOnVotes = 0;
        }
      } else {
        focusOnVotes = 0;
        bool holdElapsed = (nowMs - focusStateChangedMs) >= focusMinOnMs;
        if (holdElapsed && betaPercent <= betaThresholdOff) {
          focusOffVotes = focusOffVotes + 1;
          if (focusOffVotes >= focusOffVotesRequired) {
            focusOffVotes = 0;
            setFocusState(false);
          }
        } else {
          focusOffVotes = 0;
        }
      }
    }
  }

  // ---- Blink detection ----
  if (detectionEnabled && !calibrationActive &&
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

  if (detectionEnabled && !calibrationActive &&
      blinkCount == 2 && (nowMs - secondBlinkTime) > tripleBlinkWindowMs) {
    triggerDoubleBlinkAction();
    blinkCount = 0;
  }

  if (blinkCount == 1 && (nowMs - firstBlinkTime) > doubleBlinkWindowMs) {
    blinkCount = 0;
  }

  if (detectionEnabled && eogEnvelope >= blinkUpperThreshold &&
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

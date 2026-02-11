# BCI Controller (Arduino UNO R4 Minima)

## Quick Primer (EEG vs EOG)
- **EEG** (electroencephalography): measures electrical activity from the scalp; here it’s used to estimate beta‑band power as a proxy for “focus.”
- **EOG** (electrooculography): measures eye‑movement/blink artifacts; here it’s used to detect blinks reliably.

This sketch uses EEG for the **focus** channel and EOG for **blink** events.

## Setup (high level)
1. Upload the sketch to **Arduino UNO R4 Minima** using Arduino IDE.
2. Place electrodes as in the referenced build: **IN+** between **Fp1 and Fp2** on the forehead, **IN-** on the bony area behind one earlobe, and **REF** behind the other earlobe.
3. Open Serial Monitor to validate signal quality and run debug commands.

Note: For best signal quality, keep the laptop **off the charger** during recording to reduce mains interference.

## What Is the Serial Monitor?
The Serial Monitor is a simple console in Arduino IDE that sends/receives text to the board over USB.  
You can use it to trigger debug actions, view telemetry, and run calibration.

## Serial Monitor Usage
Open the Arduino IDE Serial Monitor **after uploading** the sketch. Set:
- **Baud rate:** 115200
- **Line ending:** Newline (required for `set ...` commands)

Important: detection now starts **OFF by default** on boot/reset.  
If you are using only Serial Monitor, run:
- `enable on` to start detection
- `enable off` to stop detection

Why this matters: the firmware now defaults to OFF to avoid accidental triggers
after plugging in USB. This makes behavior deterministic across Serial Monitor
and the macOS app.

Use the Serial Monitor to:
- Trigger **debug actions** without UI hardware
- Inspect **telemetry snapshots** for experiment notes
- Enable/disable **event logging** for cleaner outputs

## Debug Commands
Type a single character and send it:

- `f` — Toggle **forced focus** on/off. Simulates sustained focus regardless of beta power.
- `x` — Force focus **off** and return to normal detection.
- `d` — Trigger **double blink** action immediately.
- `t` — Trigger **triple blink** action immediately.
- `c` — Start **guided calibration** (relax → focus → blink).
- `s` — Print a **snapshot** of current metrics (beta%, envelope, min/max/avg).
- `l` — Toggle **telemetry** (periodic segment summary line).
- `e` — Toggle **event log** messages (compact event tags).
- `v` — Toggle **CSV logging** (one line per segment, good for spreadsheets).
- `k` — Toggle **blink→focus cooldown** (prevents immediate focus after blink).
- `h` or `?` — Print help.

## Serial Control Protocol (USB)
You can control the Arduino at runtime via plain text commands (newline‑delimited).
These are used by the macOS app and manual Serial Monitor workflows.

### Core commands
- `enable on` / `enable off` — Start/stop detection (OFF suppresses focus/blink outputs).
- `get config` — Prints current runtime settings.
- `trigger focus|double|triple` — Fire a test action without UI hardware.

### Runtime tuning
- `set beta=<float>`
- `set beta_off=<float>`
- `set blink_low=<float>`
- `set blink_high=<float>`
- `set focus_debounce=<ms>`
- `set focus_min_on=<ms>`
- `set focus_on_votes=<1..8>`
- `set focus_off_votes=<1..8>`
- `set blink_debounce=<ms>`
- `set double_window=<ms>`
- `set triple_window=<ms>`
- `set smoothing=<float>`

Focus precision note:
- `beta` is the **enter-focus** threshold.
- `beta_off` is the **exit-focus** threshold (hysteresis).
- `focus_on_votes` / `focus_off_votes` require consecutive windows before state changes.
- `focus_min_on` prevents immediate drop-out right after focus turns ON.
- `focus_debounce` blocks rapid re-entry after focus turns OFF.

These were added to fix the main issue: focus would drop and re-enter too quickly
with noisy single-channel EEG windows.

### Keybinds and mode
- `set focus_key=<key_name>`
- `set double_key=<key_name>`
- `set triple_key=<key_name>`
- `set focus_mode=tap|hold`

Supported `key_name` values include:
- Single characters: `w`, `a`, `1`, `/`, etc.
- Named keys: `space`, `tab`, `return`, `enter`, `escape`, `delete`, `backspace`, `forwarddelete`
- Arrow keys: `left`, `right`, `up`, `down`
- Function keys: `f1` ... `f12`

Note: All serial changes are **RAM‑only** and reset on unplug/reset.

## How to Check If Everything Is Working
After upload, you should see:
- `BCI Gaming Controller Started`
- A **session header** listing thresholds and timing values.
- A **debug help** list.

If you do **not** see these, check:
- Correct **board** selected (UNO R4 Minima).
- **Baud rate** set to 115200.
- USB cable supports data.

To validate signals:
- Type `s` to print a snapshot (beta %, envelope, min/max/avg).
- Toggle `l` for telemetry and confirm values change when you blink or focus.
- Run `c` for a guided calibration; it prints suggested thresholds.

## Extra Debug Detail (compile‑time)
If you want extra verbose segment prints, edit `control/control.ino` and **uncomment**:
- `#define DEBUG`

Then re‑upload. This adds more verbose per‑segment output.

## Debug Logs Explained

### 1) Action logs
Printed when a control action is fired:
- `Focus - w pressed` / `w released`
- `Double Blink - a pressed`
- `Triple Blink - f pressed`

Purpose: Confirm that key events are firing and verify debounce windows.

### 2) Event logs
Format:
- `[event] <label> @ <ms> ms`

Labels:
- `focus_on`, `focus_off`
- `double_blink`, `triple_blink`
- `force_focus_on`, `force_focus_off`
- `cal_start`, `cal_focus`, `cal_blink`, `cal_done`
- `eog_spike`

Purpose: Minimal, time‑stamped markers for later experiment logs.
Toggle with `e`.

### 3) Telemetry logs
Format (once per segment):
- `[telemetry] beta=<val> eeg(avg/min/max)=<...> eog(avg/min/max)=<...>`

Purpose: Quick health check of signal ranges over each segment.
Toggle with `l`.

### 3.1) Signal quality logs
Format:
- `[quality] score=<0..100> clip_pct=<...> eeg_span=<...> eog_span=<...> status=good|fair|poor`

Purpose: Practical electrode/signal stability proxy (not true impedance).
This helps detect unstable contact, clipping, or noisy ranges.

### 4) CSV logs
Format (once per segment):
- `ts_ms,beta,eeg_avg,eeg_min,eeg_max,eog_avg,eog_min,eog_max,clip_low,clip_high`

Purpose: Structured output for analysis or your experiment blog.
Toggle with `v`.

### 5) Snapshots
Triggered by `s`:
- Prints beta %, envelope value, and avg/min/max for EEG/EOG.

Purpose: Manual inspection points during calibration or demos.

## When to Use the Serial Monitor
- **Before building UI:** simulate focus/blinks and validate control mapping.
- **During calibration:** watch telemetry for reasonable ranges.
- **During experiments:** enable event logs for time‑stamped markers.
- **While tuning thresholds:** use snapshots to check beta/envelope levels.

## Runtime Control Surface
This repo now uses:
- **Arduino Serial Monitor** for manual debug and calibration
- **macOS app** (`thought/`) for runtime control and tuning

All runtime changes sent over serial are **RAM-only** and reset on unplug/reset.

## macOS App
The macOS app connects to the Arduino over USB serial and sends the same
commands as the serial protocol. Only **one** client can connect at a time.

Use the app for:
- Detection ON/OFF
- Live focus and signal-quality view
- Guided calibration
- Global and per-app keybind overrides

If the app shows "Operation not permitted" when connecting:
- Turn **App Sandbox OFF** for the app target in Xcode (Signing & Capabilities),
  or enable the appropriate USB/serial entitlement if you keep sandbox ON.

## Calibration Quality and Why It Exists
You may see:
- `[cal] quality=good` or `[cal] quality=poor`

This quality score is about **focus-vs-relax separation during calibration**, not
just electrode contact. A run can have good live signal quality but poor
calibration quality if the focus phase is not sufficiently distinct from relax.

The firmware now uses robust calibration safeguards:
- artifact/outlier rejection during relax/focus sampling
- sanity clamps to avoid unrealistic thresholds
- automatic suggestion of both `beta` and `beta_off`

If calibration quality is poor, re-run calibration with minimal eye/jaw movement
during relax/focus phases.

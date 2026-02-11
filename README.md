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

## Web UI (Vite + React + Web Serial)
This repo includes a local tuning UI at `ui/` built with Vite, React, Tailwind CSS, and shadcn/ui.

### Requirements
- Chrome or Edge (Web Serial API).
- Arduino connected via USB.

### Run the UI
```bash
cd ui
bun install
bun dev
```

Open the printed local URL in Chrome/Edge and click **Connect**.

### What the UI Does
- Streams live serial logs (events, telemetry, CSV lines).
- Sends debug commands (`f`, `d`, `t`, `c`, etc.).
- Provides sliders for thresholds and timing parameters.

### Important Note (RAM only)
Parameter changes are sent over serial and are **RAM‑only**.  
They reset when the Arduino is unplugged or reset.

### Firmware Support (now enabled)
The sketch now parses commands like:
```
set beta=12.5
set blink_low=28
```
These updates take effect immediately in RAM. For manual Serial Monitor use,
choose **Newline** as the line ending so `set ...` commands are applied.

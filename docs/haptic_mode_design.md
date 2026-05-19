# Haptic Mode Design Notes (HF: TH-D-952395-HF)

## 1. Frequency band from `motor.pdf`

Data points in the PDF (HF model):
- Broad actuator response: `5-300 Hz`
- HF resonance `F0`: `160 Hz`
- Test condition in datasheet: `+/-3.3 V`, `100 g fixture`

Recommended operating bands for this project:
- Primary strong tactile band: `140-190 Hz` (around F0)
- Recommended sweep band during tuning: `120-220 Hz`
- Extended effect-design band: `50-300 Hz` (for softer or rougher textures)

Notes:
- If your mounted mechanical load differs from the `100 g` fixture, effective peak response can shift.
- Keep command-level frequency control, but prioritize scans around `160 Hz`.

## 2. Waveform families that cover most haptic interactions

These five families provide broad haptic expressiveness while staying simple on ESP32:

1. `Transient / Impact`
- Single short pulse or double pulse.
- Use for click, keypress, edge confirmation.
- Existing modes: `CLICK`, `DOUBLE_CLICK`, `TICK`.

2. `Burst Train / Alert Rhythm`
- Repeated pulses with pauses, fixed rhythm coding.
- Use for notification urgency and semantic patterns.
- Existing modes: `ALERT`, `HEARTBEAT`, `SOS`.

3. `Sustained Vibration`
- Continuous output at near-constant amplitude.
- Use for ongoing state indication.
- Existing modes: `BUZZ`, `LONG_BUZZ`.

4. `Envelope-Shaped Dynamics`
- Time-varying amplitude envelope (rise/fall).
- Use for soft onset, release, and premium tactile feel.
- Existing modes: `RAMP_UP`, `RAMP_DOWN`, `CONFIRM`.

5. `Texture / Modulated`
- Amplitude or frequency modulation over a carrier.
- Use for roughness, granular feel, scrolling, virtual texture.
- Existing mode: `SINE_WAVE` (AM style).

## 3. `f(amp, mode)` in this firmware

Already supported in protocol:
- `HAPTIC,<motor|ALL>,<mode>,<amp>`

Meaning:
- `mode` selects one predefined waveform sequence.
- `amp` scales every step amplitude in that sequence.

This is exactly the right abstraction for fast interaction design:
- Designers choose semantic waveform by `mode`.
- Runtime intensity is tuned independently by `amp`.

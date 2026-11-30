# UAC2 88.2/96 kHz Experiment

## Goal

Experiment on `exp/uac2-96k` with UAC2 stereo, packed 24-bit samples at
88.2/96 kHz, while keeping CDC active. The stable profile on `main` remains
packed 24-bit at 44.1/48 kHz with PID `0x8104`. Do not record experiment
results in `PROGRESS.md`; keep them in this file.

## FIFO Estimate

The estimate uses the project's TinyUSB `0.19.0~3` DWC2 sizing formula:

```text
RX words = 13 + 1 + 2 * (ceil(max_packet_bytes / 4) + 1) + 2 * ep_count
```

For ESP32-S3, `ep_fifo_size` is 1024 bytes, or 256 32-bit words, and
`ep_count` is 7. TX allocation is 34 words (EP0: 16, CDC notification: 2,
CDC bulk IN: 16). The table totals RX plus TX; packet sizes are rounded up to
4-byte words for the formula.

| OUT packet size | RX words | TX words | Total words |
|---:|---:|---:|---:|
| 192 bytes | 126 | 34 | 160 |
| 294 bytes | 178 | 34 | 212 |
| 540 bytes (estimated 88.2 kHz) | 300 | 34 | 334 |
| 582 bytes (estimated 96 kHz) | 322 | 34 | 356 |

The 192-byte row is only a comparison for a packet without one-frame
headroom; it does not represent a tested profile. The actual stage-1 PCM16
packet was 196 bytes (49 frames × 4 bytes), requiring 128 RX + 34 TX = 162
words. The stable packed-PCM24 profile uses 294 bytes (49 frames × 6 bytes),
as shown above.

The 88.2/96 kHz estimates exceed 256 words. FIFO capacity is a risk
hypothesis, not a confirmed cause of host compatibility problems. Verify
against the exact component source and runtime behavior before drawing
conclusions.

TinyUSB releases 0.20.0 and 0.21.0 still use the older FIFO sizing formula;
the more space-efficient formula is present on master. This does not by itself
establish that master resolves the observed behavior.

## Options to Investigate

- Evaluate a newer TinyUSB master revision, locally patched through an ESP-IDF
  component override. Keep the override local to this experiment until its
  behavior and licensing implications are reviewed; do not modify the stable
  `main` branch's managed component.
- Recalculate FIFO allocation and validate CDC and audio endpoint behavior
  with the selected component revision.

## Pass Criteria

The experiment passes only when all of the following are verified:

- The existing 44.1/48 kHz profile continues to work.
- 88.2 and 96 kHz playback each work in Windows shared and exclusive modes.
- 88.2 and 96 kHz playback each work on Android.
- CDC remains active and functional throughout.

Record setup, firmware revision, host, sample rate, playback mode, serial
observations, and result below. Do not mark the experiment passed until every
criterion is met.

## PID and Interface String Rules

- Use PIDs `0x8200` and above for experiments, incrementing the PID for every
  distinct attempt.
- Every experimental USB interface string must begin with `EXP`.
- Never reuse the stable PID `0x8104` for an experimental firmware build.

## Experiment Log

- Not started. No 88.2/96 kHz firmware changes or host tests have been made.

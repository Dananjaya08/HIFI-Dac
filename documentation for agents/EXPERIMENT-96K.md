# UAC2 88.2/96 kHz Experiment

## Goal

Experiment on `exp/uac2-96k` with UAC2 stereo, packed 24-bit samples at
88.2/96 kHz, while keeping CDC active. The stable profile on `main` remains
packed 24-bit at 44.1/48 kHz with PID `0x8104`. Do not record experiment
results in `PROGRESS.md`; keep them in this file.

## FIFO Estimate

The first table uses the original project's TinyUSB `0.19.0~3` DWC2 sizing
formula:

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

Under that original formula, the 540/582-byte estimates require 334/356
aggregate words, exceeding the ESP32-S3's 256-word FIFO. This is the legacy
formula's estimate, not the result after the master RX-allocation change.
FIFO capacity remains a compatibility hypothesis, not a proven cause.

TinyUSB releases 0.20.0 and 0.21.0 still use the older FIFO sizing formula;
the more space-efficient formula is present on master. Reference:
[TinyUSB `dcd_dwc2.c` at `befe85e0e07afc0c87ca78598821c461d4229bc5`](https://github.com/hathach/tinyusb/blob/befe85e0e07afc0c87ca78598821c461d4229bc5/src/portable/synopsys/dwc2/dcd_dwc2.c).

The master formula calculates RX words as
`13 + 1 + max(L + 1, (P1 + 1) + (P2 + 1), high_speed_slave ? periodic_sum : 0) + 2 * ep_count`,
where packet sizes are rounded up to 32-bit words. For this full-speed ESP32-S3
configuration, `ep_count=7`; CDC bulk OUT is 64 bytes (16 words), audio OUT is
periodic, and TX allocations total 34 words (EP0 16, CDC notification 2, CDC
bulk IN 16):

| Audio OUT packet | RX words (master formula) | TX words | Total / 256 |
|---:|---:|---:|---:|
| 294 bytes | 120 | 34 | 154 |
| 540 bytes | 181 | 34 | 215 |

Thus 540 bytes fits the calculated FIFO with 41 words to spare. This calculation
is a sizing result, not proof of host playback.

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

### Attempt 1: 88.2 kHz (2026-11-30)

- The FIFO gate passed: the master reference estimates 215/256 total words for
  the 540-byte endpoint, so the 88.2 kHz attempt proceeded. The 294-byte
  endpoint estimates 154/256 words.
- Copied the locked Espressif TinyUSB `0.19.0~3` component (source commit
  `ab4a1817907ed865b10a712b5e03e5e0a9902df5`) into
  `components/espressif__tinyusb`. The local `dcd_dwc2.c` backports the master
  RX FIFO sizing/tracking logic only; the original `managed_components` copy
  was left unchanged. The backport diff is
  [`patches/tinyusb-dwc2-rx-fifo-master-befe85e.patch`](../patches/tinyusb-dwc2-rx-fifo-master-befe85e.patch).
  ESP-IDF reconfigure/build output and `build/project_description.json`
  confirm the component and compiled `dcd_dwc2.c` came from the local
  `components/espressif__tinyusb` path.
- Experimental firmware uses PID `0x8200`; audio and CDC interface strings
  both start with `EXP`. It advertises `{44100, 48000, 88200}`, with 88.2 kHz
  maximum, packed PCM24 in 3-byte subslots, and a 540-byte OUT endpoint.
  At that maximum, the software USB buffer is 4,320 bytes and `audio_buf`
  contains 1,440 int32 samples (720 stereo frames). The serial, DSP code,
  volume behavior, and I2S pin/slot configuration were not changed.
- I2S remains Philips-format 32-bit stereo to the PCM5102A on GPIO 12/13/14.
  The existing rate-change path reconfigures I2S first, then marks the DSP
  sample rate dirty; the next DSP block rebuilds PEQ coefficients using the
  new active rate. Serial showed successful `Applied sample rate: 88200 Hz`
  and transitions back to 48 kHz without an I2S error or hang.
- Normal UAC2+CDC build succeeded with ESP-IDF v6.1. The compiled descriptor
  has PID `0x8200` and `wMaxPacketSize=540` (`0x021c`); CDC endpoints are
  present. Firmware image size is 314,928 bytes; SHA-256 is
  `CBF775FF7CE78B4C61F857459B24B8CE163FED9BB4F037E18B66A9B9AF8525E7`.
  Flash to COM5 succeeded and esptool verified the written image hash. Boot
  was normal, with DSP/I2S initialized at 48 kHz and OLED initialized.
- UART activity included host clock SET_CUR changes to 44.1 kHz and 88.2 kHz,
  followed by successful `Applied sample rate` messages. Steady 48 kHz logs
  included `rx_delta=1,440,000` bytes per 5 seconds. No sustained 88.2 kHz
  stream or 88.2 kHz RX delta was captured; the expected deltas are 1,323,000
  bytes/5 s at 44.1 kHz, 1,440,000 bytes/5 s at 48 kHz, and 2,646,000 bytes/5 s
  at 88.2 kHz.
- Windows/Android playback and CDC host tests: **menunggu tes pengguna**.
  The serial clock-change observation is not host playback validation.

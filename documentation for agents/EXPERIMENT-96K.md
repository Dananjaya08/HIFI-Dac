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

### Initial diagnostic capture for intermittent crackle (2026-11-30)

- Added five-second audio-task status counters only; no gain, DSP, descriptor,
  PID, I2S data path, or audio scheduling behavior was intentionally changed.
  The status includes USB audio FIFO minimum/maximum occupancy, underrun loops,
  overwriteable-FIFO overrun packets, I2S write errors/timeouts/short writes,
  DSP average/maximum execution time and the corresponding maximum block
  duration, host and active I2S rates, applied sample-rate switches since boot,
  Feature Unit volume/mute SET_CUR counts, maximum gap between non-empty reads,
  and DWC2 isochronous OUT status counters. The USB task only increments
  request counts; it does not log each Feature Unit request. ISR paths only
  increment counters and do not log.
- FIFO overrun counts a received packet when the audio FIFO has less remaining
  space than that packet before insertion. The TinyUSB audio FIFO is
  overwriteable, so this indicates that queued samples may be overwritten.
  In this initial build, `underrun` counted audio-task iterations while
  streaming with less than one packed stereo frame available, plus a read that
  returned zero. It was an iteration count, not a direct count of audible
  glitches; the later real-time-safe build changes this counter to count only
  an actual zero-byte `tud_audio_read()` while streaming.
- `iso_out_drop` counts `GINTSTS.ISOODRP`; `iso_incomplete` counts
  `GINTSTS.PXFR_INCOMPISOOUT`. Both flags are cleared and counted in the DWC2
  interrupt handler. `GRXFSIZ` is read by the audio task after the device is
  mounted/configured.
- New status line format:

  ```text
  Audio status: stream=<0|1> host_sr=<Hz> i2s_sr=<Hz> sr_switches=<since boot> rx_packets=<total> rx_delta=<bytes>B/5s fifo=<min>..<max>/<capacity>B underrun=<zero-byte reads> fifo_overrun=<packets> i2s_err=<count> i2s_timeout=<count> i2s_short=<count> dsp_avg/max=<us>/<us> dsp_max_block=<us> fu_SET_CUR(vol/mute)=<counts>/<counts> read_gap_max=<us> read_stall_gt4ms=<count> iso_out_drop=<count> iso_incomplete=<count>
  ```

- Normal UAC2+CDC build succeeded with ESP-IDF v6.1. Flash to COM5 succeeded
  and esptool verified the application hash. Boot was normal; the serial log
  reported `USB configured: GRXFSIZ=181 words`, matching the expected RX FIFO
  allocation for the 540-byte profile.
- The connected host selected 88.2 kHz. After the partial startup interval,
  three consecutive five-second intervals reported the expected
  `rx_delta=2,646,000B/5s`; `host_sr` and `i2s_sr` both read 88200 Hz.
  Observed intervals included `fifo=0..4320/4320B`, `fifo_overrun=10` then
  `11`, `i2s_err=0`, `i2s_timeout=0`, `i2s_short=0`, and maximum read gaps
  around 18-19 ms. The largest measured DSP execution was about 0.41 ms; its
  corresponding queued block duration was about 8.16 ms. `iso_out_drop` was
  zero; `iso_incomplete` was 392 in the first stream-start interval and zero
  in the following intervals. The first interval recorded two volume SET_CUR
  requests and no mute SET_CUR requests; no controlled Windows slider-drag
  test was performed during this capture.
- This capture is evidence of FIFO saturation/overrun and read scheduling
  gaps during the 88.2 kHz stream, but does not establish the cause of the
  reported crackle. The 44.1/48 kHz rates and the Windows volume-slider
  interaction still need separate captures. Playback quality and host tests:
  **menunggu tes pengguna**.

### Moving periodic status logging off the audio task

- The audio task no longer prints the five-second status line. It updates
  interval counters/snapshots protected by a `portMUX`; a separate
  priority-1 `audio_status` task on Core 0 reads the snapshot and logs it.
  Event-driven rate-change messages (`Applied sample rate` and I2S clock
  switch/error messages) remain and can still be emitted during a rate change.
- Expanded the TinyUSB software OUT FIFO from 8 to 32 maximum packets:
  `32 × 540 = 17,280` bytes, or 32 ms at 88.2 kHz. The linear OUT FIFO is
  explicitly placed in internal DRAM and the status task verifies its
  address. The audio DSP task still reads at most 8 packets (4,320 bytes)
  per block, so the added FIFO capacity does not intentionally add playback
  delay.
- The I2S DMA ring is `8 × 256 = 2,048` stereo frames: approximately 42.67 ms
  at 48 kHz and 23.22 ms at 88.2 kHz.
- Boot from the built image reported 330,191 bytes of free internal heap
  before USB initialization and 302,831 bytes after task creation. The
  17,280-byte USB FIFO is statically allocated in DRAM, not taken from that
  free-heap figure.
- Normal UAC2+CDC build with ESP-IDF v6.1 succeeded; image size was 335,472
  bytes. The first flash of this version succeeded on COM5 and esptool
  verified the image. Boot reported `GRXFSIZ=181 words`,
  `audio_fifo_internal=1`, and the values above.
- On the first post-change 88.2 kHz capture, steady intervals reported
  `rx_delta=2,646,000B/5s`, `fifo_overrun=0`, FIFO maxima typically 534-538
  bytes out of 17,280, and DSP averages around 52 us (maximum observed in
  those intervals 233 us; largest block about 2.0 ms). Most measured read
  gaps were about 1.0 ms, with one interval showing a 19 ms gap and one
  `read_stall_gt4ms`. That run also exposed a 32.8-second read gap spanning
  the preceding idle period; the current source resets the gap baseline while
  streaming is off, so that idle time will not contaminate the next capture.
- The current source further defines `underrun` narrowly as an actual
  zero-byte `tud_audio_read()` during streaming; time spent polling while
  fewer than 6 bytes are available is not counted. The idle-gap timer is
  reset while streaming is off, preventing idle time from contaminating the
  next capture.
- The latest build was flashed to COM5; esptool reported `Hash of data
  verified` and reset the board. The 335,456-byte image has SHA-256
  `541DD9BC403F5600D2E1D5CC4A1E1264FE3A257E2EF3EC9500057FAA7742BBB3`.
  Boot was normal: I2S initialized at 48 kHz, DMA depth was reported as
  2,048 frames (42.67 ms), and internal heap was 330,191 B before USB init
  and 302,831 B after task creation. The periodic status lines were idle
  (`stream=0`, `rx_delta=0`); the host's native USB audio connection was not
  mounted during this capture, so the runtime `GRXFSIZ` and FIFO-address
  check were not repeated.
- Windows/Android listening and a post-flash 88.2 kHz streaming capture remain
  **menunggu tes pengguna**. The earlier capture with the larger FIFO showed
  zero FIFO overruns, but this does not prove that the reported crackle is
  fixed.
- The measurements indicate that the FIFO overrun seen in the earlier
  4,320-byte FIFO capture was absent during the observed 88.2 kHz intervals
  after increasing the buffer. This is not proof that the reported crackle
  is fixed. Listening test and host validation remain **menunggu tes pengguna**.

### Measuring the I2S DMA write/play lead (2026-12-01)

- Added an IRAM callback on I2S TX `on_sent`; it only atomically increments a
  DMA-buffer counter. Each completion represents 256 stereo frames. The audio
  task accumulates `bytes_written / 8` frames and samples
  `lead_frames = frames_written - frames_completed`. Lead counters reset on
  audio alternate-setting and actual sample-rate changes.
- The Core 0 status reporter logs interval lead min/max/average in ms, the
  number of samples with lead `<= 0`, seconds since alt 1 began, and whether
  the first-write lead is available. It emits one
  `STREAM START lead0=<ms>ms` line after the first successful I2S write for
  each stream start. Neither the audio task nor ISR prints these diagnostics.
- Status format addition:

  ```text
  lead_ms=<min>/<max>/<avg> lead_nonpos=<count> stream_s=<seconds> lead0_valid=<0|1> lead0_ms=<ms>
  ```

- ESP-IDF v6.1 UAC2+CDC build succeeded. The 337,040-byte image has SHA-256
  `0F9CC5EEC17DEC935F07EDF30AE6C959316F1CDE2E6B02CF13088142E9E25C36`.
  Flash to COM5 succeeded and esptool reported `Hash of data verified`.
  Boot was normal. The host selected 88.2 kHz; runtime reported
  `GRXFSIZ=181 words` and `audio_fifo_internal=1`.
- During user-started Windows playback at 88.2 kHz, steady five-second
  intervals reported `rx_delta=2,646,000B/5s`, `fifo_overrun=0`, and zero
  I2S write errors/timeouts/short writes. The observed steady lead ranges
  included `-15.67/-11.37/-13.78 ms` and approximately
  `-15.60/-12.48/-14.14 ms`; `lead_nonpos` was 4,999-5,000 per interval.
  The first successful write reported `STREAM START lead0=-13.51ms`.
- These are the requested raw counters using the specified
  `frames_written - frames_completed` formula. The lead stayed negative in
  this capture; interpretation and any audio-quality conclusion are pending
  further review/listening. No claim is made that the reported crackle is
  fixed.

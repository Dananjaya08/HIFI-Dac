# Project Knowledge

This file stores durable, evidence-backed facts and decisions. Use [PROGRESS.md](./PROGRESS.md) for chronological experiments and [ARCHITECTURE.md](./ARCHITECTURE.md) for the current design.

## Current Stable Firmware Profile

Status terbaru diverifikasi 2026-12-06; klaim tentang firmware stabil di bagian ini merujuk `main` @ `31f96764e9cf75ef32f5bc2a08056b615111df00`, kecuali disebut sebagai riwayat/branch lain.

- Stable USB profile: UAC2 Type-I stereo packed PCM24, 3-byte subslots, 44.1/48 kHz, adaptive isochronous OUT, no feedback endpoint, with CDC active. The user reports successful Windows shared/exclusive and Android playback, plus repeated rate switching.
- Stable device PID is `0x8104` (VID:PID `303A:8104`); serial remains `S3DAC-0001`.
- UAC2 audio control is interface 0. Audio streaming is interface 1: alt 0 is idle; alt 1 uses OUT endpoint `0x01`. CDC-ACM occupies interfaces 2-3.
- The board has separate USB paths: native USB OTG on GPIO 19/20 carries the DAC's UAC2 + CDC composite device; UART0 on GPIO 43/44 goes through the board's CH343 USB-to-UART bridge for console and flashing. The current `sdkconfig` selects UART console at 115200 baud and does not enable the USB CDC console, so ESP-IDF logs are expected on the CH343 serial port.
- Received USB packed PCM24 is assembled little-endian into left-justified int32/Q31 samples for DSP. The I2S output remains stereo 32-bit slots to the PCM5102A on GPIO 12/13/14.
- UAC2 master and channel volume/mute controls are applied as effective L/R gains; each channel's dB gain is the master value plus its channel value, with -90 dB as silence.
- Endpoint maximum is 294 bytes (`49` full-speed frames including one-frame headroom × 6 bytes per stereo frame); the software OUT buffer is 2,352 bytes, with room for 784 int32 samples.

## Host Compatibility Evidence

### Android

- Android's system mixer played Instagram audio through the DAC with the baseline firmware.
- Serial logs showed `alt=1`, `streaming=1`, 48 kHz, and `rx_delta=960000` bytes per 5 seconds (192,000 bytes/second), matching stereo PCM16 at 48 kHz.
- Short `alt=0` transitions occurred while Instagram playback changed or stopped; streaming resumed. Treat the RX byte delta, not `streaming=1` alone, as evidence that audio data arrived.
- On the stable packed-PCM24 PID `0x8104` profile, the user reports Android playback works normally. At maximum phone volume, OLED volume indication is approximately -8 dB; the earlier approximately -15 dB reading was on PCM16 PID `0x8102`.

### Windows

- WASAPI exclusive playback works through the DAC. USBPcap shows audio interface 1 alt 1 and isochronous OUT transfers on endpoint `0x01`.
- Device Manager shows Microsoft as provider and signer, Microsoft-supplied catalog, and `usbaudio2.sys`. No manually installed vendor audio driver is required; Windows still uses its built-in class driver.
- With the previous PID `0x8100`, Media Player shared-mode playback failed with `0xC00D36B4`, while the same FLAC played in exclusive mode. The shared capture performed UAC control queries but did not select audio interface 1 alt 1 and contained no audio isochronous OUT transfers.
- USBPcap `usbpcap/cap3 .pcapng` (2026-11-30) captured the UAC2-only diagnostic device (`303A:8100`, 145-byte configuration, two UAC interfaces and no CDC) through plug-in, selection, shared playback attempt, exclusive toggle, and unplug. Enumeration and all 118 observed control-transfer URBs succeeded. Before about 27.636 seconds after the DAC's first packet, the host did not select audio interface 1 alt 1 and sent no audio isochronous OUT. It then selected alt 1; from 27.673 to 35.697 seconds, 804 isochronous OUT URBs were submitted on endpoint `0x01`, with 802 successful completions and two `0xC0010000` cancellations during teardown. The following alt-setting transitions shut the stream down. Given the user's action order, the single audio burst most likely corresponds to the exclusive-mode phase; USBPcap itself does not label WASAPI shared versus exclusive. This confirms that removing CDC did not make the earlier shared attempt start a stream, while a later phase did start one.
- After changing the firmware PID from `0x8100` to `0x8101` (VID:PID `303A:8101`), the user confirmed audio playback through the DAC in Windows shared mode without exclusive mode. After the per-channel gain fix, the user also confirmed the Windows volume control works. No post-change USBPcap or serial RX log is available, so these are user-confirmed results without independent USB-level verification; the PID result is consistent with, but does not prove, the stale-endpoint-cache hypothesis.
- On stable PID `0x8104`, the user reports that Windows detects the DAC and shared and exclusive playback both work normally. Windows serial logs report exactly 1,440,000 received bytes per 5 seconds at 48 kHz and 1,323,000 bytes per 5 seconds at 44.1 kHz. Repeated 48↔44.1 kHz changes produce `Applied sample rate` without errors or hangs.
- The exclusive capture contains audio isochronous OUT transfers. An inspected completion reported 10 packets and `iso_error_count=0`.
- Windows' registered DAC endpoint returned a shared-engine mix format of WAVEFORMATEXTENSIBLE stereo 48 kHz, 32-bit IEEE float. This is the Windows mix format, not the USB wire format; the USB stream at the time was PCM16/48 kHz.
- A read-only snapshot showed Realtek as the Windows Console and Multimedia default endpoint. The user reports selecting PCM5102A for playback; the snapshot does not prove which endpoint a particular app used at capture time. A system-output USB capture has not yet been collected.
- Windows' friendly endpoint name has appeared as `PCM5102A 24bit/96kHz Out`, while USB descriptor strings reflected different test profiles. The string `PCM5102A 24bit packed 44.1/48kHz Test` was used for the packed-PCM24 44.1/48 kHz profile and is historical, not a pending candidate descriptor. Do not infer active USB capabilities from a possibly cached Windows friendly name.
- **User report, 2026-12-06 (`main` @ `31f9676`, tag `baseline/uac2-pcm24-packed-44k-48k-pid8104-v2`):** Mornye shared playback at 48 kHz was reported without “taser” since 2026-12-05; a prior Spotify session of 22+ minutes was also reported without it. These are user observations, not independently captured measurements.

## Interpretation Rules

- Windows' Microsoft UAC2 driver documents support for Type-I PCM and adaptive OUT. Adaptive OUT without feedback is not, by itself, evidence of an incompatibility.
- If a host capture never selects audio interface 1 alt 1 and has no endpoint `0x01` isochronous OUT transfers, the audio stream has not reached the firmware's DSP/I2S path. Do not diagnose this as an I2S packet-loss problem.
- `rx_packets` is cumulative. `rx_delta` is the number of bytes received in the reporting interval; zero while no host stream is active is expected.
- The user has confirmed Windows shared and exclusive playback on stable PID `0x8104`. Earlier captures from PID `0x8100` are historical and do not describe the stable profile.
- The USBPcap files include audio payload. Do not publish or share them publicly.

## User-Confirmed Product Requirements

- Deferred, unimplemented product target: minimum stereo 16-bit/44.1 kHz and maximum 24-bit/96 kHz. Planned common product rates are 44.1, 48, 88.2, and 96 kHz; the current experiment branch only advertises 44.1, 48, and 88.2 kHz. Validate each advertised mode with target hosts.
- The 15-band PEQ exposes exactly four user-adjustable parameters per band: filter type, frequency, Q, and gain. Do not expose a fifth per-band enable control without revisiting the requirement.
- Provide an easy-to-use companion app for PEQ and DSP control.
- Improve the mini OLED UI/UX later, after the audio path and app controls.
- Gaming mode is the lowest priority: switch the PCM5102A `FLT` input between GND and 3.3 V. Verify the module wiring, safe voltage levels, and available GPIO before implementation.

## Decisions and Deferred Work

- Keep the stable packed PCM24 44.1/48 kHz adaptive profile and PID `0x8104` as the `main` baseline. Do not switch back to the earlier feedback or custom UAC1 experiments without a separate, controlled test.
- Do not install a vendor driver; the Microsoft inbox UAC2 driver is already bound.
- Do not change descriptors speculatively. The PID experiment is consistent with stale Windows endpoint state, but does not prove the mechanism; collect a post-change USBPcap or serial RX log if further verification is needed.
- Earlier explicit-feedback experiments did not deliver audio on Android; custom UAC1 work caused enumeration/UI failures. See [PROGRESS.md](./PROGRESS.md) for the detailed history.

## DSP Decisions and Limits

- On `feature/dsp-smoothing` @ `9240558`, DSP configuration snapshots and timing/load telemetry are implemented and built, but not tested on hardware. No gain or PEQ smoothing is implemented yet.
- The `dsps_biquad_f32_ansi` recurrence used by the firmware is Direct Form II: `w[n] = x[n] - a1*w[n-1] - a2*w[n-2]`, then `y[n] = b0*w[n] + b1*w[n-1] + b2*w[n-2]`. Abruptly changing coefficients while retaining the old internal states can make a transient; the selected future PEQ transition design is two filter chains with separate states and a crossfade. This is a design decision, not an implemented feature.
- DSP clamp limits finite PEQ values to frequency `15..0.45×fs`, gain `-15..+15 dB`, and Q `0.2..15`; preamp/stage have their own limits. The `clampf` implementation only compares lower/upper bounds and does not sanitize NaN. Do not claim that clamping prevents NaN.

## Windows App Implementation Notes

- In `feature/windows-app` @ `21277b7`, WMI `Win32_PnPEntity.DeviceID`/`PNPDeviceID` identifies the device; it is not the COM port name. CDC discovery filters VID/PID in `PNPDeviceID` and extracts `(COMn)` from the WMI `Name` property. A device's `DeviceID` must not be passed as `SerialPort.PortName`.
- The app branch is built but has not been tested with the DAC. The WPF connection/editor, protocol and serial logic exist; response graph and preset UI remain unimplemented.

## Build and Baseline Notes

- ESP-IDF builds may append generated comment blocks to `sdkconfig`. Before a source-only commit, inspect `git diff -- sdkconfig`; do not commit build-generated changes. Restore only known build-generated changes, not unrelated user edits.
- The old tag `baseline/uac2-pcm24-packed-44k-48k-pid8104` points to `668428cfac703bba95e021dc9607c1e8cba017c5`. The newer tag `baseline/uac2-pcm24-packed-44k-48k-pid8104-v2` points to `main` commit `31f96764e9cf75ef32f5bc2a08056b615111df00`. Do not move or delete the old tag.

## Known Issue: Android Volume Indication (Low Priority, Undiagnosed)

- On stable packed-PCM24 PID `0x8104`, Android playback works normally and the user reports the OLED indicates approximately -8 dB at maximum phone volume. The approximately -15 dB indication was historical, on PCM16 PID `0x8102`. The cause is undiagnosed; Android retaining or mapping volume per device is a hypothesis, not a proven explanation.
- The user previously considered the indication non-blocking and compensated with +6 dB preamp. Preamp is stored in the preset and applies to all hosts, so Windows at a 0 dB host slider may reach the existing soft limiter.
- If diagnosis becomes necessary, log Feature Unit SET/GET volume and mute requests with channel number and value for Android system mixer, Android bypass, and Windows. Do not change behavior before collecting those traces.

## FIFO Capacity Hypothesis (Not Confirmed)

- The user reports stage 2 (PID `0x8103`, 24-bit samples in 4-byte slots, 392-byte endpoint) failed: Windows did not detect the DAC, and Android detected it but routed audio through the phone speaker. The report establishes the observed symptoms, not their cause.
- The project uses managed TinyUSB `0.19.0~3`. Its ESP32-S3 DWC2 entry sets `ep_fifo_size=1024` bytes (256 32-bit words). The DCD calculates shared RX FIFO words as `13 + 1 + 2 * (ceil(largest OUT packet / 4) + 1) + 2 * ep_count`, with `ep_count=7` for this ESP32-S3 controller. It configures GAHBCFG TX FIFO empty level to complete-empty, so TX allocations are not doubled.
- For the composite profile, TX allocations are EP0 64-byte control (16 words), CDC notification 8 bytes (2 words), and CDC bulk IN 64 bytes (16 words), totaling 34 words. CDC bulk OUT joins the shared RX FIFO; the audio packet sizes considered below are larger.
- Estimated RX and aggregate RX+TX requirements: 196-byte OUT -> 128 + 34 = 162 words; 392-byte OUT -> 226 + 34 = 260 words; 294-byte OUT -> the DCD rounds 294 up to 296 for FIFO calculation, giving 178 + 34 = 212 words. The 392-byte profile failed per user report, while the 294-byte stable profile works; this strongly supports FIFO capacity as an explanation, but it is not proven without TinyUSB runtime logs.
- TinyUSB releases 0.20.0 and 0.21.0 still use the older FIFO sizing formula; the more space-efficient formula is present on master. This observation alone does not prove that master resolves the issue.
- For packed PCM24, the estimated endpoint maxima at 88.2 kHz and 96 kHz are approximately 540 and 582 bytes, implying 334 and 356 aggregate words by this formula, likely beyond 256 words. The 88.2 kHz rate is in the experiment branch; 96 kHz is a deferred, unimplemented product target. This remains a hypothesis; options to investigate later include a newer TinyUSB, removing CDC, or limiting sample rates. Do not treat these as selected fixes.

## Reference Repository Findings

Reviewed `agooddaytowork/dq-dsp-firmware` at commit `f1d1105077d40f47ed66155339a0756fd15ec290`:

- Its README calls the device UAC1, but the checked-in `usb_device_uac` descriptor definitions use UAC2-specific clock-source descriptors and `bcdADC = 0x0200`. The app's descriptor override changes the serial string only. Treat the README's UAC1 label and cross-OS claim as unverified, not as evidence that its current firmware is UAC1.
- The bundled component README explicitly warns that its configuration cannot be compatible with Windows and Linux simultaneously; macOS also has an opt-in feedback-format correction. This is not a demonstrated universal cross-OS solution.
- Its current audio path uses asynchronous OUT plus an explicit feedback endpoint and a ring-buffer-based feedback controller. The project includes host-side feedback/data-path tests, but documents that they do not emulate USB host timing or hardware DMA.
- Its `usb_audio.c` records a regression where a composite UAC + WebUSB vendor descriptor broke macOS, so it temporarily returned to UAC-only. Control is sent over the separate USB-Serial-JTAG/UART0 link. This makes an audio-only descriptor test a useful isolation experiment for this project, but does not prove CDC is the cause of the Windows shared-mode failure.
- [Issue #2](https://github.com/agooddaytowork/dq-dsp-firmware/issues/2) attributes playback glitches after 1–2 minutes to two simultaneous feedback loops (USB stack and application). That is a sustained clock-drift issue, not evidence about Windows shared-mode stream startup; it reinforces keeping a single clock-recovery owner if feedback is revisited.
- The reference repository is GPL-3.0. No source code was copied. Reuse of its implementation would require an explicit licensing decision; behavioral ideas can instead be evaluated and implemented independently.

Implemented a `USB_DAC_UAC_ONLY` diagnostic build option, default off. The separate `build-uac-only` build succeeded; parsing its binary confirms a 145-byte configuration descriptor with two UAC interfaces and only audio OUT endpoint `0x01`. The normal build remains a 211-byte, four-interface UAC2+CDC composite with its existing CDC endpoints. On 2026-11-30, the UAC2-only binary was flashed to COM5; esptool verified the application hash, and UART logs confirmed normal boot and reported CDC control disabled. The user's `cap3 .pcapng` capture shows that the shared-attempt portion still did not select audio alt 1, while a later portion selected alt 1 and sent audio data. Based on the supplied test order, the stream most likely belongs to the exclusive-mode phase, though the capture cannot label the WASAPI mode itself. Removing CDC alone was not sufficient to make the earlier shared attempt start a stream. Keep serial diagnostics on the separate CH343/UART0 path. Do not switch to UAC1 or add explicit feedback as part of this test.

Reviewed `volodya7292/portcard-esp` at commit `409a04207ec7ffac93284f43bb696adb0a87c217`:

- Its README and descriptors identify UAC2 stereo PCM16/48 kHz, adaptive isochronous OUT, no feedback endpoint, and no CDC interface. This is substantially the same transport profile as this project's UAC2-only diagnostic build, not a UAC1 implementation.
- Its descriptor differs in function category (`AUDIO_FUNC_CONVERTER`), output terminal (`HEADPHONES` with association 0), and Feature Unit controls (master-only). This project currently uses desktop-speaker category/terminal, a nonzero output-terminal association, and advertises mute/volume on master and both channels. These are testable descriptor differences, not proven defects.
- The repository has no issue reports or automated host-compatibility tests establishing Windows WASAPI shared-mode success. Its README documents a UAC2 device and audio use case, so treat shared-mode compatibility as unverified.
- The PortCard repository is MIT-licensed. No code from either reference repository has been copied into this project.

## External References

- [Microsoft USB Audio 2.0 Drivers](https://learn.microsoft.com/en-us/windows-hardware/drivers/audio/usb-2-0-audio-drivers)
- [ESP32-S3 UAC2 Windows qualification discussion (Draft/HOLD)](https://github.com/techrote/USBaudio-ESP32S3/pull/23) — a field report only, not a normative source or code to copy.
- [DQ-DSP firmware reference repository (GPL-3.0)](https://github.com/agooddaytowork/dq-dsp-firmware/tree/f1d1105077d40f47ed66155339a0756fd15ec290)
- [PortCard ESP firmware reference repository (MIT)](https://github.com/volodya7292/portcard-esp/tree/409a04207ec7ffac93284f43bb696adb0a87c217)

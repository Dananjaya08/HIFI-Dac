# Project Knowledge

This file stores durable, evidence-backed facts and decisions. Use [PROGRESS.md](./PROGRESS.md) for chronological experiments and [ARCHITECTURE.md](./ARCHITECTURE.md) for the current design.

## Current Firmware Candidate

- Candidate diagnostic USB profile: UAC2 Type-I stereo PCM24 in 4-byte slots, 44.1/48 kHz, adaptive isochronous OUT, no feedback endpoint. Host validation is pending.
- Candidate device PID is `0x8103` (VID:PID `303A:8103`); serial remains `S3DAC-0001`.
- UAC2 audio control is interface 0. Audio streaming is interface 1: alt 0 is idle; alt 1 uses OUT endpoint `0x01`. CDC-ACM occupies interfaces 2-3.
- The board has separate USB paths: native USB OTG on GPIO 19/20 carries the DAC's UAC2 + CDC composite device; UART0 on GPIO 43/44 goes through the board's CH343 USB-to-UART bridge for console and flashing. The current `sdkconfig` selects UART console at 115200 baud and does not enable the USB CDC console, so ESP-IDF logs are expected on the CH343 serial port.
- Received USB PCM24 is left-justified in 32-bit slots and passed through as int32/Q31 to DSP. The I2S output remains stereo 32-bit slots to the PCM5102A on GPIO 12/13/14.
- UAC2 master and channel volume/mute controls are applied as effective L/R gains; each channel's dB gain is the master value plus its channel value, with -90 dB as silence.
- Endpoint maximum is 392 bytes (`48,000 Hz × 4 bytes × 2 channels`, including one-frame headroom); the software OUT buffer is 3,136 bytes. The build, COM5 flash, and hash verification succeeded; boot was normal at 48 kHz. Host playback and rate switching at PID `0x8103` are not yet validated; earlier PID `0x8101` is the last profile with user-confirmed Windows shared playback and volume control.

## Host Compatibility Evidence

### Android

- Android's system mixer played Instagram audio through the DAC with the baseline firmware.
- Serial logs showed `alt=1`, `streaming=1`, 48 kHz, and `rx_delta=960000` bytes per 5 seconds (192,000 bytes/second), matching stereo PCM16 at 48 kHz.
- Short `alt=0` transitions occurred while Instagram playback changed or stopped; streaming resumed. Treat the RX byte delta, not `streaming=1` alone, as evidence that audio data arrived.

### Windows

- WASAPI exclusive playback works through the DAC. USBPcap shows audio interface 1 alt 1 and isochronous OUT transfers on endpoint `0x01`.
- Device Manager shows Microsoft as provider and signer, Microsoft-supplied catalog, and `usbaudio2.sys`. No manually installed vendor audio driver is required; Windows still uses its built-in class driver.
- With the previous PID `0x8100`, Media Player shared-mode playback failed with `0xC00D36B4`, while the same FLAC played in exclusive mode. The shared capture performed UAC control queries but did not select audio interface 1 alt 1 and contained no audio isochronous OUT transfers.
- USBPcap `usbpcap/cap3 .pcapng` (2026-11-30) captured the UAC2-only diagnostic device (`303A:8100`, 145-byte configuration, two UAC interfaces and no CDC) through plug-in, selection, shared playback attempt, exclusive toggle, and unplug. Enumeration and all 118 observed control-transfer URBs succeeded. Before about 27.636 seconds after the DAC's first packet, the host did not select audio interface 1 alt 1 and sent no audio isochronous OUT. It then selected alt 1; from 27.673 to 35.697 seconds, 804 isochronous OUT URBs were submitted on endpoint `0x01`, with 802 successful completions and two `0xC0010000` cancellations during teardown. The following alt-setting transitions shut the stream down. Given the user's action order, the single audio burst most likely corresponds to the exclusive-mode phase; USBPcap itself does not label WASAPI shared versus exclusive. This confirms that removing CDC did not make the earlier shared attempt start a stream, while a later phase did start one.
- After changing the firmware PID from `0x8100` to `0x8101` (VID:PID `303A:8101`), the user confirmed audio playback through the DAC in Windows shared mode without exclusive mode. After the per-channel gain fix, the user also confirmed the Windows volume control works. No post-change USBPcap or serial RX log is available, so these are user-confirmed results without independent USB-level verification; the PID result is consistent with, but does not prove, the stale-endpoint-cache hypothesis.
- The exclusive capture contains audio isochronous OUT transfers. An inspected completion reported 10 packets and `iso_error_count=0`.
- Windows' registered DAC endpoint returned a shared-engine mix format of WAVEFORMATEXTENSIBLE stereo 48 kHz, 32-bit IEEE float. This is the Windows mix format, not the USB wire format; the USB stream at the time was PCM16/48 kHz.
- A read-only snapshot showed Realtek as the Windows Console and Multimedia default endpoint. The user reports selecting PCM5102A for playback; the snapshot does not prove which endpoint a particular app used at capture time. A system-output USB capture has not yet been collected.
- Windows' friendly endpoint name has appeared as `PCM5102A 24bit/96kHz Out`, while earlier USB descriptor strings reflected older test profiles. The current candidate descriptor string is `PCM5102A 24bit 44.1/48kHz Test`. Do not infer active USB capabilities from a possibly cached Windows friendly name.

## Interpretation Rules

- Windows' Microsoft UAC2 driver documents support for Type-I PCM and adaptive OUT. Adaptive OUT without feedback is not, by itself, evidence of an incompatibility.
- If a host capture never selects audio interface 1 alt 1 and has no endpoint `0x01` isochronous OUT transfers, the audio stream has not reached the firmware's DSP/I2S path. Do not diagnose this as an I2S packet-loss problem.
- `rx_packets` is cumulative. `rx_delta` is the number of bytes received in the reporting interval; zero while no host stream is active is expected.
- WASAPI exclusive success alone does not establish Windows shared-mode compatibility. The user confirmed shared-mode playback on the previous PID `0x8101`; current PID `0x8103` host behavior is still awaiting tests. Captures from PID `0x8100` are historical.
- The USBPcap files include audio payload. Do not publish or share them publicly.

## User-Confirmed Product Requirements

- Product audio range: minimum stereo 16-bit/44.1 kHz and maximum 24-bit/96 kHz. Planned common rates are 44.1, 48, 88.2, and 96 kHz; validate each advertised mode with target hosts.
- The 15-band PEQ exposes exactly four user-adjustable parameters per band: filter type, frequency, Q, and gain. Do not expose a fifth per-band enable control without revisiting the requirement.
- Provide an easy-to-use companion app for PEQ and DSP control.
- Improve the mini OLED UI/UX later, after the audio path and app controls.
- Gaming mode is the lowest priority: switch the PCM5102A `FLT` input between GND and 3.3 V. Verify the module wiring, safe voltage levels, and available GPIO before implementation.

## Decisions and Deferred Work

- Keep the candidate PCM24-in-32-bit-slot 44.1/48 kHz adaptive profile and PID `0x8103` unchanged during host testing. The last user-confirmed Windows shared playback and volume control were on the earlier PID `0x8101` profile. Do not switch back to the earlier feedback or custom UAC1 experiments without a separate, controlled test.
- Do not install a vendor driver; the Microsoft inbox UAC2 driver is already bound.
- Do not change descriptors speculatively. The PID experiment is consistent with stale Windows endpoint state, but does not prove the mechanism; collect a post-change USBPcap or serial RX log if further verification is needed.
- Earlier explicit-feedback experiments did not deliver audio on Android; custom UAC1 work caused enumeration/UI failures. See [PROGRESS.md](./PROGRESS.md) for the detailed history.

## Known Issue: Android Volume Indication (Low Priority, Undiagnosed)

- The user reports that with Android volume at 100%, the OLED's effective volume indication remains around -15 dB. Windows volume indication behaved normally on its tested profile. The Android route is unknown: system mixer versus bypass has not been determined.
- Possible hypotheses only, not established causes: Android writes both master and per-channel volume controls that firmware adds; Android maps 100% to a value below 0 dB; or a value from a previous host remains.
- The user considers this non-blocking and compensates with +6 dB preamp. Preamp is stored in the preset and applies to all hosts, so Windows at a 0 dB host slider may reach the existing soft limiter.
- If diagnosis becomes necessary, log Feature Unit SET/GET volume and mute requests with channel number and value for Android system mixer, Android bypass, and Windows. Do not change behavior before collecting those traces.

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

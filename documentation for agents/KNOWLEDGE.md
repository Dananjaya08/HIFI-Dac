# Project Knowledge

This file stores durable, evidence-backed facts and decisions. Use [PROGRESS.md](./PROGRESS.md) for chronological experiments and [ARCHITECTURE.md](./ARCHITECTURE.md) for the current design.

## Verified Firmware Baseline

- Current diagnostic USB profile: UAC2 Type-I stereo PCM, 16-bit/48 kHz, adaptive isochronous OUT, no feedback endpoint.
- UAC2 audio control is interface 0. Audio streaming is interface 1: alt 0 is idle; alt 1 uses OUT endpoint `0x01`. CDC-ACM occupies interfaces 2-3.
- The board has separate USB paths: native USB OTG on GPIO 19/20 carries the DAC's UAC2 + CDC composite device; UART0 on GPIO 43/44 goes through the board's CH343 USB-to-UART bridge for console and flashing. The current `sdkconfig` selects UART console at 115200 baud and does not enable the USB CDC console, so ESP-IDF logs are expected on the CH343 serial port.
- Received USB PCM16 is converted to Q31 before DSP. The I2S output remains stereo 32-bit slots to the PCM5102A on GPIO 12/13/14.
- This profile was built and flashed to COM5 with hash verification. Preserve it as the diagnostic recovery baseline until a replacement is built and validated.

## Host Compatibility Evidence

### Android

- Android's system mixer played Instagram audio through the DAC with the baseline firmware.
- Serial logs showed `alt=1`, `streaming=1`, 48 kHz, and `rx_delta=960000` bytes per 5 seconds (192,000 bytes/second), matching stereo PCM16 at 48 kHz.
- Short `alt=0` transitions occurred while Instagram playback changed or stopped; streaming resumed. Treat the RX byte delta, not `streaming=1` alone, as evidence that audio data arrived.

### Windows

- WASAPI exclusive playback works through the DAC. USBPcap shows audio interface 1 alt 1 and isochronous OUT transfers on endpoint `0x01`.
- Device Manager shows Microsoft as provider and signer, Microsoft-supplied catalog, and `usbaudio2.sys`. No manually installed vendor audio driver is required; Windows still uses its built-in class driver.
- Media Player shared-mode playback failed with `0xC00D36B4`, while the same FLAC played in exclusive mode. The shared capture performed UAC control queries but did not select audio interface 1 alt 1 and contained no audio isochronous OUT transfers.
- The exclusive capture contains audio isochronous OUT transfers. An inspected completion reported 10 packets and `iso_error_count=0`.
- Windows' registered DAC endpoint returned a shared-engine mix format of WAVEFORMATEXTENSIBLE stereo 48 kHz, 32-bit IEEE float. This is the Windows mix format, not the USB wire format; the USB diagnostic stream remains PCM16/48 kHz.
- A read-only snapshot showed Realtek as the Windows Console and Multimedia default endpoint. The user reports selecting PCM5102A for playback; the snapshot does not prove which endpoint a particular app used at capture time. A system-output USB capture has not yet been collected.
- Windows' friendly endpoint name has appeared as `PCM5102A 24bit/96kHz Out`, while the current USB descriptor string is `PCM5102A 16bit/48kHz Test`. Do not infer the active USB capabilities from a possibly cached Windows friendly name.

## Interpretation Rules

- Windows' Microsoft UAC2 driver documents support for Type-I PCM and adaptive OUT. Adaptive OUT without feedback is not, by itself, evidence of an incompatibility.
- If a host capture never selects audio interface 1 alt 1 and has no endpoint `0x01` isochronous OUT transfers, the audio stream has not reached the firmware's DSP/I2S path. Do not diagnose this as an I2S packet-loss problem.
- `rx_packets` is cumulative. `rx_delta` is the number of bytes received in the reporting interval; zero while no host stream is active is expected.
- WASAPI exclusive success does not establish Windows shared-mode compatibility. Android system-mixer success establishes that exclusive mode is not universally required, but Android and Windows use different host audio stacks.
- The USBPcap files include audio payload. Do not publish or share them publicly.

## User-Confirmed Product Requirements

- Product audio range: minimum stereo 16-bit/44.1 kHz and maximum 24-bit/96 kHz. Planned common rates are 44.1, 48, 88.2, and 96 kHz; validate each advertised mode with target hosts.
- The 15-band PEQ exposes exactly four user-adjustable parameters per band: filter type, frequency, Q, and gain. Do not expose a fifth per-band enable control without revisiting the requirement.
- Provide an easy-to-use companion app for PEQ and DSP control.
- Improve the mini OLED UI/UX later, after the audio path and app controls.
- Gaming mode is the lowest priority: switch the PCM5102A `FLT` input between GND and 3.3 V. Verify the module wiring, safe voltage levels, and available GPIO before implementation.

## Decisions and Deferred Work

- Keep the working 16-bit/48 kHz adaptive profile while diagnosing Windows shared mode. Do not switch back to the earlier feedback or custom UAC1 experiments without a separate, controlled test.
- Do not install a vendor driver to address the current shared-mode issue; the Microsoft inbox UAC2 driver is already bound.
- Do not change descriptors speculatively. Record a hypothesis, change one relevant variable, build, and validate on hardware before adopting a new baseline.
- Earlier explicit-feedback experiments did not deliver audio on Android; custom UAC1 work caused enumeration/UI failures. See [PROGRESS.md](./PROGRESS.md) for the detailed history.

## External References

- [Microsoft USB Audio 2.0 Drivers](https://learn.microsoft.com/en-us/windows-hardware/drivers/audio/usb-2-0-audio-drivers)
- [ESP32-S3 UAC2 Windows qualification discussion (Draft/HOLD)](https://github.com/techrote/USBaudio-ESP32S3/pull/23) — a field report only, not a normative source or code to copy.

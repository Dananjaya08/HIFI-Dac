# ESP32-S3 High-Performance USB DAC

Firmware for an ESP32-S3 USB DAC using a PCM5102A I2S DAC and real-time DSP.

## Current status

- Candidate diagnostic USB profile: UAC2 stereo PCM16, 44.1/48 kHz, adaptive isochronous OUT, PID `0x8102`; Windows/Android playback tests are pending.
- Android system-mixer playback and Windows WASAPI exclusive playback were verified on the previous PID `0x8101` firmware.
- Windows shared-mode audio and volume control were confirmed by the user on the previous PID `0x8101` firmware. The current PID `0x8102` profile has not yet been host-validated.
- Remaining product target: 16-bit/88.2 kHz through 24-bit/96 kHz is not implemented; the current 44.1/48 kHz candidate still needs host validation.

## Hardware connections

- PCM5102A: BCK GPIO 12, LCK/WS GPIO 13, DIN GPIO 14.
- Native USB OTG: GPIO 19/20 for DAC audio and CDC control.
- UART0 via CH343: GPIO 43/44 for serial console and flashing.

See [documentation for agents/README.md](./documentation%20for%20agents/README.md) for pinout and build instructions.

## Project documentation

- [Architecture](./documentation%20for%20agents/ARCHITECTURE.md)
- [Progress and test history](./documentation%20for%20agents/PROGRESS.md)
- [Verified knowledge and decisions](./documentation%20for%20agents/KNOWLEDGE.md)
- [CDC control protocol](./documentation%20for%20agents/PROTOCOL.md)
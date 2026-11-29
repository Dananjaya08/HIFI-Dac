# ESP32-S3 High-Performance USB DAC

Firmware for an ESP32-S3 USB DAC using a PCM5102A I2S DAC and real-time DSP.

## Current status

- Diagnostic USB audio profile: UAC2 stereo PCM16, 48 kHz, adaptive isochronous OUT.
- Android system-mixer playback and Windows WASAPI exclusive playback have been verified.
- The user confirms Windows shared-mode audio and the Windows volume control work with PID `0x8101` and the per-channel gain fix. No post-change USBPcap capture has been collected.
- Product target: stereo 16-bit/44.1 kHz through 24-bit/96 kHz; the wider range is not yet implemented or validated.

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
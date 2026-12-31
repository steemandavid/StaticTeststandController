# Status of the firmware (2026-12-31)

Everything in FSD v3.1 §4 to §8 is written. **Nothing has run on real hardware yet**: the carrier board has not been built.

## Tested

| How | What |
|---|---|
| On the PC, `scripts/test_host.sh` | RLC decoding, end of a recording (T-32, T-33, T-47, T-48), results, calibration fit, file format; the page makes the same CSV as the firmware |
| On the PC with simulated hardware | Normal test, SD card pulled out and put back (T-21), no card, aborted tests (T-31), not armed (T-34), power loss (T-22), damaged settings (T-23), internal flash full (T-25), both copies equal (T-27), ADC failure, armed again while saving |
| In Espressif's emulator, with smaller buffers and made-up samples | Start-up, tasks, internal flash, web server, login, commands, WebSocket, one recording with a complete copy in the browser. Not possible there: SPI, I2C, PSRAM, Wi-Fi |

## Only testable on hardware

| Part | Check first |
|---|---|
| ADS1256 | Does it answer, and does a frame fit in 1 ms? The console prints `ADS1256 ok`; the page must show 1000 readings/s (T-11) |
| Correction of the gain between load cell and pressure input | Known voltages (T-10) |
| Detection of a missing load cell | Unplug it: the page must show NO-GO within seconds |
| Thermocouple | Reads room temperature; unplugged shows *None connected* |
| DS3231 | Time kept without power (T-26); the seconds must change on the falling edge of the 1 Hz output |
| SD card | Speed and T-20 to T-22 with the real card |
| Wi-Fi | T-12, T-37, T-38 |
| All tests of FSD §10 with the RLC | Before any live motor |

# Changelog

All notable changes to the Static Test Stand Controller firmware will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Firmware 3.1 - 2026-12-31
- **New firmware for the data logger**, following FSD v3.1; replaces the v2.0 BASE and REMOTE firmware and their test scripts. Not yet run on hardware
  - 1000 frames/s from the ADS1256 (30 kSPS setting), thermocouple, break wires, RLC decoding, exact ignition and break times by interrupt
  - Recording to PSRAM, SD card and internal flash, with checksums, repair of a damaged SD copy, and recovery after power loss
  - Case temperature: recording continues until the cooling curve is in it
  - Web page with *Prepare*, *Live*, *Results*, *Calibration*, *Logs* and *Settings*, and a copy of every sample in the browser
  - Every logger makes its own random Wi-Fi password at the first start
- **Tests**: `scripts/test_host.sh` runs the logic, the page's calculations and 12 simulated test days on the PC
- FSD: rules added that turned up while programming (30 kSPS, RLC cable lost, armed again while saving, thrust zero per test)

### Hardware, revision O - 2026-12-31
- **Logger carrier board, revision O**, after a design review. ERC and DRC clean; not built
  - Board 159.2 x 159 mm for the full 160 mm Hammond enclosure: no sawing
  - Front and back panel: cooling slots of 2 mm, low for air in and high for air out. The enclosure itself is not changed
  - Front panel: text "2027 www.steeman.be". JLCPCB gerbers for both panels in `hardware/fab/`
  - SD card: C15 (22 uF), new C30 (100 nF) and pull-up R12 next to the module
  - ADC: new C28 (10 uF) and C29 (100 nF) at the 5 V pin; LM78M05 and L78L05 moved beside the module. Module turned half a turn: analogue inputs at the board edge, digital pins towards the ESP32. Input filters under its analogue half
  - New R35 (100 k) keeps the buzzer silent during start-up
  - Regulator heat checked: no heat sink needed. More cooling copper and vias at the three linear regulators
  - 52 test points, listed in `hardware/testpoints.py`
  - 86 SMD parts, 12 of 32 part numbers "extended" at JLCPCB (10 nF and MMBT3904 replaced by basic parts), so that the cheaper Economic assembly is possible
  - Status LED D16: 5 mm RGB LED (common cathode, hand-soldered) on GPIO 3, 46 and 45 instead of a side-looking addressable LED. New R36 and R37, C25 removed. Panel hole 5.6 mm; firmware drives it with PWM
  - Paper print is now A4 portrait

### Hardware, revision N - 2026-12-31
- **Logger carrier board, revision N**. ERC and DRC clean; not built
  - New: one type K thermocouple input (J14, MAX31855K on the ADC's SPI bus, chip select on GPIO 2)
  - Back panel order: load cell, pressure, break wires 1-4, temperature, igniter tap, RLC. The four break wire terminals share one opening
  - LM317L and L78L05 circuits moved to the middle of the board, RLC optocouplers to the back right corner
  - 82 SMD parts; one extra 2-way Phoenix header and plug in the Farnell BOM
  - FSD: with a thermocouple connected, recording continues until the case temperature peaks and then for the same time again

### Hardware - 2026-12-30
- **Logger carrier board, revision M**: schematic, routed board, front and back panel, previews and JLCPCB files in `hardware/`. ERC and DRC clean. Nothing built or measured yet
  - Hammond 1455T1601 extrusion sawn to 120 mm, board 159.2 x 119 mm; RLC and igniter nets isolated by 4 mm
  - 78 SMD parts by JLCPCB, 16 parts by hand, ordered at Farnell: `hardware/fab/farnell_bom.csv`
- **Changed from revision L to M**
  - Power switch: E-Switch 100SP1T2B4M6QE (5 A at 28 V DC), larger footprint; Q2, D1 and R28 moved back. ON side taken from the manufacturer's drawing (lever towards the battery connector)
  - Battery holder: Keystone 103, turned a quarter so that it stays out of the enclosure slot
  - Terminals: Phoenix MSTBA/MSTB 5.08 instead of Kefa; J3 and J7 to J10 moved about 1 mm, back panel openings 0.6 mm wider than the header on each side
  - `generate_fab.py` stops when a hand-soldered part is missing from the Farnell BOM; `lcsc_parts.py` covers the SMD parts only

### Before ordering
- Lay the Farnell parts on the 1:1 print (101 % on the owner's printer), above all the XT30 (Multicomp MP011756): its drawing could not be compared with the Amass footprint
- Farnell order codes come from search results; check stock and price. Choose one of the two enclosures
- Check U3, U4, U5, U13 and D16 in the JLCPCB placement preview
- Order the panels only after measuring the assembled board: opening heights are estimates

### Changed
- **FSD v3.0: project becomes a data logger** - Firing moves to the ESP32 Rocket Launch Controller; v2.0 specs and igniter documents marked as superseded. No firmware change yet.

### Fixed
- **Button LED GPIO Configuration** - Fixed button LED (GPIO 17) not being configured as output
  - Added gpio_config() call to button_led_init()
  - Button LED now properly toggles on/off during tests
  - Fixes issue where button LED test always showed as ON

- **Test Script GPIO READ Bug** - Fixed test script not sending TEST prefix for GPIO commands
  - Removed incorrect condition that skipped "TEST " prefix for GPIO commands
  - All GPIO READ/WRITE commands now properly prefixed with "TEST "
  - Fixes issue where GPIO diagnostic showed -1 (ERROR) for all pins

- **Interactive Test Script Improvements** - Enhanced test clarity and user experience
  - Button press tests now show clear two-step process: "Press Enter to START" → "Press button NOW"
  - Button LED test uses OFF→ON blink sequence for clear visibility
  - Added GPIO diagnostic section showing real-time pin states
  - Added polling debug output during button tests
  - Fixed ask_user() invalid parameter bug

### Added
- **JSON Test Results Output** - Both test scripts now output detailed JSON results
  - `interactive_test.py`: Creates `test_results/test_run_YYYYMMDD_HHMMSS.json`
  - `diagnostic.py`: Creates `test_results/diagnostic_YYYYMMDD_HHMMSS.json`
  - Each test result includes timestamp, duration, full device response
  - Final summary includes totals, category breakdown, success rate
  - Enables automated analysis and learning from test runs

### Changed
- Test results are now saved to both `.log` and `.json` files
- Test script displays file paths at completion for easy access

## [1.0.54] - 2026-02-10

### Fixed
- **State Transition Testing** - Fixed state transitions failing during automated tests
  - Added test mode flag to prevent automatic HALT transitions during testing
  - State machine now continuously drains events when in test mode
  - Added TEST_MODE ON/OFF commands to test protocol
  - All 7/7 state transitions now passing in automated tests

### Added
- **Automated State Broadcast Verification** - State broadcast test now fully automated
  - Added BASE_STATE command to REMOTE to query received BASE state
  - Test automatically compares BASE state with REMOTE's received state
  - Eliminates need for visual verification during automated testing

### Changed
- State broadcast test no longer requires manual visual verification
- WELCOME state skipped in transition tests (auto-transitions to IDLE by design)

## [1.0.53] - 2026-02-08

### Fixed
- **BASE Unit Crash Fix** - Fixed critical crash caused by stack overflow and task starvation in test protocol task
  - Increased test_protocol_task stack size from 4KB to 16KB
  - Increased task priority from 1 (lowest) to 3 (same as buzzer/display tasks)
  - Fixes issue where BASE would stop responding after LED/buzzer tests

- **Buzzer PWM Tone Generation** - Implemented proper PWM-based buzzer using LEDC driver
  - Changed from GPIO toggling to 4000Hz PWM with 50% duty cycle
  - Fixed buzzer not turning off after tests (added `ledc_stop()`)
  - Buzzer now works with tone() function like Arduino reference

- **Safe State GPIO Test** - Fixed incorrect GPIO pin numbers
  - Changed from GPIO 40 & 41 to correct pins: GPIO 4 (power) & GPIO 41 (control)
  - Test now verifies igniter safety properly

- **Interactive Test Improvements**
  - Fixed logging - log files now flush immediately after each write
  - Added firmware verification on connection (detects wrong firmware)
  - Increased button/switch test timeouts from 10-30s to 50s
  - Fixed LED test to restore state color after testing
  - Improved error messages with possible causes

- **Test Protocol Enhancements**
  - Added LED STATE command to restore LED to current state color
  - Fixed ESP-IDF v5.5 compatibility (clk_src → clk_cfg)

### Added
- **Firmware Verification** - Automatic firmware type verification on connection
  - Detects if BASE/REMOTE firmware is on wrong unit
  - Shows clear warning message if firmware mismatch detected

- **Diagnostic Tool** - Created `scripts/diagnostic.py`
  - Quick health check for both units
  - Tests PING, INFO, TASKS commands
  - Helps identify crashed units

- **Parallel Build/Flash Script** - Created `scripts/build_and_flash_all.sh`
  - Builds BASE and REMOTE in parallel
  - Flashes both units simultaneously
  - Returns error if either fails

### Changed
- Test protocol task now runs at priority 3 (was priority 1)
- Test protocol task stack size increased to 16384 bytes (was 4096)

## [1.0.0 - 1.0.52] - 2026-02-01 to 2026-02-07

### Added
- Initial implementation of BASE and REMOTE firmware
- ESP-NOW communication protocol
- State machine with 13 states (INIT, IDLE, ARMED, HALT, etc.)
- RGB LED controller with WS2812 Neopixel support
- OLED display driver (SSD1306) for REMOTE unit
- Buzzer controller with PWM tone generation
- Input handler for button and switch inputs
- Safety watchdog with automatic safe state entry
- Serial test protocol for automated/interactive testing
- SD card logging for BASE unit
- ADC support for AS1256 ADC
- RTC support (DS1307)
- Battery monitoring for REMOTE unit

### Architecture
- **BASE Unit**: Data acquisition, state management, safety control
  - Reads pressure from AS1256 ADC
  - Logs data to SD card
  - Manages igniter control
  - State machine for test sequences

- **REMOTE Unit**: User interface and control
  - OLED display for status
  - Button for ignition control
  - Arm/Safe switch
  - Sends commands to BASE via ESP-NOW

- **Communication**: ESP-NOW protocol between BASE and REMOTE
  - Bidirectional command passing
  - Heartbeat monitoring
  - Automatic watchdog on communication loss

---

## Version Format

Version numbers follow Semantic Versioning: MAJOR.MINOR.PATCH-BUILD

- **MAJOR**: Breaking changes, architecture changes
- **MINOR**: New features, backward-compatible changes
- **PATCH**: Bug fixes, small improvements
- **BUILD**: Incremented on each build (0-65535)

## Firmware Targets

- **BASE**: Data acquisition and control unit
- **REMOTE**: User interface and control unit

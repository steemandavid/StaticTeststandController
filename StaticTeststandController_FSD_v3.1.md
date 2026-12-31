# Static Test Stand Data Logger: Functional Specification v3.1

**Date:** 2026-12-29
**Status:** v3.0 approved by the owner on 2026-12-28; schematic revision E approved on 2026-12-29
**Supersedes:** `StaticTeststandController_FSD_v2.0*.md`

## 1. Overview

### 1.1 Purpose

The ESP32 Rocket Launch Controller (RLC) fires the motor. This project becomes a stand-alone **data logger** that records the test. The logger has no control over ignition.

| Function | Unit |
|---|---|
| Arming, continuity check, siren, countdown, firing, abort | RLC remote + RLC base, unchanged except for a second DIN cable (§2.1) |
| Thrust, pressure, break wires, ignition time, logging, web page | Logger (this project) |

```
 RLC remote  ))) ESP-NOW (((  RLC base ---- igniter leads ----+---- igniter in motor
                                 |                            |
                          DIN socket (TRIG, ARM)        igniter tap (IGN)
                                 |                            |
                            optocouplers                 optocoupler
                                 +------------+---------------+
                                              |
        load cell, pressure transducer --> LOGGER --> SD card + internal flash
        break wires 1-4 ----------------->    |
                                      Wi-Fi --> web page on phone or laptop
```

### 1.2 Principles

1. **The logger can never cause or prevent ignition.** All RLC signals are inputs to the logger, through optocouplers.
2. **Never lose a burn.** When in doubt, keep recording. A fault during recording does not stop the channels that still work.
3. **Never show "ready" when it isn't.** The LED blinks and the page shows live data only while the firmware is running.
4. **Raw data is always saved,** so a calibration error can be corrected afterwards.

### 1.3 Out of scope

Firing, arming, igniter continuity, and any change to RLC hardware or firmware. The old REMOTE unit is retired; its buzzer can be reused. The logger's Wi-Fi page only shows and records; it cannot arm or fire.

### 1.4 Main changes from v2.0

| v2.0 | v3.0 | Reason |
|---|---|---|
| Own igniter circuit, 19 V supply | Removed | RLC does this |
| REMOTE unit, OLED and ESP-NOW | Web page over Wi-Fi | RLC does the firing; a phone or laptop shows more |
| SD card only | SD card and internal flash | Two copies of every test |
| ADC on GPIO 35-40 | Moved | GPIO 35-37 are used by the octal PSRAM on the N16R8 module |
| Load cell through an amplifier board | Direct to ADC | The amplifier clipped in the I400 test |
| 8 ADC channels at 1000 Hz | 2 fast channels + 1 slow slot; break wires on GPIO | ADC cannot switch channels fast enough (§3.2) |
| Burn end = within 5% of baseline | Threshold relative to peak, with minimum time | The baseline is near zero, so 5% of it is meaningless |
| Thrust in kg | Thrust in N, impulse in N·s | Standard motor units |
| Missing setting = HALT | Defaults, except calibration | One missing line should not cancel a test day |

## 2. Interface to the launch controller

Reference: RLC FSD §5.4.12, §7.5 and §9.14.

### 2.1 TRIG and ARM (5-pin DIN 180°)

| Pin | Signal | Meaning |
|---|---|---|
| 1 | TRIG+ | HIGH from 2 s before ignition until 3 s after the fire pulse (about 6 s) |
| 2 | COM- | RLC base ground, return for both optocoupler LEDs |
| 3 | ARM+ | 1 Hz pulses = base connected; 10 Hz = base armed |
| 4, 5 | - | Not connected |

- The logger gets its **own second cable** in the RLC base, with its own two 470 Ω resistors: from GPIO 39 (TRIG) and GPIO 41 (ARM), about 4.5 mA per line. The cable leaves the RLC base, is about 30 cm long and ends in a male DIN plug. It plugs straight into a female DIN socket on the logger board (Same Sky SDS-50J), through the back panel. The logger adds a PC817 LED per line with a reverse protection diode, and no extra series resistor.
- Logger side: 47 kΩ pull-up to 3.3 V. The signal is active LOW at the GPIO.
- ARM decoding matches the camera rig: **armed** = three consecutive periods of 70-130 ms; **connected** = rising edges 0.7-1.3 s apart; **lost** = no edge for 2.5 s.
- TRIG is accepted only while ARM decodes as armed.
- **Camera rig at the same time (required):** it keeps its existing socket and resistors. Because each unit has its own resistors, they do not share LED current, and one unit cannot load the other. Each GPIO then supplies about 9 mA. T-04 must pass, with each unit also tested alone and powered off.

### 2.2 Igniter tap (IGN)

This gives the exact moment voltage reaches the igniter. It is connected across the igniter leads of the RLC channel in use.

- In series: **510 Ω, 5.1 V zener (blocking), PC817 LED, 510 Ω**, one resistor in each leg, in the cable at the igniter-lead end of the tap. The zener, the optocoupler and the reverse diode across the LED are on the logger board, with a 10 kΩ pull-up to 3.3 V.
- **During the continuity check** the RLC puts at most 3.3 V on the igniter leads, through 3.3 kΩ. The tap needs more than 6 V to conduct, so it draws no meaningful current. The RLC reads the same with and without the tap: igniter present, absent or burned through.
- **During the fire pulse** the channel relay disconnects the continuity circuit and puts battery voltage on the leads. LED current is about 4 mA at 10.5 V (minimum arming voltage) and 6 mA at 12.6 V, negligible next to the igniter current.
- Arming alone does not trigger IGN, because the channel relay has not switched yet.
- With a resistor in each leg, a short in the tap cable cannot short the igniter leads.
- If the tap gives no signal, time zero is TRIG rising + 2.000 s.
- The earlier design without a zener was rejected: with no igniter connected, the continuity voltage could light the LED weakly and give a false IGN signal.
- T-05 confirms all of this on the real hardware.

## 3. Hardware

### 3.1 Components

| Part | Notes |
|---|---|
| ESP32-S3 N16R8 dev board with external antenna | Existing, already in use |
| ADS1256 24-bit ADC module | Existing ("AS1256" in older documents). 5 V supply, 3.3 V logic from its own regulator. AN0-AN7 are the row at the board edge; the inner row is ACOM = AGND |
| SD card module, SPI | Existing, bare 3.3 V board without regulator; FAT32 |
| DS3231MZ+ clock chip and CR2032 holder | On the carrier board, 3.3 V. Its 1 Hz output drives a red LED and GPIO 7; the firmware must enable that output |
| Buzzer | From the old REMOTE |
| Status LED | 5 mm RGB LED, common cathode (Luckylight LL-509RGBM2E-002, Gotron LED5RGB4), bent at the front edge of the carrier board. PWM on GPIO 3 (red), 46 (green), 45 (blue) |
| 3x PC817 | TRIG, ARM, IGN |
| Load cell | Existing 40 kg cell, connected directly to the ADC (§3.2.1) |
| Pressure transducer | Existing 0-160 bar, 4-20 mA (§3.2.2) |
| Thermocouple | Type K with **insulated** junction, one input, for the motor case. Optional per test. MAX31855K converter on the carrier board (§3.2.4) |
| Battery | 3S LiPo on XT30, separate from the RLC battery |
| 5 V supply | Existing LM2596HVS module (HW-732), set to 5.0 V |
| 24 V supply for the pressure loop | Joy-IT SBC-BuckBoost02 module, set to 24 V |
| Carrier board | Own PCB that holds the modules and all other parts (§3.6) |

The logger ground must not be connected to the RLC ground.

### 3.2 Analogue inputs

| ADC input | Signal | Gain | Rate |
|---|---|---|---|
| AIN0 / AIN1 | Load cell S+ / S-, differential, no external amplifier | 64 | 1000 Hz |
| AIN2 | Pressure transducer, 4-20 mA across 120 Ω 0.1% (0.48-2.40 V) | 1 | 1000 Hz |
| AIN3 | Load cell excitation, via 1:2 divider | 1 | Slow slot |
| AIN4-7 | Spare | - | - |

- When it switches channels, the ADS1256 manages about 3800 readings/s at the 15 kSPS setting (4374/s maximum at 30 kSPS). Eight channels at 1000 Hz would need 8000/s. The firmware uses **30 kSPS**: at 15 kSPS the commands between the readings would leave no time in the 1 ms frame. T-11 and T-12 must confirm this.
- Each 1 ms frame has three slots: thrust, pressure and one slow channel, so 3000 readings/s.
- Thrust and pressure in one frame are about 0.3 ms apart. This is accepted and noted in the file header.
- The slow slot normally reads the excitation. One time in four it reads S+ or S- against ground: with a connected bridge both are at half the excitation, with a loose wire they drift away. This detects a missing load cell without disturbing the measurement.
- Input buffer **on**, because at gain 64 the unbuffered input would load the bridge. This limits every input to 0-3 V, which all signals above respect.
- Filters: load cell 2.2 kΩ per leg + 100 nF C0G across the pair; pressure 1 kΩ + 470 nF. Both are about 340 Hz.

#### 3.2.1 Load cell

Single-point aluminium cell, 130 x 30 x 22 mm, 4x M6. Red = E+, black = E-, green = S+, white = S-, yellow = shield.

| Property | Value |
|---|---|
| Sensitivity | 2.0 mV/V |
| Output at rated load, 5 V excitation | 10 mV (ADC range at gain 64: ±78 mV) |
| Bridge resistance | 405 Ω in, 350 Ω out |
| Safe / ultimate overload | 120% / 150% of rated load |
| Rated load | **40 kg (392 N)**, type CZL-601, confirmed by the owner. Safe limit 48 kg (470 N), ultimate 60 kg (588 N) |

- Excitation is a clean 5 V. The datasheet recommends 9-12 V; 5 V gives less signal but stays within the ADC input range.
- The existing 4-20 mA load cell amplifier board is **not used**. In the I400 test it saturated at 7.42 V for 0.74 s and the peak was lost. A direct connection has no gain setting that can clip: the ADC range covers well beyond the ultimate load.
- The motor stands on the cell, so motor weight counts towards the rated load and is removed by the tare. The I400 is designed for 218 N peak (about 22 kg), but the 2025 test probably went well above that (§3.2.3). The owner keeps this cell; §4.6 describes the protection.

#### 3.2.2 Pressure transducer

The input takes any 2-wire 4-20 mA transmitter: red to loop supply, black to the 120 Ω resistor. The loop supply is 24 V from a buck-boost module, limited to 27 mA by an LM317L.

**The existing transducer is used for now (D-2), with known limits.** It is a 0-160 bar, 4-20 mA type from AliExpress (Vadias Electronic Store, €29.99). In the I400 log of 20 September 2025 its output changes only once every **99 ms**, so it updates at 10 Hz. The main burn lasted 1.3 s, which gives about 13 points. It also reached the top of its range (§3.2.3). It shows the general shape of the pressure curve, but not short peaks or the exact maximum. Thrust is not affected.

The logger still samples pressure at 1000 Hz, so a faster sensor can be fitted later without changes. Requirements for that sensor:

| Property | Requirement |
|---|---|
| Range | 0-250 bar |
| Output | 4-20 mA, 2-wire, **analogue** |
| Response time (10-90%) | 5 ms or less, stated in the datasheet |
| Accuracy | 0.5% of full scale or better |
| Thread | G1/4, to be checked against the motor's forward closure |

The `strandburner` project plans a 0-160 bar transducer. One 0-250 bar sensor could serve both projects.

#### 3.2.3 What the 2025 I400 test says about sensor ranges

The pressure signal was flat at 9.97 V for 0.3 s. Its zero was 1.90 V.

- For a shunt of 470-500 Ω, that corresponds to 20-21 mA, or **160 bar or more**. The design pressure is 70 bar.
- The signal still showed normal noise at the plateau, so the sensor was at its limit, not only the logger.
- The burn lasted 1.3 s instead of the predicted 2.1 s, which also points to high pressure.
- Integrating the pressure curve with the design nozzle values gives about 310 N·s, in line with the 396 N·s design figure. A much smaller pressure scale would not fit.
- Thrust scales with pressure, so the peak was probably around 500 N (51 kg). That exceeds the load cell's rated load and its safe limit.

This is an estimate: the channel was not calibrated and the shunt value has not been measured. Actions before the next firing:

1. Measure the shunt resistor on the old board.
2. Compare the transducer with the calibration gauge.
3. Check the load cell for a shifted zero and for linearity with known weights.
4. Review the motor's pressure margin (casing, circlips, closures). This is outside the logger project, but it affects everyone near the stand.

#### 3.2.4 Temperature

One type K thermocouple on the motor case. It is optional: tests without it work as before.

- MAX31855K with cold junction compensation, right next to the terminal so that both have the same temperature. A new value about every 0.1 s, resolution 0.25 °C.
- The junction must be **insulated** from the sheath and the stand. A grounded junction connects the logger ground to the stand; the converter then reports a short circuit.
- The converter detects an open or shorted sensor. **Connected** means: a valid reading without fault at the moment the recording starts. An open input means "no thermocouple" and gives no warning; a shorted one gives a warning.
- With a thermocouple connected, the recording continues until the cooling curve is in it (§4.5).

### 3.3 Break wires

Four digital inputs, wire to ground, 10 kΩ pull-up to 3.3 V, 1 kΩ series resistor and clamp diodes at the pin. LOW = intact, HIGH = broken.

- State is recorded in every 1 ms frame, the same rate as thrust and pressure.
- They do not go through the ADC: a break wire is only on or off, a digital input times the break to microseconds instead of 1 ms, and the ADC time is kept for thrust and pressure.
- The first break of each wire is also timestamped by interrupt.
- A wire may reconnect through hot gas or debris, so the number of transitions is counted.

### 3.4 Placement and cables

- The controller box and the RLC base stand next to each other, a few metres from the test stand, off the thrust axis and behind a shield, so that a CATO does not destroy it. No laptop is needed at the stand.
- People are at least 100 m away, further if the RSO requires it.
- A CATO may cut or short the sensor cables. A short or break in any cable must not reset the logger or stop the other channels: the load cell supply and the pressure loop each have their own current limit, and every input has a series resistor and clamp.
- Load cell: shielded cable, shield connected at the controller only. Pressure (4-20 mA) and break wires: any cable.
- Keep all sensor cables away from the igniter leads.
- The TRIG / ARM cable is specified for up to 1 m. A longer cable must be included in T-04.

### 3.5 Pin assignment

| GPIO | Function | GPIO | Function |
|---|---|---|---|
| 0 | BOOT button on the board: hold 10 s to reset the Wi-Fi settings | 14 | ADC RST |
| 1 | Battery voltage (ADC1) | 15 | ADC MOSI |
| 2 | Thermocouple converter CS | 16 | ADC SCLK |
| 4 | TRIG in | 17 | ADC MISO |
| 5 | ARM in | 18 | ADC CS |
| 6 | IGN in | 21 | ADC DRDY |
| 7 | 1 Hz from the clock | 39-42 | Break wires 1-4 |
| 8 | I2C SDA (RTC) | 47 | Buzzer |
| 9 | I2C SCL (RTC) | 48 | Built-in WS2812 on boards that have it: same colour as the status LED |
| 10 | SD CS | | |
| 11 | SD MOSI | | |
| 12 | SD CLK | | |
| 13 | SD MISO | 3, 46, 45 | Status LED red, green, blue |

- The ADC and SD card use separate SPI buses, so a slow card cannot delay sampling. The thermocouple converter shares SCLK and MISO with the ADC; the firmware reads it between two ADC frames, with the ADC deselected.
- 3, 45 and 46 are strapping pins, read at reset. The status LED (to ground) can only pull them low, which is what a normal start needs. Do not connect anything that pulls 45 or 46 high.
- Do not use: 19, 20 (USB), 26-37 (flash and PSRAM), 43, 44 (UART). GPIO 38 stays free because some boards have their RGB LED there; check which pin this board uses.

### 3.6 Carrier board and power

The schematic is `hardware/logger/logger.kicad_sch` (revision O), the board `hardware/logger/logger.kicad_pcb`. It is generated by `hardware/generate_schematic.py` and `hardware/circuit.py`. Module sizes are in `hardware/module_dimensions.md`.

- One PCB holds the modules. JLCPCB fits the small SMD parts; connectors, headers, electrolytic capacitors and buzzer are soldered by hand.
- Battery input: 2 A resettable fuse, toggle switch on the board (5 A at 28 V DC, E-Switch 100SP1T2B4M6QE, Farnell 4050978), P-MOSFET against reversed polarity, and a surge suppressor.
- The 5 V supply for the ADC (LM78M05) and the load cell excitation (L78L05) are separate linear regulators fed from the battery. They lose about 0.2 W but add no switching noise. Both sit beside the ADC module, with 10 uF and 100 nF at its 5 V pin.
- The input filters are under the analogue half of the ADC module, next to its input pins. The module's crystal and SPI pins are on the other side, towards the ESP32.
- The 3.3 V comes from the AMS1117 regulator on the ESP32 module (its 3V3 pins are the output) and also feeds the SD card, clock, thermocouple converter and logic inputs. Never connect a second 3.3 V supply. The ADC and load cell do not use it. Check on the bench: at least 3.2 V while Wi-Fi is on and the SD card writes.
- Heat of the linear regulators at 12.6 V, estimated: no heat sink needed, the board copper is enough. Measure U4 and the AMS1117 after 30 minutes with Wi-Fi on in the closed box: at most 85 °C on the case.

| Regulator | Load | Loss | Rise above the air in the box |
|---|---|---|---|
| LM78M05 (ADC, 7.6 V drop) | 30-50 mA (estimate, measure) | 0.3-0.45 W | 30-45 °C at 100 °C/W |
| L78L05 (load cell 405 Ω, 7.6 V drop) | 13 mA | 0.15 W | 25 °C at 160 °C/W |
| LM317L (24 V loop) | 4-20 mA | under 0.1 W | under 5 °C |
| LM317L with a shorted cable | 27 mA | 0.6 W | 30 °C at 51.5 °C/W |
| AMS1117 on the ESP32 module (1.7 V drop) | 150-250 mA average | 0.25-0.45 W | 25-40 °C at 90 °C/W, up to 65 °C at 150 °C/W |

- 52 test points (1.8 mm pad, 1.0 mm hole, 2.54 mm apart) in labelled groups, each with GND: supplies, sensors, ADC bus, SD card, clock, ESP32, RLC logic and break wires. None on the isolated side (RLC, igniter tap) and none behind the ADC filters. List: `hardware/testpoints.py`.
- The hand-soldered parts are ordered at Farnell (`hardware/fab/farnell_bom.csv`).
- Every SMD part has an LCSC number: `hardware/logger/logger_parts_lcsc.csv`, made by `hardware/lcsc_parts.py`, which also checks stock and price.
- Production files for JLCPCB: `hardware/fab/` (gerbers of the board and both panels, BOM and placement of the 86 SMD parts), made by `hardware/generate_fab.py`. JLCPCB fits the SMD parts on the front only.
- Set both power modules with a multimeter **before** connecting anything else. The BuckBoost02 needs its EN jumper fitted.
- The current limit of the LM2596HVS module probably does not work here, because IN- and OUT- are both connected to ground. The fuse and the limit in the chip itself protect the circuit.
- The red 1 Hz LED shows that the clock runs. It does **not** show that the firmware runs; the RGB LED does that (§4.1).
- Sensor, break wire and igniter tap cables use pluggable 5.08 mm terminals. The RLC cable uses a DIN socket on the board.
- Back panel, left to right seen from outside: load cell, pressure, break wires 1-4, temperature, igniter tap, RLC.
- Enclosure: **Hammond 1455T1601** (extruded aluminium, 165 x 51.5 x 160 mm), used at full length. The 159.2 x 159 mm board slides into the **second slot from below** and has no mounting holes; the outer 3.2 mm on both sides has no copper or parts.
- Front panel: battery, switch, status LED, 1 Hz LED, USB, SD card, antenna. Back panel: all sensors, break wires, RLC and igniter tap.
- Both panels are PCBs of 1.6 mm, black with white text, that replace the Hammond end plates: `hardware/panels/`. Opening heights are estimates; order the panels only after measuring the assembled board.
- Passive cooling: both panels have upright slots of 2 mm, a low row under the board (air in) and a high row (air out). The extrusion itself gets no openings. Water can enter through the slots: keep the box dry.

## 4. Behaviour

### 4.1 States

| State | Meaning | RGB LED |
|---|---|---|
| BOOT | Start hardware, load settings, run checks | White |
| NOT_READY | A required check fails | Red, slow blink |
| READY | Sampling into the pre-trigger buffer, waiting for the RLC | Green, 1 Hz blink |
| READY with warning | Can record, but something needs attention | Yellow, 1 Hz blink |
| RECORDING | Test in progress | Blue, fast blink |
| FINALIZING | Saving and checking files | Purple |
| CALIBRATE | Calibration from the web page | Cyan |

- READY is entered automatically when all required checks pass, so nobody can forget to enable the logger.
- CALIBRATE is only available while the RLC is not armed. If the RLC is armed during calibration, the logger leaves CALIBRATE and starts recording.
- The LED must **blink** to mean ready. An addressable LED keeps its last colour if the firmware stops, so a steady colour proves nothing.
- The built-in LED is for use **at the stand**. It is not readable from the firing point in daylight; there the web page shows the status (§5).

### 4.2 Checks

| Check | If it fails |
|---|---|
| ADC delivers 1000 frames/s | NOT_READY |
| Load cell connected, excitation 5 V ±5% | NOT_READY |
| SD card present, test write and read back succeeded, room for a full recording | NOT_READY, shown as **NO SD CARD** or **SD CARD FAULT** on the page, red LED, repeating buzzer alarm |
| Battery above the minimum | NOT_READY |
| Pressure loop current 3.6-4.5 mA (0 mA means a broken wire) | Warning |
| Thrust and pressure calibrated | Warning; raw data is recorded |
| Internal flash has room for a full recording | Warning; no second copy |
| Clock valid and set within the last 30 days | Warning |
| RLC cable connected and RLC base switched on (ARM pulses present) | NOT_READY |
| Break wires intact | Warning |
| Expected load within the load cell rating (§4.6) | Warning |

All warnings present at the start of a test are written to the log.

NOT_READY cannot stop the RLC from firing, because the logger has no influence on it. The LCO must not arm while the logger is NOT_READY. If the motor is fired anyway, the logger still records what it can to PSRAM and saves it to internal flash.

### 4.3 Starting a recording

- A circular buffer in PSRAM always holds the last 5 s of all samples.
- **Recording starts only when ARM decodes as armed.** It begins with the 5 s from the circular buffer and then runs without interruption.
- A rise in thrust or pressure above its start threshold for 20 ms, or a break wire breaking, is marked as an event with its exact time. Because recording runs from 5 s before arming, at least 5 s before any such event is always saved.
- Nothing starts a recording while the RLC is not armed: no sensor and no button on the page. Handling the motor or testing sensors therefore creates no files.
- Once started, losing the RLC cable does not stop the recording.
- Consequence: without a working RLC cable nothing is recorded. The cable is therefore a required check (§4.2).

### 4.4 Time zero

Time zero is, in order of preference: IGN rising edge, TRIG rising + 2.000 s, or the first event (thrust, pressure or break wire). The log states which one was used. IGN must last at least 3 ms. If TRIG stays on for more than 2.5 s without IGN, the motor counts as fired: an aborted countdown drops TRIG before ignition.

### 4.5 Ending a recording

The I400 test of September 2025 came up to pressure 3-4 s after the igniter fired, with a chuff and a pause of about 1.5 s. TRIG has already dropped by then. **TRIG falling therefore never ends a recording.**

End detection is deliberately lenient: recording too long costs nothing, stopping too early loses data.

**Burnout** is detected when thrust **and** pressure have both fallen below `end_level_pct` (10%) of their peak above baseline, or below the start threshold if that is higher.

**The recording ends only when all of these are true** (and never while the RLC is armed or TRIG is on, except at the 15 min limit or with *Stop recording*):

- at least `min_record_s` (60 s) since time zero
- at least `post_burn_s` (**20 s**) since the last detected burnout
- during those 20 s nothing happened: no rise above the burnout level, no break-wire change, and thrust and pressure each changed by less than `end_stable_pct` (3%) of their peak (at least 2 N and 0.5 bar with the default thresholds)
- with a thermocouple connected: the cooling curve has been recorded (see below)

Any new activity, such as a second burn after a chuff, restarts the 20 s.

**Cooling curve.** The case often reaches its highest temperature well after burnout. The logger keeps recording while the temperature rises, and then for the same time again:

- *Rise time* = from time zero to the highest temperature so far. The condition is met when the time since that highest temperature is at least the rise time. Example: peak at 90 s, so record until at least 180 s.
- A new maximum counts only if it is at least 0.5 °C above the previous one, so noise does not extend the recording. A real new maximum restarts the wait.
- It applies only if the temperature rose at least 5 °C above its value at time zero. Otherwise the other conditions decide.
- If the thermocouple comes loose or shorts during the test, this condition is dropped and the fault is logged.
- The limits below also apply here: SD card only after 300 s, stop at 15 min.

| Situation | Behaviour |
|---|---|
| Fired, but no burn seen (misfire or slow ignition) | Keep recording for the full `max_record_s` |
| Countdown aborted (TRIG seen, no IGN, no events) | Stop after `min_record_s`; mark `ABORTED` |
| Disarmed before the countdown (no TRIG, no events) | Stop after 20 s; mark `ABORTED` |
| RLC cable lost after arming, no events | Keep recording for `max_record_s`: the motor may still be fired |
| Events (for example a break wire) but no burn and no TRIG | Stop `min_record_s` after time zero, and at least `post_burn_s` after the last event |
| Memory full and no working SD card | Stop: nothing more can be stored |
| RLC armed again while the previous test is being saved | A test with a good SD copy skips the rest of its saving; the new recording still contains the 5 s before arming |
| `max_record_s` (300 s) reached, still activity or cooling curve not complete | Continue on SD card only until the end conditions are met, at most 15 min |
| *Stop recording* on the page | Stops after confirmation |

Returning to the baseline is not required: in the I400 test the thrust signal settled about 6% of its range above the starting value. The baseline is the average of the 5 s before the start. For thrust it is also the zero of that test, so a forgotten tare does not spoil the results; the log contains the value.

### 4.6 Load cell protection

The 40 kg cell is kept, and a repeat of the 2025 test could overload it (§3.2.3).

- Before a test, the page adds the measured motor weight to the expected peak thrust entered by the user. It warns above 392 N and shows a red warning above 470 N.
- The log marks samples above 392 N as over range. Samples above that limit are still recorded, but their accuracy is not guaranteed.
- If the peak exceeded 470 N, the logger warns until the load cell has been checked with weights again.

### 4.7 Sounds

One beep on entering READY, a repeating double beep when READY is lost, one long beep when the recording is safely saved.

### 4.8 Faults while recording

| Fault | Response |
|---|---|
| SD card fails or is removed | Continue and warn on the page; the full recording stays in PSRAM and is saved to internal flash. Retry the card |
| ADC stops responding | Reset it and continue; mark the gap |
| RLC cable or Wi-Fi lost | Ignore |
| Battery low | Continue |
| Firmware crash or power loss | Data on the SD card survives, at most 1 s lost. After restart, start a new recording if the RLC is still armed |

## 5. Web page

### 5.1 Principle

The logger has no display. Phone, tablet or laptop connect over Wi-Fi to a page served by the logger. It follows the SkyBean Nano ground station: a status bar that is always visible, numbered tabs in the order of a test day, a GO / NO-GO list, live charts, and dark and sunlight screens.

- One self-contained HTML file, no internet needed. It can also be opened from a laptop's disk.
- Commands go over HTTP, live data over one WebSocket, as in SkyBean.
- Usable on a phone.
- **The page has no arm or fire function** and nothing that looks like one. Firing is only possible on the RLC.

### 5.2 Status bar

State, RLC status (not connected / connected / ARMED), age of the live data, battery, storage, clock. Data older than 3 s turns grey and shows its age, and the state then reads *unknown*, never the last known state.

### 5.3 Tabs

| Tab | Content |
|---|---|
| **1 Prepare** | Test name, motor, propellant mass, expected peak thrust, notes; GO / NO-GO list with every check from §4.2; tare |
| **2 Live** | Large thrust and pressure values with peaks, time since ignition, break wires, TRIG / ARM / IGN, events, scrolling charts |
| **3 Results** | Thrust and pressure curves of a chosen test, results (§6.4), events, comparison with an earlier test, CSV download |
| **4 Calibration** | Guided calibration for thrust and pressure (§7) |
| **5 Logs** | All tests on both storages, with saved / missing copy status; download, delete |
| **6 Settings** | Settings, Wi-Fi, clock, restart, version |

- The page switches to *Live* when recording starts and to *Results* when the files are saved.
- Test details can also be added or corrected after the test. Measured data cannot be changed.

### 5.4 Live data

- 10 updates per second. Each update has the average, minimum and maximum since the previous one, so short peaks are not missed.
- The charts are for viewing. The logger's own recording is always the full 1000 Hz and does not depend on Wi-Fi.
- **Copy on the phone or laptop:** during a recording the logger also sends every raw sample (16 kB/s). The page stores them in the browser as they arrive and offers the complete file after the test.
- Missing parts are requested again after the recording. A checksum shows whether the copy is complete. An incomplete copy is kept and marked.
- A phone may pause the page when its screen turns off, so a laptop that stays awake is preferred for this copy. One device receives raw data; others can watch the charts.
- After a lost connection the page reconnects by itself and loads the missing part once the recording has ended.

### 5.5 Access

- Reading is open to anyone on the network. Commands that change something need a login, using the Wi-Fi password, as in SkyBean.
- During RECORDING only *Stop recording* is accepted. While the RLC is armed, downloads, deletes, settings and calibration are refused.

### 5.6 Wi-Fi

| Situation | Behaviour |
|---|---|
| In the field | Own access point `TestStand-XXXX`, address `192.168.4.1` or `teststand.local` |
| Known network in range | Also joins that network (up to 3 stored networks), for the page and for time |

- The access point uses **channel 6**. The RLC uses channel 11 and the camera rig channel 1.
- The logger searches for known networks at power-up and on request from the page. It does **not** search repeatedly, because that interrupts the access point and occupies other channels.
- If a joined network is on another channel, the access point has to follow it. The page then warns when an RLC is connected. All searching and joining stops while the RLC is armed.
- Wi-Fi stays on during a test. This requires tests T-12 (no extra noise in the measurement) and T-37 (no loss of RLC range) to pass. If either fails, Wi-Fi is switched off from arming until the recording is saved.
- People are 100 m or more from the stand. A board with a built-in antenna is unlikely to cover that reliably, so the logger uses an **ESP32-S3 N16R8 with external antenna** (WROOM-1U module), with the antenna raised above the ground and in line of sight. This is the approach used on the RLC.
- The phone or laptop is the weaker side of the link. If T-38 fails, use a laptop with an external USB Wi-Fi adapter and antenna.
- Without a link the test can still be recorded, but the LCO cannot see the status. The RSO's LED check when leaving the stand is then the last confirmation.

## 6. Data

### 6.1 Storage

A working SD card is required. The other copies protect against the card failing during or after the test, without a laptop at the stand.

| Place | When | Protects against |
|---|---|---|
| PSRAM (memory) | During the test, complete recording | SD card failing or losing contact during the burn |
| SD card | During the test, flushed at least once per second | Crash and power loss; main archive |
| Internal flash | Right after the test, **from PSRAM, not from the SD card** | SD card failing, corrupted or lost at any moment |
| Phone or laptop | During the test, over Wi-Fi (§5.4) | Loss of the logger itself; only as good as the Wi-Fi link |

- The internal copy does not depend on the card at all. The SD file is then compared with it, and rewritten if it is damaged and the card still works.
- Internal flash is not written during the burn. Writing it briefly blocks the processor, which could cause lost samples.
- If the SD card **and** the power or firmware fail in the same test before the internal save finishes, the copy on the phone or laptop remains, up to the last sample received.
- Size: 16 bytes per 1 ms frame, or 16 kB/s. A 75 s test is 1.2 MB, a 300 s recording 4.8 MB.
- Internal flash has about 12 MB for tests: roughly 10 normal tests, or 2 of maximum length.
- When internal flash is full, the oldest test whose SD copy was verified after recording is removed. A test without a verified SD copy is never removed automatically.
- The page can restore a test from internal flash to a new SD card, or download it directly.

### 6.2 Files

One folder per test, named after its local start time, for example `/2026-12-28_14-30-15/`:

| File | Content |
|---|---|
| `data.bin` | Raw samples, with header and checksums |
| `test.json` | Test details, start time, time source, settings, calibration, warnings, events, results |
| `data.csv` | On SD only, created after the test. The page can also create it from either storage |

If the clock is invalid, the folder is named `/TEST_0001/` and so on. The page can add the correct date afterwards; the log then states that the time was entered by hand.

### 6.3 CSV

```csv
# start: 2026-12-28T14:30:15+01:00
# clock: RTC, last set by NTP 2026-12-27T19:02:11+01:00
# time_zero: IGN
time_s,thrust_N,pressure_bar,temp_C,thrust_raw,pressure_raw,bw,trig,ign,flags
-5.000,0.02,0.01,18.25,83112,41877,0000,0,0,0
0.000,0.03,0.01,18.25,83120,41880,0000,1,1,0
```

- `bw`: one digit per break wire, 1 = broken
- `flags`: 1 = samples lost before this row, 2 = thrust over range, 4 = pressure at sensor limit (20 mA or more), 8 = ADC reset, 16 = thermocouple fault
- `temp_C`: last reading, renewed about 10 times per second; empty without a thermocouple

### 6.4 Results

Peak and average thrust, total impulse (from time zero to the end of the burn), motor class, specific impulse (if propellant mass is entered), peak and average pressure, ignition delay (time zero to 10% of peak thrust), burn time (10% to 10% of peak), break-wire times, highest case temperature and its time (if measured), lost samples, lowest battery voltage, and the reason the recording ended.

- If thrust or pressure reached a limit, the results that depend on it are shown as "at least" values.
- With the present pressure transducer, pressure results carry the note *sensor updates every 0.1 s; short peaks may be missing*.

### 6.5 Clock

| Source | Use |
|---|---|
| Laptop or phone | Each time the page connects and is logged in, it sets the logger's clock automatically if the difference is over 1 s |
| NTP | Whenever the logger itself joins a network with internet: at once, then every hour. If NTP succeeded in the last 24 h, the laptop does not override it |
| RTC with battery | At power-up, and in the field |

Every successful sync also sets the RTC. A web page cannot tell whether the laptop's own clock was synchronised, so the laptop must have been online recently. The log records which source was used.

- The RTC stores UTC. Local time follows the `timezone` setting (Belgium by default, with automatic summer time), and logs include the UTC offset.
- The RTC is written exactly on a second change, and read the same way, because it only stores whole seconds.
- The clock is never changed from arming until the recording is saved. Time within a recording comes from the processor's own timer.
- Every log records the clock source and when it was last set.
- **Accuracy:** the DS3231MZ+ drifts at most about 3 s per week.

### 6.6 Settings

Stored in internal flash as `settings.json`, with the previous version kept. They can be exported and imported on the page. Passwords are never included in exports, logs or the repository.

| Key | Default |
|---|---|
| `thrust_zero`, `thrust_scale`, `pressure_zero`, `pressure_scale` | none (set by calibration) |
| `thrust_start_n` / `pressure_start_bar` | 20 / 5 |
| `min_record_s` / `max_record_s` | 60 / 300 |
| `end_level_pct` / `end_stable_pct` / `post_burn_s` | 10 / 3 / 20 |
| `load_cell_rated_n` / `load_cell_safe_n` | 392 / 470 |
| `pressure_range_bar` | 160 |
| `battery_min_v` | 10.5 |
| `timezone` | Belgium |
| Wi-Fi access point name and password, up to 3 known networks | Name `TestStand-XXXX`, random password made at the first start. Kept apart from `settings.json`. Shown on the USB console with the command `wifi` |

## 7. Calibration

Guided on the *Calibration* tab. Each step shows the live raw value and whether it is stable.

- **Thrust:** record zero, then at least three known weights (the gym weights), up to 40 kg in total. The page fits a line and shows the error of each point. Force (N) = mass (kg) × 9.81.
- **Pressure:** record zero at atmospheric pressure, then at least two known pressures, using a hydrostatic source with the analogue calibration gauge over as much of the range as possible. A shortcut without a pressure source uses the nominal 4 mA = 0 bar, 20 mA = 160 bar; the log then says *nominal, not calibrated*.
- **Tare:** resets the thrust zero only, on the *Prepare* tab, with the motor in place.
- Every calibration is kept with its date and points. The one in use is copied into each log, and raw values allow recalculation later.

## 8. Firmware

ESP-IDF 5.4, single build target. Written on 2026-12-31 and tested on a PC and in an emulator, not yet on hardware: see `IMPLEMENTATION_STATUS.md`.

| Task | Core | Priority | Work |
|---|---|---|---|
| `adc_task` | 1 | Highest | Sample on DRDY, build 1 ms frames |
| `logic_task` | 0 | High | RLC decoding, states, start and end detection |
| `sd_task` | 0 | Medium | Write frames to SD |
| `web_task`, Wi-Fi | 0 | Low | Page, live data, downloads, NTP |
| `ui_task` | 0 | Low | LED, buzzer |

Core 1 is reserved for sampling. Firmware is updated over USB only.

### 8.1 Existing code

| Source | Use |
|---|---|
| SkyBean `bean_webui`, `bean_context`, `tools/groundstation.html` | Example for the page layout, login and connection; the code itself is new |
| This project: version script | Kept |
| This project: `rgb_led`, `buzzer`, `test_protocol` | Replaced by `indicator.c` and a small USB console |
| This project: `state_machine`, `shared_queues`, `safety`, `config.h`, `battery_monitor` | Replace |
| This project: `igniter`, `esp_now_protocol`, `ping_monitor`, `cmd_dispatch`, `button_led`, `input_handler`, `display_ssd1306`, `remote_main` | Remove |
| This project: `adc_as1256`, `sd_logger`, `rtc_ds1307`, `settings` | Empty stubs; write from scratch |

Logic without hardware calls (ARM decoder, start and end detection, results, settings) is tested on a PC.

## 9. Development phases

| Phase | Content | Done when |
|---|---|---|
| 0. Bench checks | RLC socket, sensors, pins | T-01 to T-06 recorded |
| 1. Sampling | Clean up, new pin map, ADC, break wires | T-10, T-11 pass |
| 2. Recording | PSRAM, SD, internal flash, clock, results | T-20 to T-23, T-25 to T-28 pass |
| 3. Wi-Fi and page | Access point, NTP, *Prepare*, *Live*, *Logs*, *Settings* | T-12, T-41 to T-44, T-46 pass |
| 4. Trigger | RLC inputs, start and end logic, LED | T-30 to T-39, T-45, T-47 pass |
| 5. Calibration and results | *Calibration*, *Results* | T-40, T-24 pass |
| 6. Field | Dry run, then a live motor | T-50, T-51 pass |

## 10. Tests

| ID | Test | Pass |
|---|---|---|
| T-01 | RLC DIN socket: continuity of GPIO 39 and 41 to pins 1 and 3 | Correct pins, no shorts |
| T-02 | RLC tests T-C01 to T-C08 | As in the RLC FSD |
| T-03 | Resistance between logger ground and RLC ground, everything connected | Open circuit |
| T-04 | Logger on the second cable and camera rig on its own socket, full sequence; repeat with either unit unplugged and powered off | The connected units decode ARM and TRIG correctly every time |
| T-05 | IGN tap fitted: RLC continuity with igniter, without igniter, and after firing | Same bands as without the tap; IGN stays off in all three cases and during arming, and switches on only during the fire pulse |
| T-06 | Load cell: zero, then weights up to 40 kg and back down | Linear and repeatable within 0.5% |
| T-10 | Known voltages on the load cell and pressure inputs | Error under 0.1% of full scale after calibration |
| T-11 | 10 min sampling, sample rate against a reference | 1000 Hz ±0.1%, no lost frames |
| T-12 | Noise on thrust and pressure with Wi-Fi off, and with two pages open | No measurable difference |
| T-20 | 300 s recording with two pages open | No lost samples |
| T-21 | Remove the SD card during recording | Complete recording in internal flash, clear warning on the page |
| T-28 | Start without an SD card, with a full card and with a write-protected or faulty card | NOT_READY with the correct message |
| T-22 | Remove power during recording | File on SD readable, at most 1 s lost |
| T-23 | Damaged `settings.json` | Previous version used, warning shown |
| T-24 | Results against a spreadsheet calculation from the same CSV | Within 0.5% |
| T-25 | Internal flash full | Only tests whose SD copy was verified are removed |
| T-26 | Set by NTP and by laptop, power off for 24 h, power on without network | Time correct within 2 s |
| T-27 | Compare the SD and internal copies | Identical |
| T-30 | Full RLC sequence with inert igniter | Records from arming; time zero from IGN |
| T-31 | Arm, then disarm; and abort during the countdown | Marked `ABORTED`, logger returns to READY |
| T-32 | Replay: chuff, 1.5 s pause, main burn at +4 s | One recording with the whole burn |
| T-33 | Replay: 26 s burn, 100 s burn, slow tail-off, and a second burn 15 s after burnout | Not cut off; at least 20 s after the last activity |
| T-48 | Thermocouple connected: warm it for 90 s after time zero, then let it cool. Repeat without thermocouple, and pull it out during a recording | Records until at least 180 s; without it the normal end; pulled out: fault logged, normal end |
| T-34 | RLC not armed: apply thrust, pressure and break a wire | No recording |
| T-39 | RLC armed: unplug the RLC cable, then apply thrust | Recording continues; at least 5 s before the rise is saved |
| T-45 | During a recording: cut and short each sensor cable in turn | No reset; other channels continue |
| T-46 | Copy on the laptop, with Wi-Fi interrupted once | Identical to the SD file |
| T-47 | Misfire: fire sequence without any thrust | Records the full 300 s |
| T-35 | Stop the firmware on purpose | LED stops blinking; page shows *unknown* within 3 s |
| T-36 | Power the logger off or crash it during an RLC sequence | RLC behaves normally |
| T-37 | RLC signal strength and lost messages at the firing distance, logger Wi-Fi off and on with a page open | No meaningful difference |
| T-38 | Page at 100 m and at the largest planned distance, logger at the stand | Live data without gaps over 3 s |
| T-40 | Calibrate, then check with a weight not used for calibration | Within 1% |
| T-41 | Switch on at home, then in the field | NTP sets the RTC; access point works on channel 6 |
| T-42 | Commands without login; commands and downloads while armed | Refused |
| T-43 | Wi-Fi interrupted during recording | Recording unaffected; page recovers and shows the whole test |
| T-44 | Page on a phone and a laptop, dark and sunlight screens | Readable and usable |
| T-50 | Full dry run at the stand with inert igniter | Complete and correct recording |
| T-51 | Live motor, with a check weight measured before and after | Complete recording on all copies; check weight within 1% both times. The USB-6009 logger cannot run in parallel, because the load cell can only feed one device |

## 11. Test-day procedure

This adds to the RLC Operations Manual §5.9 and does not replace it.

1. **At home:** switch on the logger within range of the home network, or connect the laptop, and check that the clock was set.
2. **At the stand, before fitting the igniter:** switch on, connect to `TestStand-XXXX`, fill in *Prepare*, place the motor, tare, and check that the list says GO.
3. Route sensor cables away from the igniter leads.
4. The RSO fits the igniter **last** and checks that the LED blinks green before leaving the stand.
5. At the firing point, the LCO checks on the page that the logger is READY, then follows the RLC procedure.
6. If the page shows a problem or no connection before arming, stop and decide with the RSO whether to continue. Nobody returns to the stand until the RLC procedure makes it safe.
7. After arming, the page must show RECORDING before the fire button is pressed. The RLC disarms itself after 10 s.
8. After the burn, wait for the RSO's all-clear before approaching. Results can be viewed over Wi-Fi in the meantime.

## 12. Decisions and open items

### 12.1 Decided by the owner (2026-12-28)

| ID | Decision |
|---|---|
| D-1 | Keep the 40 kg load cell. Consequence: §4.6 |
| D-2 | Keep the existing pressure transducer for now. Consequence: 10 readings/s and a 160 bar limit |
| D-3 | Status on an RGB LED at the front panel, and on the web page |
| D-4 | Igniter tap included |
| D-5 | Store on internal flash **and** SD card |
| D-6 | 4 break wires |
| D-7 | Separate 3S LiPo |
| D-8 | No OLED; web page over Wi-Fi in the style of the SkyBean ground station |
| D-9 | DS3231 clock; set by NTP or by the laptop through the page |
| D-11 | Wi-Fi stays on during the burn, if T-12 and T-37 pass |
| D-12 | No test without a working SD card; clear error |
| D-13 | Firmware updates over USB only |
| D-10 | Second copy in internal flash from PSRAM, third copy on the phone or laptop; no second SD card |
| D-14 | Controller box and RLC base next to each other, a few metres from the stand; people at 100 m or more |
| D-15 | Recording starts only when the RLC is armed, including 5 s before |
| D-16 | At least 20 s recorded after burnout |
| D-17 | ESP32-S3 board with external antenna; already in use |
| D-18 | Own second cable in the RLC base instead of a Y-cable (2026-12-29) |
| D-19 | Carrier PCB for the existing modules, not everything on one PCB (2026-12-29) |
| D-20 | DS3231 chip and battery on the carrier board; red 1 Hz LED (2026-12-29) |
| D-21 | LM2596HVS module for 5 V, BuckBoost02 for 24 V (2026-12-29) |
| D-22 | Hammond 1455T1601 enclosure, all connections on the front and back panel (proposed 2026-12-29) |
| D-23 | Front and back panel made as PCBs; female DIN socket for the RLC cable on the board; no separate lamp (2026-12-29) |
| D-24 | Own battery for the logger, not shared with the RLC base (2026-12-29) |
| D-25 | Power switch soldered on the board; status and clock LED 44 mm apart so that their light does not mix (2026-12-30) |
| D-26 | Shorter box: Hammond extrusion sawn from 160 to 120 mm, board 159.2 x 119 mm (2026-12-30) |
| D-27 | All parts on the board come from LCSC: Kefa KF2EDGR-5.08 terminals, and load cell filter 2.2 kΩ + 100 nF C0G because 220 nF C0G is not in stock; same 340 Hz (2026-12-30) |
| D-28 | Hand-soldered parts from Farnell instead of LCSC. Board revision M fits them: E-Switch 100SP1T2B4M6QE power switch, Keystone 103 battery holder, Phoenix MSTBA/MSTB 5.08 terminals; replaces the Kefa terminals of D-27 (2026-12-30) |
| D-29 | One type K thermocouple input (MAX31855K, GPIO 2) for the case temperature, on a normal screw terminal; connector order on the back panel changed. Board revision N (2026-12-31) |
| D-30 | With a thermocouple connected: record until the case temperature peaks, then for the same time again. Without one, the end conditions do not change (2026-12-31) |
| D-31 | Full-length enclosure, no sawing: board 159.2 x 159 mm; replaces D-26 (2026-12-31) |
| D-32 | 3.3 V stays from the ESP32 module, no separate regulator; RST of the clock chip stays unconnected (2026-12-31) |
| D-33 | Board revision O after a review: capacitors at the ADC and SD card, input filters under the ADC module, 100 kΩ pull-down on the buzzer transistor, 52 test points (2026-12-31) |
| D-34 | Cooling slots in the front and back panel only, not in the extrusion (2026-12-31) |
| D-35 | Status LED is a plain 5 mm RGB LED soldered on the board, on three GPIOs; replaces the side-looking addressable LED, which JLCPCB only fits with its dearer Standard assembly (2026-12-31) |

### 12.2 Still to decide

Nothing.

### 12.3 To verify on the bench

| ID | Question | Assumed for now |
|---|---|---|
| O-1 | Was the 40 kg load cell damaged in the 2025 test? | Unknown; T-06 before use |
| O-2 | Shunt value on the old board, to confirm §3.2.3 | 470-500 Ω |
| O-3 | Do the logger and the camera rig work reliably at the same time? | Yes; to be proven by T-04 |
| O-7 | Does the ESP32 board in use have 16 MB flash and 8 MB PSRAM (N16R8)? | Yes; read it out over USB |
| O-4 | Does the ADS1256 module use 3.3 V logic? | Yes; measure before connecting |
| O-5 | Do the igniters fire reliably from the RLC's 3S battery? | Yes; the I400 igniter tests were fired with the RLC |
| O-6 | RLC hardening and field testing are not finished | Must be accepted by the owner and RSO before T-51 |

## Revision history

| Version | Date | Change |
|---|---|---|
| 2.0 | 2026-02-03 | Two-unit controller with its own igniter circuit |
| 3.0 | 2026-12-28 | Data logger only; firing moved to the RLC. Web page, SD card with extra copies, NTP clock, lenient end detection. Approved |
| 3.1 | 2026-12-29 | Hardware chosen, schematic revision O, one thermocouple input, Hammond 1455T1601 enclosure: carrier board, power supplies, DS3231 chip, 1 Hz LED on GPIO 7, second RLC cable instead of a Y-cable |

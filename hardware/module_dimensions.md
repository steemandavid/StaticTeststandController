# Module dimensions

Estimated from the scale-card photos of 2026-12-29 (`Module photos/`), corrected with the
2.54 mm pin spacing on each board. Accuracy about 0.5 mm.
**Paper print of 2026-12-30 (printed at 101 %): ESP32, ADS1256, microSD and the LM2596HVS outline fit. LM2596HVS holes corrected afterwards and checked; BUCKBOOST02 holes fit too.**

| Module | Outline (mm) | Connections | Mounting holes |
|---|---|---|---|
| LM2596HVS (HW-732) | 48 x 24 | 4 corner pads, not on a rectangle. Hole centre to short edge / long edge: IN+ 2.25 / 2.2, IN- 1.7 / 1.7, OUT+ 2.1 / 2.05, OUT- 2.1 / 2.1. Holes ca. 2.4 (IN- 2.2). Seen from the top, IN+ and OUT+ share the long edge with the potentiometers | uses the corner pads |
| ADS1256 | 58.7 x 34.6 | 1x8 and 2x8 headers, 2.54 pitch; 1x8 row to ACOM row ca. 50.2; ACOM to AIN row 2.54 (AIN at the board edge) | 4, centres ca. 53.5 x 29.5 |
| microSD | 17.8 x 17.5 | 1x6, 2.54 pitch, along one edge. **The owner moves the pins to the underside**, so the module sits card slot up | 2, dia. 2.4, 14.7 apart, ca. 3.3 from the pin row |
| ESP32-S3 | 56.5 x 28, plus 6 antenna end and 1.2 USB end | 2 x 22, 2.54 pitch, **rows 25.4 apart** (measured against the pin pitch in both photos) | none |
| BUCKBOOST02 | 48 x 26 x 13 (datasheet) | 4 corner pads with ca. 1 mm holes, centres 41.9 x 20.7 apart | 2, dia. ca. 3.1, diagonal: next to IN+ and next to OUT-, 29.8 x 19.8 apart |

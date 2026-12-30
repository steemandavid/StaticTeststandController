# Shopping list

## Gotron
- [ ] 1x Joy-IT BuckBoost02 converter, ref. BUCKBOOST02 (second one; the first is used in another build)
- [ ] 1x DIN plug, 5-pin 180°, male, for the 30 cm cable from the RLC base

## Other
- [ ] 1x CR2032 battery (non-rechargeable) for the clock; JLCPCB sells only the holder
- [ ] 2x 470 Ω resistor, for the second cable in the RLC base
- [ ] 1x 2x8 pin header, 2.54 mm, for the ADS1256 module
- [ ] 1x Hammond 1455T1601 enclosure, plain aluminium; saw the extrusion to 120 mm. Farnell 1511218 (black: 1511219), RS 7733016, TME HM-1455T1601. Not the 1455ZT or 1455U types
- [ ] 1x antenna lead from the ESP32 board to an SMA panel socket (only if the present one has no panel socket)

## JLCPCB / LCSC
All parts on the board, the female headers for the modules, the cable plugs and the 510 Ω resistors for the igniter cable: see `logger/logger_parts_lcsc.csv` (LCSC numbers, stock and price of 2026-12-30). Run `lcsc_parts.py` again before ordering. Low stock: DIN socket SDS-50J (C6216157, 236) and switch (C1788489, 729).

# Shopping list

## Gotron
- [ ] 1x Joy-IT BuckBoost02 converter, ref. BUCKBOOST02 (second one; the first is used in another build)
- [ ] 1x DIN plug, 5-pin 180°, male, for the 30 cm cable from the RLC base

## Other
- [ ] 1x antenna lead from the ESP32 board to an SMA panel socket (only if the present one has no panel socket)

- [ ] 1x type K thermocouple with **insulated** junction, bare wires. For the motor case: glass fibre wire is enough, but check that the tip is insulated from metal

## Farnell
Everything we solder ourselves, plus the sockets for the modules, cable plugs, cable resistors, CR2032 battery and enclosure: see `fab/farnell_bom.csv` (order codes from search results of 2026-12-30; check stock and price in the basket). Choose one of the two enclosures (plain or black). Use the Phoenix plugs with the Phoenix headers.

## JLCPCB
- [ ] The board (revision N) with the 82 SMD parts: files in `fab/`

LCSC numbers, stock and prices of the SMD parts (2026-12-31): `logger/logger_parts_lcsc.csv`. Run `lcsc_parts.py` again before ordering.

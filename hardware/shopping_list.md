# Shopping list

## Gotron
- [ ] 1x Joy-IT BuckBoost02 converter, ref. BUCKBOOST02 (second one; the first is used in another build)
- [ ] 1x DIN plug, 5-pin 180°, male, for the 30 cm cable from the RLC base

- [ ] 2x RGB LED 5 mm, common cathode, ref. LED5RGB4 (1 needed, D16)

## Other
- [ ] 1x antenna lead from the ESP32 board to an SMA panel socket (only if the present one has no panel socket)

- [ ] 1x type K thermocouple with **insulated** junction, bare wires. For the motor case: glass fibre wire is enough, but check that the tip is insulated from metal

## Farnell
Everything we solder ourselves, plus the sockets for the modules, cable plugs, cable resistors, CR2032 battery and enclosure: see `fab/farnell_bom.csv` (order codes from search results of 2026-12-30; check stock and price in the basket). Choose one of the two enclosures (plain or black). Use the Phoenix plugs with the Phoenix headers.

## JLCPCB
Three separate orders, all 2 layers, FR-4, 1.6 mm, 1 oz:
- [ ] The board (revision O, 159.2 x 159 mm): `fab/logger_gerbers.zip`, 5 pieces, PCB assembly of the **top** side with `fab/logger_bom_jlcpcb.csv` and `fab/logger_cpl_jlcpcb.csv` (86 SMD parts), 2 pieces, Economic, board green or black. Check U3, U4, U5, U13 and Q1 in the placement preview
- [ ] Front panel, 164.8 x 50.9 mm: `fab/front_panel_gerbers.zip`, black, white text, no assembly
- [ ] Back panel, same size and options: `fab/back_panel_gerbers.zip`

Order the panels only after measuring the assembled board: the heights of the openings are estimates.

LCSC numbers, stock and prices of the SMD parts (2026-12-31): `logger/logger_parts_lcsc.csv`. Run `lcsc_parts.py` again before ordering.

#!/bin/bash
# PCB review files. Run after generate_pcb.py place, freerouting and generate_pcb.py finish.
set -e
cd "$(dirname "$0")/logger"
T=$(mktemp -d)
kicad-cli pcb drc --severity-all --schematic-parity -o drc.rpt logger.kicad_pcb
for s in F B; do
  kicad-cli pcb export pdf --mode-single -l $s.Cu,$s.Mask,$s.Silkscreen,Edge.Cuts -o $T/$s.pdf logger.kicad_pcb >/dev/null
  pdftoppm -r 300 -png -singlefile $T/$s.pdf $T/$s; convert $T/$s.png -trim +repage $T/$s.png
done
mv $T/F.png logger_pcb_front_copper.png; mv $T/B.png logger_pcb_back_copper.png
kicad-cli pcb render --side top -w 2200 --height 1700 --zoom .95 -o logger_pcb_3d.png logger.kicad_pcb >/dev/null
# 1:1 paper print, moved 30 mm away from the paper edge
kicad-cli pcb export pdf --mode-single --black-and-white -l F.Mask,F.Silkscreen,Edge.Cuts -o $T/p.pdf logger.kicad_pcb >/dev/null
gs -q -o logger_print_1to1.pdf -sDEVICE=pdfwrite -c "<</BeginPage {pop 85 -85 translate}>> setpagedevice" -f $T/p.pdf
rm -r $T

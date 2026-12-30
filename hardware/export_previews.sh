#!/bin/bash
# Numbered pictures in preview/ and the panel files. PY = python with pyvista, trimesh, shapely, mapbox_earcut and cairosvg.
set -e
cd "$(dirname "$0")"; T=$(mktemp -d); export PY=${PY:-python3}; rm -rf preview; mkdir preview
python3 generate_panels.py
R="kicad-cli pcb render --quality high --background opaque"
$R --perspective -w 2000 --height 1500 --rotate "-50,0,25" --zoom .85 -o preview/04-print-schuin-achter.png logger/logger.kicad_pcb >/dev/null
$R --perspective -w 2000 --height 1500 --rotate "-50,0,205" --zoom .85 -o preview/03-print-schuin-voor.png logger/logger.kicad_pcb >/dev/null
$R -w 2000 --height 1600 --zoom 1.15 -o preview/05-print-met-modules.png logger/logger.kicad_pcb >/dev/null
for n in front back; do
  [ $n = front ] && p=14-frontplaat || p=15-achterplaat
  kicad-cli pcb drc --severity-all -o $T/$n.rpt panels/${n}_panel.kicad_pcb | grep Found
  kicad-cli pcb render --use-board-stackup-colors --background opaque -w 1900 --height 700 --zoom 2.7 -o preview/$p.png panels/${n}_panel.kicad_pcb >/dev/null
  kicad-cli pcb export pdf --mode-single --black-and-white -l F.Silkscreen,Edge.Cuts -o $T/p.pdf panels/${n}_panel.kicad_pcb >/dev/null
  gs -q -o panels/${n}_panel_1to1.pdf -sDEVICE=pdfwrite print_ruler.ps $T/p.pdf
  kicad-cli pcb export glb --include-silkscreen --include-soldermask -f -o $T/$n.glb panels/${n}_panel.kicad_pcb >/dev/null
done
kicad-cli pcb export glb --subst-models --include-silkscreen --include-soldermask --include-pads -f -o $T/board.glb logger/logger.kicad_pcb >/dev/null 2>&1 || test -s $T/board.glb  # module bodies (VRML) are added by the next script
$PY render_enclosure.py $T
mv $T/enclosure_front.png preview/10-kast-voorkant.png; mv $T/enclosure_back.png preview/11-kast-achterkant.png
mv $T/enclosure_open.png preview/12-kast-open.png; mv $T/enclosure_exploded.png preview/13-kast-uit-elkaar.png
python3 generate_preview_pages.py
rm -r $T panels/*.kicad_prl __pycache__

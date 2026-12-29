#!/bin/bash
# Pictures in previews/ and the panel files. PY = python with pyvista, trimesh, shapely and mapbox_earcut.
set -e
cd "$(dirname "$0")"; T=$(mktemp -d); PY=${PY:-python3}; mkdir -p previews
python3 generate_panels.py
R="kicad-cli pcb render --quality high --background opaque"
$R --perspective -w 2000 --height 1500 --rotate "-50,0,25" --zoom .8 -o previews/board_tilted_back.png logger/logger.kicad_pcb >/dev/null
$R --perspective -w 2000 --height 1500 --rotate "-50,0,205" --zoom .8 -o previews/board_tilted_front.png logger/logger.kicad_pcb >/dev/null
$R -w 2000 --height 1900 --zoom .95 -o previews/board_top.png logger/logger.kicad_pcb >/dev/null
for n in front back; do
  kicad-cli pcb drc --severity-all -o $T/$n.rpt panels/${n}_panel.kicad_pcb | grep Found
  kicad-cli pcb render --use-board-stackup-colors --background opaque -w 1900 --height 700 --zoom 2.7 -o previews/panel_$n.png panels/${n}_panel.kicad_pcb >/dev/null
  kicad-cli pcb export pdf --mode-single --black-and-white -l F.Silkscreen,Edge.Cuts -o $T/p.pdf panels/${n}_panel.kicad_pcb >/dev/null
  gs -q -o panels/${n}_panel_1to1.pdf -sDEVICE=pdfwrite -c "<</BeginPage {pop 85 -85 translate}>> setpagedevice" -f $T/p.pdf
  kicad-cli pcb export glb --include-silkscreen --include-soldermask -f -o $T/$n.glb panels/${n}_panel.kicad_pcb >/dev/null
done
kicad-cli pcb export glb --subst-models --include-silkscreen --include-soldermask --include-pads -f -o $T/board.glb logger/logger.kicad_pcb >/dev/null 2>&1 || test -s $T/board.glb  # module bodies (VRML) are added by the next script
$PY render_enclosure.py $T
rm -r $T panels/*.kicad_prl __pycache__

#!/usr/bin/env python3
"""Gives every BOM line its LCSC number and checks stock and price in the JLCPCB parts library.
Reads logger/logger_bom.csv, writes logger/logger_parts_lcsc.csv. Needs internet."""
import collections, csv, json, os, sys, time, urllib.request
HERE = os.path.dirname(os.path.abspath(__file__))
# (start of value, text in footprint) -> LCSC number
PARTS = [('CR2032', 'MYOUNG', 'C2979167'), ('5 V active', '', 'C96093'), ('220u', '', 'C160162'), ('100n C0G', '1206', 'C170182'), ('100n', '0805', 'C49678'),
    ('1u', '0805', 'C28323'), ('10u', '0805', 'C15850'), ('22u 10V', '1206', 'C5672'), ('10n', '0805', 'C83170'), ('470n', '0805', 'C106843'),
    ('12V', 'SOD-123', 'C173429'), ('SMBJ15A', '', 'C113988'), ('BAV99', '', 'C2500'), ('1N4148W', '', 'C81598'), ('5.1V', 'SOD-123', 'C173407'),
    ('RED 1 Hz', '', 'C99771'), ('XL-4020', '', 'C3647024'), ('2A 16V', '1812', 'C883156'), ('BATTERY 3S', 'XT30PW', 'C431092'),
    ('', 'KF2EDGR-5.08-2P', 'C441204'), ('', 'KF2EDGR-5.08-3P', 'C441205'), ('', 'KF2EDGR-5.08-5P', 'C441207'), ('SPARE', '', 'C492404'), ('RLC', '', 'C6216157'),
    ('MMBT3904', '', 'C916374'), ('AO3407A', '', 'C15155'), ('33k', '0805', 'C17633'), ('10k 0.1%', '0805', 'C110775'), ('10k', '0805', 'C17414'), ('47R', '0805', 'C17714'),
    ('2k2', '0805', 'C17520'), ('120R 0.1%', '1206', 'C870389'), ('1k', '0805', 'C17513'), ('47k', '0805', 'C17713'), ('100k', '0805', 'C149504'), ('4k7', '0805', 'C17673'),
    ('330R', '0805', 'C17630'), ('510R', '', 'C2896841'), ('ON/OFF', '', 'C1788489'), ('LM317L', '', 'C112537'), ('LM78M05', '', 'C347278'), ('L78L05', '', 'C42738'),
    ('DS3231MZ', '', 'C107410'), ('PC817C', '', 'C3025164')]
# not in the schematic: headers for the modules and cable plugs
EXTRA = [('ESP32-S3 sockets', 'female header 1x22', 'C41376161', 2), ('ADS1256 socket', 'female header 1x8', 'C42431840', 1), ('ADS1256 socket', 'female header 2x8', 'C30734', 1),
    ('Plugs J7-J10, J13', 'KF2EDGK-5.08-2P', 'C440880', 5), ('Plug J3', 'KF2EDGK-5.08-3P', 'C440881', 1), ('Plug J2', 'KF2EDGK-5.08-5P', 'C440883', 1)]

def lookup(code):
    body = json.dumps(dict(keyword=code, currentPage=1, pageSize=25, searchSource='search', componentAttributes=[])).encode()
    r = urllib.request.Request('https://jlcpcb.com/api/overseas-pcb-order/v1/shoppingCart/smtGood/selectSmtComponentList/v2', body, {'Content-Type': 'application/json', 'User-Agent': 'Mozilla/5.0'})
    time.sleep(.3)
    for c in json.load(urllib.request.urlopen(r, timeout=30))['data']['componentPageInfo']['list'] or []:
        if c['componentCode'] == code: return c
    sys.exit(f'{code} not found')

rows = collections.OrderedDict(); own = []
for r in csv.DictReader(open(f'{HERE}/logger/logger_bom.csv')):
    code = next((c for v, f, c in PARTS if r['Value'].startswith(v) and f in r['Footprint']), None)
    if code: rows.setdefault(code, [[], r['Value'], 0]); rows[code][0].append(r['Reference']); rows[code][2] += 1
    else: own.append((r['Reference'], r['Value']))
for name, val, code, n in EXTRA: rows[code] = [[name], val, n]
total = 0
with open(f'{HERE}/logger/logger_parts_lcsc.csv', 'w', newline='') as f:
    w = csv.writer(f); w.writerow(['References', 'Value', 'Quantity', 'LCSC', 'Brand', 'Model', 'Package', 'Library', 'Stock', 'Unit price USD'])
    for code, (refs, val, n) in rows.items():
        c = lookup(code); p = c['componentPrices'][0]['productPrice']; total += n * p
        w.writerow([' '.join(refs), val, n, code, c['componentBrandEn'], c['componentModelEn'], c['componentSpecificationEn'], {'base': 'basic'}.get(c['componentLibraryType'], 'extended'), c['stockCount'], p])
        print(f"{code:10} {n:3} {c['stockCount']:9} {p:8.4f} {c['componentLibraryType']:7} {val[:18]:18} {c['componentBrandEn'][:16]} {c['componentModelEn']} | {c['componentSpecificationEn']} | {' '.join(refs)[:40]}")
print(f'{len(rows)} part numbers, {total:.2f} USD for one board. Not from LCSC:', own)

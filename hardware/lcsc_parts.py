#!/usr/bin/env python3
"""Gives every SMD part its LCSC number (the hand-soldered parts are in fab/farnell_bom.csv) and checks stock and price in the JLCPCB parts library.
Reads logger/logger_bom.csv, writes logger/logger_parts_lcsc.csv. Needs internet."""
import collections, csv, json, os, sys, time, urllib.request
HERE = os.path.dirname(os.path.abspath(__file__))
# (start of value, text in footprint) -> LCSC number
PARTS = [('100n C0G', '1206', 'C170182'), ('100n', '0805', 'C49678'),
    ('1u', '0805', 'C28323'), ('10u', '0805', 'C15850'), ('22u', '1206', 'C12891'), ('10n', '0805', 'C83170'), ('470n', '0805', 'C13967'),
    ('12V', 'SOD-123', 'C19077410'), ('SMBJ15A', '', 'C113988'), ('BAV99', '', 'C2500'), ('1N4148W', '', 'C81598'), ('5.1V', 'SOD-123', 'C19077401'),
    ('XL-4020', '', 'C3647024'), ('2A 16V', '1812', 'C883156'),
    
    ('MMBT3904', '', 'C916374'), ('AO3407A', '', 'C15155'), ('33k', '0805', 'C17633'), ('10k 0.1%', '0805', 'C110775'), ('10k', '0805', 'C17414'), ('47R', '0805', 'C17714'),
    ('2k2', '0805', 'C17520'), ('120R 0.1%', '1206', 'C870389'), ('1k', '0805', 'C17513'), ('47k', '0805', 'C17713'), ('100k', '0805', 'C149504'), ('4k7', '0805', 'C17673'),
    ('330R', '0805', 'C17630'), ('LM317L', '', 'C112537'), ('LM78M05', '', 'C58069'), ('L78L05', '', 'C71136'),
    ('DS3231MZ', '', 'C107410'), ('MAX31855K', '', 'C52028'), ('PC817C', '', 'C3025164')]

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
total = 0
with open(f'{HERE}/logger/logger_parts_lcsc.csv', 'w', newline='') as f:
    w = csv.writer(f); w.writerow(['References', 'Value', 'Quantity', 'LCSC', 'Brand', 'Model', 'Package', 'Library', 'Stock', 'Unit price USD'])
    for code, (refs, val, n) in rows.items():
        c = lookup(code); p = c['componentPrices'][0]['productPrice']; total += n * p
        w.writerow([' '.join(refs), val, n, code, c['componentBrandEn'], c['componentModelEn'], c['componentSpecificationEn'], {'base': 'basic'}.get(c['componentLibraryType'], 'extended'), c['stockCount'], p])
        print(f"{code:10} {n:3} {c['stockCount']:9} {p:8.4f} {c['componentLibraryType']:7} {val[:18]:18} {c['componentBrandEn'][:16]} {c['componentModelEn']} | {c['componentSpecificationEn']} | {' '.join(refs)[:40]}")
print(f'{len(rows)} part numbers, {total:.2f} USD for one board. Not from LCSC:', own)

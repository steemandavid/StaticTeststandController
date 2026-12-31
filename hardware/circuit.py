# The circuit. Executed by generate_schematic.py. Units of 2.54 mm; A3 (165 x 117), made 45 units wider for the test points.
DATE, REV = '2026-12-31', 'O'

# ================================================================= POWER
frame('POWER', 4, 4, 80, 41)
j = place('Connector:Screw_Terminal_01x02', 'J1', 'BATTERY 3S', 8, 12, rot=180, fp='Connector_AMASS:AMASS_XT30PW-M_1x02_P2.50mm_Horizontal', rpos=(-1.5, -3.2), vpos=(-1.5, -4.3), just='right', note='3S LiPo, XT30. Footprint pad 1 is MINUS, pad 2 is PLUS')
assert j.pins['2'] == (10, 11) and j.pins['1'] == (10, 12)
gnd_at(j.pins['1'], 1)
text('+', 6, 10.3, 2, True); text('-', 6, 11.6, 2, True)
flag(10, 13, 270); dot(10, 13)
fu = place('Device:Polyfuse', 'F1', '2A 16V', 14, 11, rot=90, fp='Fuse:Fuse_1812_4532Metric', note='Resettable fuse')
sw = place('Switch:SW_SPDT', 'SW1', 'ON/OFF', 20, 12, rpos=(0, -3), vpos=(0, 2), just=None, fp='logger:Toggle_100SP1-M6', note='Toggle switch on the PCB, right angle, 5 A: E-Switch 100SP1T2B4M6QE, Farnell 4050978')
assert sw.pins['2'] == (18, 12) and sw.pins['1'] == (22, 11), sw.pins; nc(sw.pins['3'])
wire(j.pins['2'], min(fu.pins.values()))
fr = max(fu.pins.values()); wire(fr, (18, 11)); wire((18, 11), sw.pins['2'])
q2 = place('Transistor_FET:Q_PMOS_GSD', 'Q2', 'AO3407A', 25, 12, rot=90, rpos=(0, -3), vpos=(0, -2.1), just=None, fp='Package_TO_SOT_SMD:SOT-23', note='Reverse polarity protection')
assert q2.pins['3'] == (23, 11) and q2.pins['2'] == (27, 11) and q2.pins['1'] == (25, 14), q2.pins
wire(sw.pins['1'], q2.pins['3']); wire(q2.pins['2'], (45.5, 11))
d1 = place('Device:D_Zener', 'D1', '12V', 29, 12.5, rot=270, rpos=(.9, -.4), vpos=(.9, .5), just='left', fp='Diode_SMD:D_SOD-123', note='BZT52C12, gate protection')
wire((29, 11), d1.pins['1']); dot(29, 11); wire(d1.pins['2'], (25, 14)); dot(25, 14)
r28 = place(R_, 'R28', '100k', 25, 15.5, fp=R08); gnd_at(r28.pins['2'], .5)
pwr('+BATT', 31, 11); dot(31, 11); flag(32.5, 11); dot(32.5, 11)
d2 = place('Device:D_Zener', 'D2', 'SMBJ15A', 34, 14, rot=270, rpos=(1.2, -.5), vpos=(1.2, .5), just='left', fp='Diode_SMD:D_SMB', note='TVS, unidirectional')
wire((34, 11), min(d2.pins.values(), key=lambda p: p[1])); dot(34, 11); gnd_at(max(d2.pins.values(), key=lambda p: p[1]), .5)
c1 = place(CP, 'C1', '220u 25V', 40, 14, fp=CE); wire((40, 11), c1.pins['1']); dot(40, 11); gnd_at(c1.pins['2'], .5)
r1 = place(R_, 'R1', '33k 1%', 45.5, 13, fp=R08); wire((45.5, 11), r1.pins['1'])
r2 = place(R_, 'R2', '10k 1%', 45.5, 17, fp=R08); wire(r1.pins['2'], r2.pins['1']); gnd_at(r2.pins['2'], .5)
dot(45.5, 15); wire((45.5, 15), (55, 15)); c2 = place(C_, 'C2', '100n', 51, 17, fp=C08); wire((51, 15), c2.pins['1']); dot(51, 15); gnd_at(c2.pins['2'], .5)
gl('VBAT_SENSE', 55, 15)
text('12.6 V = 2.93 V at the ESP32', 46.5, 10.3)

# 5 V digital
m = place('logger:Buck_5V_Module', 'U1', 'LM2596HVS module, set 5.0 V', 16, 25, rpos=(-4.4, -2.6), vpos=(-4.4, 2.9), just='left', fp='logger:LM2596HVS_HW732', note='HW-732 step-down module with voltage and current potentiometers, ca. 48 x 24 mm')
wire(m.pins['1'], (8, 24.0 + 1)) if m.pins['1'][1] == 25 else wire(m.pins['1'], (8, m.pins['1'][1]))
pwr('+BATT', 8, m.pins['1'][1]); gnd_at(m.pins['2'], 1.5)
y5 = m.pins['3'][1]; wire(m.pins['3'], (32, y5)); pwr('+5V', 30, y5); dot(30, y5); gnd_at(m.pins['4'], 1.5)
c3 = place(CP, 'C3', '220u 10V', 25, y5 + 3, fp=CE); wire((25, y5), c3.pins['1']); dot(25, y5); gnd_at(c3.pins['2'], .5)
c4 = place(C_, 'C4', '100n', 32, y5 + 3, fp=C08); wire((32, y5), c4.pins['1']); gnd_at(c4.pins['2'], .5)

# 24 V loop supply with current limit
m = place('logger:Boost_24V_Module', 'U2', 'BUCKBOOST02, set 24 V', 16, 35, rpos=(-4.4, -2.6), vpos=(-4.4, 2.9), just='left', fp='logger:BuckBoost02', note='Joy-IT SBC-BuckBoost02 step-up/step-down module, 48 x 26 mm, EN jumper fitted')
pwr('+BATT', 8, m.pins['1'][1]); wire(m.pins['1'], (8, m.pins['1'][1])); gnd_at(m.pins['2'], 1.5); gnd_at(m.pins['4'], 1.5)
y = m.pins['3'][1]
u = place('Regulator_Linear:LM317L_SOT-89', 'U3', 'LM317L', 33, y, rpos=(-1.5, -3), vpos=(-1.5, -2.1), just='left', fp='Package_TO_SOT_SMD:SOT-89-3', note='Current limiter, 27 mA')
c5 = place(C_, 'C5', '1u 50V', 24.5, y + 3, fp=C08); wire(m.pins['3'], u.pins['3']); wire((24.5, y), c5.pins['1']); dot(24.5, y); gnd_at(c5.pins['2'], .5)
pwr('+24V', 27, y); dot(27, y)
r3 = place(R_, 'R3', '47R 1%', 39.5, y, rot=90, fp=R08); wire(u.pins['2'], min(r3.pins.values())); e = max(r3.pins.values())
wire(u.pins['1'], (33, y + 3.5), (43, y + 3.5), (43, y)); wire(e, (46, y)); dot(43, y); gl('LOOP+', 46, y)
text('LM317L as current source: a shorted\nsensor cable draws at most 27 mA', 34.5, y + 4)

# 5 V analogue and load cell excitation
u = place('Regulator_Linear:LM78M05_TO252', 'U4', 'LM78M05', 61, 24, rpos=(-1.5, -2.7), vpos=(-1.5, -1.9), just='left', fp='Package_TO_SOT_SMD:TO-252-2', note='Clean 5 V for the ADC')
c6 = place(C_, 'C6', '10u 25V', 55, 27, fp=C08); wire((55, 24), u.pins['1']); pwr('+BATT', 55, 24); wire((55, 24), c6.pins['1']); gnd_at(c6.pins['2'], .5); gnd_at(u.pins['2'], 1)
wire(u.pins['3'], (72, 24)); c7 = place(C_, 'C7', '22u 25V', 67, 27, fp='Capacitor_SMD:C_1206_3216Metric'); wire((67, 24), c7.pins['1']); dot(67, 24); gnd_at(c7.pins['2'], .5); pwr('+5VA', 72, 24)
u = place('Regulator_Linear:L78L05_SOT89', 'U5', 'L78L05', 61, 34, rpos=(-1.5, -2.7), vpos=(-1.5, -1.9), just='left', fp='Package_TO_SOT_SMD:SOT-89-3', note='Load cell excitation, own current limit')
c8 = place(C_, 'C8', '1u 25V', 55, 37, fp=C08); pwr('+BATT', 55, 34); wire((55, 34), u.pins['3']); wire((55, 34), c8.pins['1']); gnd_at(c8.pins['2'], .5); gnd_at(u.pins['2'], 1)
wire(u.pins['1'], (72, 34)); c9 = place(C_, 'C9', '10u 10V', 67, 37, fp=C08); wire((67, 34), c9.pins['1']); dot(67, 34); gnd_at(c9.pins['2'], .5); gl('EXC+', 72, 34)

# ================================================================= LOAD CELL
frame('LOAD CELL (40 kg, 2 mV/V)', 4, 43, 80, 70)
j = place('Connector:Screw_Terminal_01x05', 'J2', 'LOAD CELL', 9, 54, mirror=True, rpos=(1, -4), vpos=(4, -4), just='right', fp=term(5))
for n, s in zip('12345', ('E+ red', 'E- black', 'S+ green', 'S- white', 'shield')):
    text(s, 4.6, j.pins[n][1] - .35, 1.1)
p = j.pins
wire(p['1'], (17, p['1'][1])); gl('EXC+', 17, p['1'][1])
wire(p['2'], (14, p['2'][1]), (14, 60)); wire(p['5'], (14, p['5'][1])); dot(14, p['5'][1]); pwr('GND', 14, 60)
yp, yn = 53, 57
wire(p['3'], (20, 54), (20, yp)) if p['3'][1] == 54 else None
wire(p['4'], (20, 55), (20, yn))
r4 = place(R_, 'R4', '2k2 1%', 26, yp, rot=90, fp=R08); r5 = place(R_, 'R5', '2k2 1%', 26, yn, rot=90, fp=R08)
for s, y, y2 in (('S+', yp, 50.5), ('S-', yn, 59.5)): dot(22, y); wire((22, y), (22, y2)); gl(s, 22, y2)
wire((20, yp), min(r4.pins.values())); wire((20, yn), min(r5.pins.values()))
wire(max(r4.pins.values()), (62, yp)); wire(max(r5.pins.values()), (62, yn)); gl('AIN0', 62, yp); gl('AIN1', 62, yn)
c10 = place(C_, 'C10', '100n C0G', 31, 55, fp='Capacitor_SMD:C_1206_3216Metric'); wire((31, yp), c10.pins['1']); wire(c10.pins['2'], (31, yn)); dot(31, yp); dot(31, yn)
c11 = place(C_, 'C11', '10n', 40, 60, fp=C08); wire((40, yn), c11.pins['1']); dot(40, yn); gnd_at(c11.pins['2'], .5)
c12 = place(C_, 'C12', '10n', 40, 50, fp=C08); wire(c12.pins['2'], (40, yp)); dot(40, yp); wire(c12.pins['1'], (40, 47.5), (43, 47.5)); pwr('GND', 43, 47.5)


def clamp(ref, x, y, rail, above):
    """BAV99: pin 1 anode to GND, pin 2 cathode to the rail, pin 3 signal."""
    d = place('Diode:BAV99', ref, 'BAV99', x, y, rpos=(1.2, 1), vpos=(1.2, 1.8), just='left', fp='Package_TO_SOT_SMD:SOT-23')
    return d


d3 = clamp('D3', 49, 50, '+5VA', True)
d4 = clamp('D4', 49, 60, '+5VA', False)
for d, ys in ((d3, yp), (d4, yn)):
    a, k, s = d.pins['1'], d.pins['2'], d.pins['3']
    left, right = (a, k) if a[0] < k[0] else (k, a)
    globals()['_ak'] = (a, k, s, ys)
    if s[1] < ys or d is d3:
        wire(s, (s[0], ys)); dot(s[0], ys)
    else:
        wire(s, (s[0], s[1] + .5), (s[0] + 5, s[1] + .5), (s[0] + 5, ys)); dot(s[0] + 5, ys)
    wire(a, (a[0], a[1] + .5)) if d is d4 else wire(a, (a[0] - .5, a[1]), (a[0] - .5, a[1] + .5))
    pwr('GND', a[0] if d is d4 else a[0] - .5, a[1] + .5)
    wire(k, (k[0], k[1] - .5)); pwr('+5VA', k[0], k[1] - .5)
text('Bridge connects directly to the ADC: gain 64, buffer on, range +/-78 mV.\nFull load gives 10 mV. No amplifier that can clip.', 5, 66.3)
r6 = place(R_, 'R6', '10k 0.1%', 70, 58, fp=R08); r7 = place(R_, 'R7', '10k 0.1%', 70, 63, fp=R08)
gl('EXC+', 68, 55.5, 'l'); wire((68, 55.5), (70, 55.5), r6.pins['1']); wire(r6.pins['2'], r7.pins['1']); dot(70, 60.5); gnd_at(r7.pins['2'], .5)
wire((70, 60.5), (67, 60.5)); gl('AIN3', 67, 60.5, 'l'); c13 = place(C_, 'C13', '100n', 76, 63, fp=C08); wire((70, 60.5), (76, 60.5), c13.pins['1']); gnd_at(c13.pins['2'], .5)

# ================================================================= PRESSURE
frame('PRESSURE (4-20 mA, 0-160 bar)', 4, 72, 80, 90)
j = place('Connector:Screw_Terminal_01x03', 'J3', 'PRESSURE', 9, 79, mirror=True, rpos=(1, -3), vpos=(4, -3), just='right', fp=term(3))
for n, s in zip('123', ('+ red', '- black', 'shield')):
    text(s, 4.6, j.pins[n][1] - .35, 1.1)
p = j.pins
wire(p['1'], (17, p['1'][1])); gl('LOOP+', 17, p['1'][1])
wire(p['3'], (13, p['3'][1]), (13, 81.5)); pwr('GND', 13, 81.5)
ys = p['2'][1]
r9 = place(R_, 'R9', '1k 1%', 35, ys, rot=90, fp=R08); wire(p['2'], min(r9.pins.values()))
r8 = place(R_, 'R8', '120R 0.1% 0.25W', 24, ys + 3, fp='Resistor_SMD:R_1206_3216Metric'); wire((24, ys), r8.pins['1']); dot(24, ys); gnd_at(r8.pins['2'], .5)
dot(29, ys); wire((29, ys), (29, ys - 2.5)); gl('P_SIG', 29, ys - 2.5)
wire(max(r9.pins.values()), (62, ys)); gl('AIN2', 62, ys)
c14 = place(C_, 'C14', '470n 50V X7R', 41, ys + 3, fp=C08); wire((41, ys), c14.pins['1']); dot(41, ys); gnd_at(c14.pins['2'], .5)
d5 = clamp('D5', 54, 76, '+5VA', True); a, k, s = d5.pins['1'], d5.pins['2'], d5.pins['3']
wire(s, (s[0], ys)); dot(s[0], ys); wire(a, (a[0] - .5, a[1]), (a[0] - .5, a[1] + .5)); pwr('GND', a[0] - .5, a[1] + .5); wire(k, (k[0], k[1] - .5)); pwr('+5VA', k[0], k[1] - .5)
text('4 mA = 0.48 V, 20 mA = 2.40 V\n(ADC limit with buffer: 3 V)', 62, 83)

# ================================================================= ESP32
frame('ESP32-S3 DEV BOARD', 82, 4, 123, 34)
m = place('logger:ESP32-S3-DevKitC-1U_N16R8', 'U6', 'ESP32-S3 N16R8, external antenna', 103, 19, rpos=(-6, -12.7), vpos=(-6, 12.1), just='left', fp='logger:ESP32-S3_44pin', note='2x 22-pin female header; rows 25.4 mm apart')
left = {4: 'TRIG', 5: 'ARM', 6: 'IGN', 7: 'RTC_1HZ', 8: 'ADC_MOSI', 9: 'ADC_SCLK', 10: 'ADC_MISO', 11: 'ADC_CS', 12: 'I2C_SDA', 15: 'I2C_SCL', 16: 'SD_CS', 17: 'SD_MOSI', 18: 'SD_CLK', 19: 'SD_MISO', 20: 'ADC_RST'}
right = {26: 'VBAT_SENSE', 27: 'TC_CS', 28: 'BW4', 29: 'BW3', 30: 'BW2', 31: 'BW1', 38: 'RGB', 39: 'BUZZER', 40: 'ADC_DRDY', 24: 'ESP_TX', 25: 'ESP_RX', 32: 'ESP_IO38', 36: 'ESP_BOOT'}
for n in range(1, 45):
    x, y = m.pins[str(n)]
    if n in left:
        wire((x, y), (x - 1, y)); gl(left[n], x - 1, y, 'l')
    elif n in right:
        wire((x, y), (x + 1, y)); gl(right[n], x + 1, y, 'r')
    elif n == 3:
        wire((x, y), (x - 1, y)); gl('ESP_RST', x - 1, y, 'l')
    elif n not in (1, 2, 21, 22, 23, 43, 44):
        nc((x, y))
x, y = m.pins['1']; wire((x, y), (x - 4, y)); wire(m.pins['2'], (x - 2, y + 1), (x - 2, y)); dot(x - 2, y); pwr('+3V3', x - 4, y)
x, y = m.pins['21']; wire((x, y), (x - 7, y)); pwr('+5V', x - 7, y)
x, y = m.pins['22']; wire((x, y), (x - 2, y), (x - 2, y + .5)); pwr('GND', x - 2, y + .5)
x, y = m.pins['23']; wire((x, y), (x + 8, y), (x + 8, y + .5)); pwr('GND', x + 8, y + .5)
x, y = m.pins['44']; wire((x, y), (x + 2, y), (x + 2, y + .5)); pwr('GND', x + 2, y + .5); wire(m.pins['43'], (x + 2, y - 1), (x + 2, y)); dot(x + 2, y)

text('The AMS1117 on the module makes 3.3 V from 5Vin. Pins 1 and 2 are its\nOUTPUT and feed the rest of the board: never connect another 3.3 V supply.', 83, 31.9, 1.1)

# ================================================================= ADC
frame('ADS1256 ADC MODULE', 82, 36, 123, 60)
m = place('logger:ADS1256_Module', 'U7', 'ADS1256 module', 101, 46, rpos=(-4.4, -5.7), vpos=(-4.4, 5.9), just='left', fp='logger:ADS1256_Module', note='1x8 and 2x8 female headers')
p = m.pins
wire(p['1'], (92, p['1'][1])); pwr('+5VA', 92, p['1'][1])
wire(p['2'], (86, p['2'][1]), (86, p['2'][1] + .5)); pwr('GND', 86, p['2'][1] + .5)
for n, s in (('3', 'ADC_SCLK'), ('4', 'ADC_MOSI'), ('5', 'ADC_MISO'), ('6', 'ADC_DRDY'), ('7', 'ADC_CS'), ('8', 'ADC_RST')):
    wire(p[n], (94, p[n][1])); gl(s, 94, p[n][1], 'l')
for i in range(4):
    a = p[str(9 + i)]; wire(a, (a[0] + 1, a[1])); gl(f'AIN{i}', a[0] + 1, a[1])
j = place('Connector_Generic:Conn_01x05', 'J4', 'SPARE ANALOG', 116, p['15'][1], rpos=(1, -.5), vpos=(1, .5), just='left', fp='Connector_PinHeader_2.54mm:PinHeader_1x05_P2.54mm_Vertical', note='AIN4-AIN7 and GND')
for i in range(5):
    wire(p[str(13 + i)], j.pins[str(1 + i)])
x, y = p['17']; dot(x + 2, y); wire((x + 2, y), (x + 2, y + .5)); pwr('GND', x + 2, y + .5)


for r, v, x in (('C28', '10u 10V', 114), ('C29', '100n', 119)):
    c = place(C_, r, v, x, 41, fp=C08); pwr('+5VA', *c.pins['1']); gnd_at(c.pins['2'], .5)


def pullup(ref, net, x, y, val='10k'):
    r = place(R_, ref, val, x, y, rot=90, fp=R08)
    a, b = sorted(r.pins.values()); wire((a[0] - .5, y), a); gl(net, a[0] - .5, y, 'l'); wire(b, (b[0] + .5, y), (b[0] + .5, y - .5)); pwr('+3V3', b[0] + .5, y - .5)


pullup('R10', 'ADC_CS', 92, 57); pullup('R11', 'ADC_RST', 105, 57); pullup('R12', 'SD_CS', 117, 57)

# ================================================================= SD + RTC
frame('SD CARD AND CLOCK', 82, 62, 123, 91.5)
m = place('logger:MicroSD_Module', 'U8', 'microSD module (3.3 V)', 95, 69, rpos=(-3.4, -4.8), vpos=(-3.4, 4.1), just='left', fp='logger:MicroSD_Module', note='Bare 6-pin module, pins on the underside, card slot up')
p = m.pins
wire(p['1'], (86, p['1'][1])); pwr('+3V3', 86, p['1'][1]); wire(p['6'], (84, p['6'][1]), (84, p['6'][1] + .5)); pwr('GND', 84, p['6'][1] + .5)
for n, s in (('2', 'SD_CS'), ('3', 'SD_MOSI'), ('4', 'SD_CLK'), ('5', 'SD_MISO')):
    wire(p[n], (89, p[n][1])); gl(s, 89, p[n][1], 'l')
c15 = place(C_, 'C15', '22u 25V', 101, 69, fp='Capacitor_SMD:C_1206_3216Metric'); wire((101, 67), c15.pins['1']); pwr('+3V3', 101, 67); gnd_at(c15.pins['2'], .5)
c30 = place(C_, 'C30', '100n', 119, 68, fp=C08); pwr('+3V3', *c30.pins['1']); gnd_at(c30.pins['2'], .5)
u = place('Timer_RTC:DS3231MZ', 'U9', 'DS3231MZ+', 111, 76, rpos=(1.5, -4.6), vpos=(1.5, -3.7), just='left', fp='Package_SO:SOIC-8_3.9x4.9mm_P1.27mm', note='LCSC C107410')
p = u.pins
print('U9', p)
for n, s in (('8', 'I2C_SCL'), ('7', 'I2C_SDA')):
    wire(p[n], (p[n][0] - .5, p[n][1])); gl(s, p[n][0] - .5, p[n][1], 'l')
wire(p['3'], (p['3'][0] + .5, p['3'][1])); gl('RTC_1HZ', p['3'][0] + .5, p['3'][1])
nc(p['1']); nc(p['4']); pwr('+3V3', *p['2']); pwr('GND', *p['5'])
x, y = p['6']; wire((x, y), (x, y - 1), (x - 1, y - 1)); gl('VBAT_RTC', x - 1, y - 1, 'l')
bt = place('Device:Battery_Cell', 'BT1', 'CR2032', 88, 82, rpos=(1.2, -1.2), vpos=(1.2, -.3), just='left', fp='Battery:BatteryHolder_Keystone_103_1x20mm', note='Battery holder Keystone 103, Farnell 676469; cell bought separately')
yb = bt.pins['1'][1]
c24 = place(C_, 'C24', '100n', 94, yb + 1.5, fp=C08); wire(bt.pins['1'], (94, yb)); wire((88, yb), (87, yb)); dot(88, yb); gl('VBAT_RTC', 87, yb, 'l') if False else None
gnd_at(bt.pins['2'], .5); gnd_at(c24.pins['2'], .5); wire((94, yb), (94, yb - 1), (93, yb - 1)); dot(94, yb); gl('VBAT_RTC', 93, yb - 1, 'l'); flag(87, yb)
c23 = place(C_, 'C23', '100n', 100, yb + 1.5, fp=C08); pwr('+3V3', 100, yb); gnd_at(c23.pins['2'], .5)
pullup('R29', 'I2C_SDA', 109, 84.5, '4k7'); pullup('R30', 'I2C_SCL', 120, 84.5, '4k7'); pullup('R31', 'RTC_1HZ', 109, 89)
ld = place('Device:LED', 'D15', 'RED 1 Hz', 88, 89, rpos=(0, -2.1), vpos=(0, -1.3), just=None, rot=180, fp='LED_THT:LED_D3.0mm_Horizontal_O1.27mm_Z2.0mm', note='3 mm red LED, bent, looks through the front panel. Blinks with the clock')
r32 = place(R_, 'R32', '1k', 93, 89, rot=90, fp=R08); a, b = sorted(r32.pins.values())
wire((85, 89), ld.pins['2']); pwr('+3V3', 85, 89); wire(ld.pins['1'], a); wire(b, (95, 89)); gl('RTC_1HZ', 95, 89)

# ================================================================= RLC
frame('LAUNCH CONTROLLER (isolated)', 125, 4, 159, 60)
j = place('logger:DIN5_Socket', 'J5', 'RLC (DIN 5-pin 180)', 131, 13, rpos=(-3, -4.7), vpos=(-1.2, -4.7), just='left', fp='logger:DIN5_SDS-50J', note='Same Sky SDS-50J: female DIN socket on the PCB, for the male plug on the RLC cable')
for n, s in (('1', 'RLC_TRIG+'), ('2', 'RLC_COM'), ('3', 'RLC_ARM+')):
    a = j.pins[n]; wire(a, (a[0] + 1, a[1])); gl(s, a[0] + 1, a[1])
for n in ('4', '5', 'SH'): nc(j.pins[n])
text('Male DIN plug of the RLC\ncable goes straight in.\n1 = TRIG+, 2 = COM-,\n3 = ARM+. The 470R per\nline sits in the RLC base.', 144, 10)


def opto(ref, dref, rref, cref, y, plus, minus, out, rv, zener=None):
    o = place('Isolator:PC817', ref, 'PC817C', 144, y, rpos=(-2, -2.6), vpos=(-2, 2.6), just='left', fp='Package_DIP:SMDIP-4_W9.53mm')
    t, b = y - 1.5, y + 1.5
    d = place('Diode:1N4148W', dref, '1N4148W', 138, y, rot=90 + 180, rpos=(.8, 0), vpos=(1, .5), just='left', show_value=False, fp='Diode_SMD:D_SOD-123', note='Reverse protection, 1N4148W')
    assert min(d.pins.values(), key=lambda p: p[1]) == d.pins['1'], 'cathode must be at the top'
    gl(plus, 135, t, 'l'); gl(minus, 135, b, 'l')
    wire((135, t), (138, t)); wire((138, t), (140, t), (140, y - 1), o.pins['1']); wire((135, b), (138, b)); wire((138, b), (140, b), (140, y + 1), o.pins['2']); dot(138, t); dot(138, b)
    r = place(R_, rref, rv, 150, y - 2.5, fp=R08); cc = place(C_, cref, '10n', 153, y + 1.5, fp=C08)
    wire(o.pins['4'], (150, y - 1), (153, y - 1), (154, y - 1)); dot(150, y - 1); dot(153, y - 1); wire((153, y - 1), cc.pins['1']); gnd_at(cc.pins['2'], .5)
    pwr('+3V3', 150, y - 4); gnd_at(o.pins['3'], 1); gl(out, 154, y - 1)


opto('U10', 'D6', 'R13', 'C16', 29, 'RLC_TRIG+', 'RLC_COM', 'TRIG', '47k')
opto('U11', 'D7', 'R14', 'C17', 40, 'RLC_ARM+', 'RLC_COM', 'ARM', '47k')
opto('U12', 'D8', 'R15', 'C18', 51, 'IGN_LED+', 'IGN_TAP-', 'IGN', '10k')
text('RLC_COM and IGN_TAP must never be connected to GND.\nKeep 4 mm clearance on the PCB.', 126, 56)

# ================================================================= BREAK WIRES
frame('BREAK WIRES', 125, 62, 159, 97)
for i in range(4):
    y = 68 + 8 * i
    j = place('Connector:Screw_Terminal_01x02', f'J{7 + i}', f'WIRE {i + 1}', 129, y, mirror=True, rpos=(1, -1.6), vpos=(1, 3.6), just='right', fp=term(2))
    a = j.pins['1']; gnd_at(j.pins['2'], 1)
    r = place(R_, f'R{16 + 2 * i}', '10k', 135, y - 1.5, fp=R08); pwr('+3V3', 135, y - 3); dot(135, y)
    r = place(R_, f'R{17 + 2 * i}', '1k', 141, y, rot=90, fp=R08); lo, hi = sorted(r.pins.values()); wire(a, (135, y)); wire((135, y), lo); wire(hi, (154, y)); gl(f'BW{i + 1}', 154, y)
    cc = place(C_, f'C{19 + i}', '10n', 144.5, y + 1.5, fp=C08); dot(144.5, y); gnd_at(cc.pins['2'], .5)
    d = place('Diode:BAV99', f'D{9 + i}', 'BAV99', 150, y - 2, rpos=(1, 1.1), vpos=(1.2, 1.4), just='left', show_value=False, fp='Package_TO_SOT_SMD:SOT-23')
    an, k, s = d.pins['1'], d.pins['2'], d.pins['3']; wire(s, (s[0], y)) if s[1] != y else None; dot(s[0], y)
    wire(an, (an[0], an[1] + .5)); pwr('GND', an[0], an[1] + .5); wire(k, (k[0], k[1] - .5)); pwr('+3V3', k[0], k[1] - .5)

# ================================================================= BUZZER, LAMP
frame('BUZZER, STATUS LED', 4, 92, 48, 110.5)
bz = place('Device:Buzzer', 'BZ1', '5 V active', 26, 99, rpos=(2, -.5), vpos=(2, .5), just='left', fp='Buzzer_Beeper:Buzzer_12x9.5RM7.6')
q1 = place('Transistor_BJT:Q_NPN_BEC', 'Q1', 'MMBT3904', 20, 105, rpos=(2.2, -.5), vpos=(2.2, .5), just='left', fp='Package_TO_SOT_SMD:SOT-23')
r24 = place(R_, 'R24', '1k', 14, 105, rot=90, fp=R08); lo, hi = sorted(r24.pins.values()); gl('BUZZER', 12, 105, 'l'); wire((12, 105), lo); wire(hi, q1.pins['1'])
r35 = place(R_, 'R35', '100k', 17, 106.5, fp=R08, rpos=(-.7, 0), vpos=(-.7, 1), just='right', note='Keeps the buzzer silent while the ESP32 starts'); dot(17, 105); gnd_at(r35.pins['2'], .5)
co = q1.pins['3']; bp, bm = bz.pins['1'], bz.pins['2']
wire(co, (co[0], bm[1])); wire((co[0], bm[1]), bm); gnd_at(q1.pins['2'], .5)
wire(bp, (co[0], bp[1])); wire((co[0], bp[1]), (16, bp[1])); pwr('+5V', co[0], bp[1]) ; dot(co[0], bp[1])
d = place('Diode:1N4148W', 'D13', '1N4148W', 16, 99.5, rot=270, rpos=(-1, 0), vpos=(-1, .5), just='right', show_value=False, fp='Diode_SMD:D_SOD-123')
wire((16, bp[1]), d.pins['1']); wire(d.pins['2'], (16, bm[1] + 1.5), (co[0], bm[1] + 1.5)) if d.pins['2'][1] != bm[1] + 1.5 else wire(d.pins['2'], (co[0], bm[1] + 1.5)); dot(co[0], bm[1] + 1.5)
m = place('logger:RGB_LED_4020', 'D16', 'XL-4020RGBC-2812B', 40, 106.5, rpos=(-3, -2.4), vpos=(-9.5, 2.3), just='left', fp='LED_SMD:LED_Xinglight_XL-4020RGBC-2812B_4x2mm_P0.85mm', note='Status LED at the front edge, LCSC C3647024')
p = m.pins; y = p['4'][1]
r33 = place(R_, 'R33', '330R', 32, y, rot=90, fp=R08); lo, hi = sorted(r33.pins.values()); gl('RGB', 30, y, 'l'); wire((30, y), lo); wire(hi, p['4']); nc(p['2'])
c25 = place(C_, 'C25', '100n', 46.5, p['3'][1] + 1.5, fp=C08, rpos=(-3.4, .6), vpos=(-3.4, 1.4)); wire(p['3'], c25.pins['1']); pwr('+5V', 45, p['3'][1]); dot(45, p['3'][1]); gnd_at(c25.pins['2'], .5); gnd_at(p['1'], .5)

# ================================================================= IGNITER TAP
frame('IGNITER TAP', 49.5, 92, 91.5, 110.5)
frame('', 51, 95.5, 69.5, 109, dash=True); text('IN THE CABLE, AT THE IGNITER LEADS\n(not on the PCB)', 51.5, 96, 1.1)
j = place('Connector_Generic:Conn_01x02', 'J12', 'IGNITER CLIPS', 53.5, 102, mirror=True, rpos=(1, -1.6), vpos=(1, -2.8), just='right', board=False, note='Off board')
r26 = place(R_, 'R26', '510R 0.25W', 60.5, 102, rot=90, board=False, note='Off board, in the cable'); r27 = place(R_, 'R27', '510R 0.25W', 60.5, 106, rot=90, board=False, note='Off board, in the cable')
lo, hi = sorted(r26.pins.values()); wire(j.pins['1'], lo); wire(hi, (64, 102)); gl('IGN_TAP+', 64, 102)
lo, hi = sorted(r27.pins.values()); a = j.pins['2']; wire(a, (57, a[1]), (57, 106), lo); wire(hi, (64, 106)); gl('IGN_TAP-', 64, 106)
j = place('Connector:Screw_Terminal_01x02', 'J13', 'IGN TAP', 73, 102, mirror=True, rpos=(1, -1.6), vpos=(1, 3.6), just='right', fp=term(2))
wire(j.pins['1'], (77, 102)); wire((77, 102), (77, 100)); gl('IGN_TAP+', 77, 100); dot(77, 102); wire(j.pins['2'], (77, 103), (77, 104)); gl('IGN_TAP-', 77, 104)
z = place('Device:D_Zener', 'D14', '5.1V', 83, 102, rpos=(0, -1.5), vpos=(0, 1.6), just=None, fp='Diode_SMD:D_SOD-123', note='BZT52C5V1'); wire((77, 102), z.pins['1']); wire(z.pins['2'], (86.5, 102)); gl('IGN_LED+', 86.5, 102)
text('Conducts only above about 6 V:\ninvisible to the RLC continuity\ncheck (3.3 V), on during the fire pulse.', 71, 106.3)

# ================================================================= THERMOCOUPLE
frame('TEMPERATURE', 93, 92, 116, 110.5)
text('Type K, insulated tip', 93.5, 94.7, 1.1)
j = place('Connector:Screw_Terminal_01x02', 'J14', 'TEMP K', 95.5, 100, mirror=True, rpos=(1, -1.6), vpos=(1, -2.6), just='right', fp=term(2), note='Type K thermocouple with insulated junction')
u = place('Sensor_Temperature:MAX31855KASA', 'U13', 'MAX31855K', 106, 101, rpos=(.6, 3.4), vpos=(.6, 4.2), just='left', fp='Package_SO:SOIC-8_3.9x4.9mm_P1.27mm', note='Thermocouple converter with cold junction compensation, shares the SPI bus of the ADC. LCSC C52028')
p = u.pins; assert p['3'] == (102, 100) and p['2'] == (102, 102) and j.pins['1'] == (97.5, 100), (p, j.pins)
wire(j.pins['1'], (98, 100), (98, 99), (101, 99), (101, 100), p['3']); wire(j.pins['2'], (98, 101), (98, 102), p['2'])
c27 = place(C_, 'C27', '10n', 99.5, 100.5, fp=C08, rpos=(-1, 2.6), vpos=(-1, 3.4), just='left'); assert c27.pins['1'] == (99.5, 99), c27.pins; dot(99.5, 99); dot(99.5, 102)
pwr('+3V3', *p['4']); pwr('GND', *p['1'])
for n, s in (('5', 'ADC_SCLK'), ('7', 'ADC_MISO'), ('6', 'TC_CS')): wire(p[n], (110.5, p[n][1])); gl(s, 110.5, p[n][1])
c26 = place(C_, 'C26', '100n', 96, 107.5, fp=C08); pwr('+3V3', *c26.pins['1']); gnd_at(c26.pins['2'], .5)
pullup('R34', 'TC_CS', 108.5, 108.5)

# ================================================================= TEST POINTS
from testpoints import GROUPS, POINTS
frame('TEST POINTS', 161, 4, 204, 62)
x, y, g = 171, 9, None
for ref, s, net, _, _, _, grp in POINTS:
    if grp != g:
        n = len([p for p in POINTS if p[6] == grp])
        if g: y += 1
        if y + 1.5 * (n + 1) > 59: x += 14; y = 9
        text(grp, x - 9, y - .6, 1.27, True); y += 1.5; g = grp
    gl(net, x, y, 'l'); wire((x, y), (x + .5, y)); t = place('Connector:TestPoint', ref, s, x + .5, y, rot=270, rpos=(2, 0), vpos=(0, 0), just='left', show_value=False, bom=False, fp='logger:TestPoint')
    assert t.pins['1'] == (x + .5, y), t.pins
    y += 1.5
text('1.8 mm pads with a 1.0 mm hole, 2.54 mm apart. Not on the isolated side (RLC, igniter tap)\nand not behind the ADC filters.', 162, 59, 1.1)

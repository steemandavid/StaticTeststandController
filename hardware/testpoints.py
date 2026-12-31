"""Test points: 1.8 mm pads with a 1.0 mm hole, 2.54 mm apart, so a probe tip stays in place and a pin strip fits. Used by circuit.py and generate_pcb.py.
No test points on the RLC and igniter side: they would shorten the 4 mm isolation. None behind the ADC filters: they would pick up noise.
(title, x and y of the first point on the board in mm, direction, [(label on the board, net)])"""
GROUPS = [
    ('POWER', 64, 70, 'down', [('BATT', '+BATT'), ('5V', '+5V'), ('3V3', '+3V3'), ('VSENSE', 'VBAT_SENSE'), ('GND', 'GND')]),
    ('ANALOG SUPPLY', 31, 81.5, 'down', [('5VA', '+5VA'), ('EXC+', 'EXC+'), ('GND', 'GND')]),
    ('SENSORS', 23, 133.5, 'right', [('S+', 'S+'), ('S-', 'S-'), ('EXC+', 'EXC+'), ('SIG', 'P_SIG'), ('LOOP', 'LOOP+'), ('GND', 'GND')]),
    ('24 V LOOP', 94, 97.5, 'down', [('24V', '+24V'), ('LOOP', 'LOOP+'), ('GND', 'GND')]),
    ('ADC BUS', 66, 108.19, 'down', [('SCLK', 'ADC_SCLK'), ('MOSI', 'ADC_MOSI'), ('MISO', 'ADC_MISO'), ('DRDY', 'ADC_DRDY'), ('CS', 'ADC_CS'), ('RST', 'ADC_RST'), ('TC CS', 'TC_CS'), ('GND', 'GND')]),
    ('SD', 104, 13.5, 'down', [('CS', 'SD_CS'), ('MOSI', 'SD_MOSI'), ('CLK', 'SD_CLK'), ('MISO', 'SD_MISO'), ('GND', 'GND')]),
    ('CLOCK', 104, 28.5, 'down', [('SDA', 'I2C_SDA'), ('SCL', 'I2C_SCL'), ('1HZ', 'RTC_1HZ'), ('VBAT', 'VBAT_RTC'), ('GND', 'GND')]),
    ('ESP32', 73, 68, 'right', [('RST', 'ESP_RST'), ('BOOT', 'ESP_BOOT'), ('TX', 'ESP_TX'), ('RX', 'ESP_RX'), ('IO38', 'ESP_IO38'), ('BUZZ', 'BUZZER'), ('IO48', 'ESP_IO48'), ('GND', 'GND')]),
    ('RLC LOGIC', 109.5, 123, 'right', [('TRIG', 'TRIG'), ('ARM', 'ARM'), ('IGN', 'IGN'), ('GND', 'GND')]),
    ('BREAK WIRES', 74, 133, 'right', [('BW1', 'BW1'), ('BW2', 'BW2'), ('BW3', 'BW3'), ('BW4', 'BW4'), ('GND', 'GND')]),
]
POINTS, _n = [], 0      # (reference, label, net, x, y, direction, group)
for _t, _x, _y, _d, _l in GROUPS:
    for _i, (_s, _net) in enumerate(_l):
        _n += 1; _a = 2.54 * _i; POINTS.append((f'TP{_n}', _s, _net, _x + (_a if _d == 'right' else 0), _y + (_a if _d == 'down' else 0), _d, _t))

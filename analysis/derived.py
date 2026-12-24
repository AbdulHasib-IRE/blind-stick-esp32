#!/usr/bin/env python3
"""Derived budgets (from firmware constants, the project's budget list and datasheets). Writes results/derived.json.
Nothing here is a measurement."""
import json, math, os
from openpyxl import load_workbook
here = os.path.dirname(os.path.abspath(__file__)); R = os.path.join(here, '..', 'results')
D = {}
# ---- cost -------------------------------------------------------------
RATE = 125.4673           # Bangladesh Bank reference rate, BDT per USD, 24 Dec 2026, 17:00
ws = load_workbook(os.path.join(here, 'Budget_list.xlsx'), data_only=True).active
items, group, groups = [], None, {}
for r in ws.iter_rows(min_row=4, values_only=True):
    if r[0] is not None and isinstance(r[0], str) and r[1] is None: group = r[0]; continue
    if isinstance(r[0], int):
        items.append({'no': r[0], 'part': r[1], 'use': r[2], 'qty': r[3], 'unit': r[4], 'unit_bdt': float(r[5]), 'total_bdt': float(r[6]), 'group': group, 'estimate': str(r[7]).startswith('Estimate')})
for it in items: groups[it['group']] = groups.get(it['group'], 0.0) + it['total_bdt']
total = sum(i['total_bdt'] for i in items)
D['cost'] = {'rate': RATE, 'rate_date': '24 December 2026', 'lines': len(items), 'estimate_lines': sum(i['estimate'] for i in items), 'estimate_bdt': sum(i['total_bdt'] for i in items if i['estimate']),
             'groups_bdt': groups, 'groups_usd': {k: v / RATE for k, v in groups.items()}, 'total_bdt': total, 'total_usd': total / RATE, 'allowance': 0.10,
             'with_allowance_bdt': total * 1.1, 'with_allowance_usd': total * 1.1 / RATE, 'items': items,
             'top': sorted([(i['part'], i['total_bdt'], i['total_bdt'] / total) for i in items], key=lambda x: -x[1])[:6]}
assert abs(total - 3675.02) < 0.01
# ---- sensing geometry ---------------------------------------------------
us_half = math.radians(15 / 2); tof_half = math.radians(25 / 2)
D['geometry'] = {'us_beam_deg': 15, 'us_spot_cm_at_40': 2 * 40 * math.tan(us_half), 'us_spot_cm_at_120': 2 * 120 * math.tan(us_half), 'us_max_range_cm_by_timeout': 25000 / 58.0,
                 'tof_fov_deg': 25, 'tof_spot_mm_at_150': 2 * 150 * math.tan(tof_half), 'tof_spot_mm_at_200': 2 * 200 * math.tan(tof_half),
                 'us_resolution_cm': 1.0, 'echo_us_per_cm': 58}
# distance walked before the warning starts and what is left of the limit
D['geometry']['walk'] = {f'{v:g}': {'cm_per_100ms': v * 10.0} for v in (0.54, 0.82, 0.89, 1.4)}
# ---- timing constants from the firmware ----------------------------------
D['timing'] = {'safety_period_ms': 10, 'echo_timeout_ms': 25, 'tof_period_ms': 50, 'push_ms': 3000, 'backoff_max_ms': 15000, 'http_timeout_ms': 5000, 'gps_fresh_ms': 30000,
               'debounce': {'obstacle': [2, 3], 'drop': [3, 3], 'fire': [3, 5], 'water': [5, 5]}, 'hazard_first_ms': 1500, 'us_lost_after': 10,
               'patterns_ms': {'fire': [100, 180], 'drop': [600, 750], 'water': '2 x 120 per 1500', 'obstacle_gap': [80, 600]},
               'buffer_events': 24, 'queues': {'signal': 8, 'event': 16, 'voice': 2}, 'cmd_expiry_s': 120, 'offline_s': [30, 180], 'keep_days': 90,
               'posts_per_day': 86400 // 3, 'millis_rollover_days': 2 ** 32 / 86400000.0}
# ---- power -------------------------------------------------------------
# currents in mA drawn from the 5 V rail (3.3 V parts sit behind linear regulators, so their current passes through unchanged)
low = {'ESP32 (modem sleep, upper value at 240 MHz)': 68, 'HC-SR04 (working)': 15, 'VL53L0X (ranging, average)': 19, 'NEO-6M (tracking)': 39, 'DFPlayer Mini (standby)': 20, 'DS3231 (active)': 0.3}
high = {'ESP32 (receiver on)': 100, 'HC-SR04 (working)': 15, 'VL53L0X (ranging, average)': 19, 'NEO-6M (acquisition)': 47, 'DFPlayer Mini (standby)': 20, 'DS3231 (active)': 0.3}
cells_wh = 2 * 3.7 * 2.6
def hours(i_ma, eff): return cells_wh * eff / (5.0 * i_ma / 1000.0)
D['power'] = {'low_ma': low, 'high_ma': high, 'sum_low_ma': sum(low.values()), 'sum_high_ma': sum(high.values()), 'pack_wh': cells_wh, 'pack': '2 x 18650, 2600 mAh label, 3.7 V nominal',
              'converter_eff': 0.80, 'hours_low_draw': hours(sum(low.values()), 0.80), 'hours_high_draw': hours(sum(high.values()), 0.80),
              'hours_low_draw_eff70': hours(sum(low.values()), 0.70), 'hours_high_draw_eff70': hours(sum(high.values()), 0.70), 'wifi_tx_peak_ma': 240,
              'p_low_w': 5 * sum(low.values()) / 1000, 'p_high_w': 5 * sum(high.values()) / 1000}
json.dump(D, open(os.path.join(R, 'derived.json'), 'w'), indent=1)
c, p, g = D['cost'], D['power'], D['geometry']
print(f"cost {c['total_bdt']:.2f} BDT = {c['total_usd']:.2f} USD; with 10%: {c['with_allowance_bdt']:.2f} BDT = {c['with_allowance_usd']:.2f} USD; {c['estimate_lines']} of {c['lines']} lines are estimates ({c['estimate_bdt']:.0f} BDT)")
print({k: round(v, 2) for k, v in c['groups_bdt'].items()}, {k: round(v, 2) for k, v in c['groups_usd'].items()})
print('top', [(a, b, round(s * 100, 1)) for a, b, s in c['top']])
print(f"power {p['sum_low_ma']:.1f}-{p['sum_high_ma']:.1f} mA at 5 V = {p['p_low_w']:.2f}-{p['p_high_w']:.2f} W; pack {p['pack_wh']:.2f} Wh; runtime {p['hours_high_draw']:.1f}-{p['hours_low_draw']:.1f} h at 80% ; {p['hours_high_draw_eff70']:.1f}-{p['hours_low_draw_eff70']:.1f} h at 70%")
print(f"geometry: US spot {g['us_spot_cm_at_40']:.1f} cm at 40 cm, {g['us_spot_cm_at_120']:.1f} cm at 120 cm; max range by timeout {g['us_max_range_cm_by_timeout']:.0f} cm; ToF spot {g['tof_spot_mm_at_150']:.0f} mm at 150 mm, {g['tof_spot_mm_at_200']:.0f} mm at 200 mm; rollover {D['timing']['millis_rollover_days']:.2f} d")

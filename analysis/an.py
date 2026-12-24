#!/usr/bin/env python3
"""Reads the bench and server result files in ../results and writes results/summary.json."""
import json, math, sys, glob, os
import numpy as np, pandas as pd
from scipy import stats

R = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'results')
rng = np.random.default_rng(20261225)
S = {}

def holm(ps):
    ps = np.asarray(ps, float); m = len(ps); order = np.argsort(ps); adj = np.empty(m); run = 0.0
    for rank, i in enumerate(order):
        run = max(run, (m - rank) * ps[i]); adj[i] = min(1.0, run)
    return adj.tolist()

def boot_ci(x, fn=np.mean, n=10000):
    x = np.asarray(x, float)
    if len(x) < 2: return [float(x[0]), float(x[0])]
    idx = rng.integers(0, len(x), size=(n, len(x)))
    v = np.sort(fn(x[idx], axis=1))
    return [float(v[int(0.025 * n)]), float(v[int(0.975 * n)])]

def wilcoxon_p(d):
    d = np.asarray(d, float)
    if np.all(d == 0): return 1.0
    return float(stats.wilcoxon(d, zero_method='wilcox', alternative='two-sided', mode='auto').pvalue)

def rank_biserial(d):
    d = np.asarray(d, float); d = d[d != 0]
    if len(d) == 0: return 0.0
    r = stats.rankdata(np.abs(d)); return float((r[d > 0].sum() - r[d < 0].sum()) / r.sum())

def wilson(k, n, z=1.959964):
    if n == 0: return [0.0, 1.0]
    p = k / n; den = 1 + z * z / n; c = (p + z * z / (2 * n)) / den; h = z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n)) / den
    return [max(0.0, c - h), min(1.0, c + h)]

def tost_paired(d, margin):
    d = np.asarray(d, float); n = len(d); m = d.mean(); se = d.std(ddof=1) / math.sqrt(n)
    if se == 0: return (0.0 if abs(m) < margin else 1.0)
    p1 = 1 - stats.t.cdf((m + margin) / se, n - 1); p2 = stats.t.cdf((m - margin) / se, n - 1)
    return float(max(p1, p2))

def q(x, p): return float(np.percentile(np.asarray(x, float), p))
KIND = {1: 'water', 2: 'obstacle', 3: 'drop', 4: 'fire'}
COND = {0: 'online', 1: 'slow link', 2: 'server unreachable', 3: 'no access point'}

# ---------------------------------------------------------------- E1 behaviour checks
e1 = {}
for f in sorted(glob.glob(os.path.join(R, 'e1_*.csv'))):
    name = os.path.basename(f)[3:-4]; rows = []
    for line in open(f):
        p = line.rstrip('\n').split(',', 3)
        if len(p) == 4 and p[0] == 'CHECK' and p[2] in ('PASS', 'FAIL'): rows.append({'id': p[1], 'verdict': p[2], 'detail': p[3]})
    e1[name] = {'n': len(rows), 'passed': sum(r['verdict'] == 'PASS' for r in rows), 'failed': [r['id'] for r in rows if r['verdict'] == 'FAIL'], 'rows': rows}
S['e1'] = e1

# ---------------------------------------------------------------- E2 warning latency
d = pd.read_csv(os.path.join(R, 'e2.csv'), header=None, names=['e', 'build', 'seed', 'cond', 'kind', 'lat'])
e2 = {'n_trials': int(len(d)), 'missed': int((d.lat < 0).sum()), 'cells': {}, 'equiv': {}}
ps = []; keys = []
for c in range(4):
    for k in range(1, 5):
        cell = {}
        for b in ('design', 'single'):
            x = d[(d.build == b) & (d.cond == c) & (d.kind == k)]
            cell[b] = {'n': int(len(x)), 'median': q(x.lat, 50), 'p95': q(x.lat, 95), 'p99': q(x.lat, 99), 'max': float(x.lat.max()), 'min': float(x.lat.min()), 'over1s': int((x.lat > 1000).sum())}
        ps95 = d[(d.cond == c) & (d.kind == k)].groupby(['build', 'seed']).lat.quantile(0.95).unstack(0)
        diff = (ps95['single'] - ps95['design']).values
        cell['diff_p95_mean'] = float(diff.mean()); cell['diff_p95_ci'] = boot_ci(diff); cell['p'] = wilcoxon_p(diff); cell['rb'] = rank_biserial(diff); cell['seeds_pos'] = int((diff > 0).sum())
        ps.append(cell['p']); keys.append(f'{c}_{k}'); e2['cells'][f'{c}_{k}'] = cell
for key, hp in zip(keys, holm(ps)): e2['cells'][key]['holm'] = hp
ps = []; keys = []
for k in range(1, 5):
    med = d[(d.build == 'design') & (d.kind == k)].groupby(['cond', 'seed']).lat.median().unstack(0)
    for c in (1, 2, 3):
        diff = (med[c] - med[0]).values
        e2['equiv'][f'{c}_{k}'] = {'mean': float(diff.mean()), 'ci': boot_ci(diff), 'tost_p': tost_paired(diff, 10.0), 'maxabs': float(np.abs(diff).max())}
        ps.append(e2['equiv'][f'{c}_{k}']['tost_p']); keys.append(f'{c}_{k}')
for key, hp in zip(keys, holm(ps)): e2['equiv'][key]['holm'] = hp
e2['equiv_n_sig'] = int(sum(v['holm'] < 0.05 for v in e2['equiv'].values())); e2['equiv_n'] = len(e2['equiv'])
e2['equiv_ci_absmax'] = float(max(max(abs(v['ci'][0]), abs(v['ci'][1])) for v in e2['equiv'].values()))
# extension added after the main grid: 30 more seeds of the design arm (same protocol), all 40 seeds analysed together
ext_files = sorted(glob.glob(os.path.join(R, 'e2_ext_*.csv')))
if ext_files:
    dx = pd.concat([d[d.build == 'design']] + [pd.read_csv(f, header=None, names=['e', 'build', 'seed', 'cond', 'kind', 'lat']) for f in ext_files])
    e2['ext'] = {'seeds': int(dx.seed.nunique()), 'n_trials': int(len(dx)), 'max': float(dx.lat.max()), 'missed': int((dx.lat < 0).sum()), 'equiv': {}}
    ps = []; keys = []
    for k in range(1, 5):
        med = dx[dx.kind == k].groupby(['cond', 'seed']).lat.median().unstack(0)
        for c in (1, 2, 3):
            diff = (med[c] - med[0]).values
            e2['ext']['equiv'][f'{c}_{k}'] = {'mean': float(diff.mean()), 'ci': boot_ci(diff), 'tost_p': tost_paired(diff, 10.0)}
            ps.append(e2['ext']['equiv'][f'{c}_{k}']['tost_p']); keys.append(f'{c}_{k}')
    for key, hp in zip(keys, holm(ps)): e2['ext']['equiv'][key]['holm'] = hp
    e2['ext']['n_sig'] = int(sum(v['holm'] < 0.05 for v in e2['ext']['equiv'].values()))
    e2['ext']['holm_max'] = float(max(v['holm'] for v in e2['ext']['equiv'].values()))
    e2['ext']['mean_absmax'] = float(max(abs(v['mean']) for v in e2['ext']['equiv'].values()))
    e2['ext']['ci_absmax'] = float(max(max(abs(v['ci'][0]), abs(v['ci'][1])) for v in e2['ext']['equiv'].values()))
    e2['ext']['p95_by_cond'] = {COND[c]: q(dx[dx.cond == c].lat, 95) for c in range(4)}
e2['equiv_all_holm_max'] = float(max(v['holm'] for v in e2['equiv'].values()))
e2['equiv_maxabs_mean'] = float(max(abs(v['mean']) for v in e2['equiv'].values()))
des = d[d.build == 'design']; sin = d[d.build == 'single']
e2['design_by_kind'] = {KIND[k]: {'median': q(des[des.kind == k].lat, 50), 'p95': q(des[des.kind == k].lat, 95), 'max': float(des[des.kind == k].lat.max()), 'min': float(des[des.kind == k].lat.min())} for k in range(1, 5)}
e2['design_max'] = float(des.lat.max()); e2['single_max'] = float(sin.lat.max())
e2['single_over1s_frac'] = {COND[c]: float((sin[sin.cond == c].lat > 1000).mean()) for c in range(4)}
e2['design_over1s'] = int((des.lat > 1000).sum())
e2['single_p95_by_cond'] = {COND[c]: q(sin[sin.cond == c].lat, 95) for c in range(4)}
e2['design_p95_by_cond'] = {COND[c]: q(des[des.cond == c].lat, 95) for c in range(4)}
s = pd.read_csv(os.path.join(R, 'e2_sens.csv'), header=None, names=['e', 'build', 'seed', 'cond', 'kind', 'lat'])
sens = {}
for b, x in s.groupby('build'):
    sens[b] = {'n': int(len(x)), 'median': q(x.lat, 50), 'p95': q(x.lat, 95), 'max': float(x.lat.max()), 'p95_by_cond': {COND[c]: q(x[x.cond == c].lat, 95) for c in range(4)},
               'median_by_kind': {KIND[k]: q(x[x.kind == k].lat, 50) for k in range(1, 5)}, 'over1s_frac': float((x.lat > 1000).mean())}
e2['sens'] = sens
S['e2'] = e2

# ---------------------------------------------------------------- E3 debounce
lines = open(os.path.join(R, 'e3.csv')).read().splitlines()
A = pd.DataFrame([l.split(',') for l in lines if l.startswith('E3A')], columns=['e', 'build', 'seed', 'kind', 'dur', 'hit', 'n']).astype({'seed': int, 'kind': int, 'dur': float, 'hit': int, 'n': int})
e3 = {'a': {}, 'b': {}, 'c': {}}
for b in ('design', 'no_debounce'):
    e3['a'][b] = {}
    for k in range(1, 5):
        g = A[(A.build == b) & (A.kind == k)].groupby('dur')[['hit', 'n']].sum()
        pts = [{'dur': float(dur), 'hit': int(r.hit), 'n': int(r.n), 'p': float(r.hit / r.n), 'ci': wilson(int(r.hit), int(r.n))} for dur, r in g.iterrows()]
        d50 = None; dfull = None; dzero = None
        for i in range(1, len(pts)):
            if pts[i - 1]['p'] < 0.5 <= pts[i]['p'] and d50 is None:
                d50 = pts[i - 1]['dur'] + (0.5 - pts[i - 1]['p']) / (pts[i]['p'] - pts[i - 1]['p']) * (pts[i]['dur'] - pts[i - 1]['dur'])
        for p_ in pts:
            if p_['p'] == 0: dzero = p_['dur']
        for p_ in pts:
            if p_['p'] == 1.0 and all(z['p'] == 1.0 for z in pts if z['dur'] >= p_['dur']): dfull = p_['dur']; break
        if pts[0]['p'] >= 0.5: d50 = pts[0]['dur']
        e3['a'][b][KIND[k]] = {'points': pts, 'd50': d50, 'longest_ignored': dzero, 'shortest_always': dfull}
B = pd.DataFrame([l.split(',') for l in lines if l.startswith('E3B')], columns=['e', 'build', 'seed', 'pg', 'episodes', 'events']).astype({'seed': int, 'pg': float, 'episodes': int, 'events': int})
ps = []; keys = []
for pg, g in B.groupby('pg'):
    w = g.pivot(index='seed', columns='build', values='episodes') * 2.0      # 30 min runs -> per hour
    diff = (w['no_debounce'] - w['design']).values
    e3['b'][f'{pg:g}'] = {'design_mean': float(w['design'].mean()), 'design_ci': boot_ci(w['design'].values), 'no_debounce_mean': float(w['no_debounce'].mean()), 'no_debounce_ci': boot_ci(w['no_debounce'].values),
                         'ratio': float(w['no_debounce'].mean() / w['design'].mean()) if w['design'].mean() > 0 else None, 'p': wilcoxon_p(diff), 'seeds_pos': int((diff > 0).sum()),
                         'design_seeds': w['design'].tolist(), 'no_debounce_seeds': w['no_debounce'].tolist()}
    ps.append(e3['b'][f'{pg:g}']['p']); keys.append(f'{pg:g}')
for key, hp in zip(keys, holm(ps)): e3['b'][key]['holm'] = hp
C = pd.DataFrame([l.split(',') for l in lines if l.startswith('E3C')], columns=['e', 'build', 'seed', 'limit', 'v', 'pm', 'lat', 'dist']).astype({'seed': int, 'limit': int, 'v': float, 'pm': float, 'lat': float, 'dist': float})
C['ok'] = (C.dist > 3.05)
C['react'] = np.where(C.ok, (C.dist - 3.0) / (C.v * 100.0), 0.0)        # seconds left before the sensor reaches the object
for (b, lim, v, pm), g in C.groupby(['build', 'limit', 'v', 'pm']):
    gg = g[g.ok]
    e3['c'][f'{b}|{lim}|{v:g}|{pm:g}'] = {'n': int(len(g)), 'warned': int(g.ok.sum()), 'warned_frac': float(g.ok.mean()), 'warned_ci': wilson(int(g.ok.sum()), int(len(g))),
                                          'dist_mean': float(gg.dist.mean()) if len(gg) else None, 'dist_sd': float(gg.dist.std()) if len(gg) > 1 else None, 'dist_p5': q(gg.dist, 5) if len(gg) else None,
                                          'lat_median': q(gg.lat, 50) if len(gg) else None, 'time_left_median': q(g.react, 50), 'time_left_p5': q(g.react, 5)}
S['e3'] = e3

# ---------------------------------------------------------------- E4 delivery
cols = 'e build seed outage loss raised got sos_r sos_d dup med p95 mx qfail posts maxwait'.split()
d = pd.read_csv(os.path.join(R, 'e4.csv'), header=None, names=cols)
d['ratio'] = d.got / d.raised; d['sos_ratio'] = np.where(d.sos_r > 0, d.sos_d / d.sos_r.clip(lower=1), np.nan)
e4 = {'cells': {}, 'tests': {}}
for (b, o, l), g in d.groupby(['build', 'outage', 'loss']):
    e4['cells'][f'{b}|{int(o)}'] = {'seeds': int(len(g)), 'raised': int(g.raised.sum()), 'delivered': int(g.got.sum()), 'ratio_mean': float(g.ratio.mean()), 'ratio_ci': boot_ci(g.ratio.values), 'ratio_min': float(g.ratio.min()),
                                    'sos_raised': int(g.sos_r.sum()), 'sos_delivered': int(g.sos_d.sum()), 'sos_ci': wilson(int(g.sos_d.sum()), int(g.sos_r.sum())), 'dup_rows': int(g.dup.sum()),
                                    'delay_median': float(g.med.median()), 'delay_p95': float(g.p95.median()), 'delay_max': float(g.mx.max()), 'queue_refusals': int(g.qfail.sum()), 'buffer_max': int(g.maxwait.max()), 'loss': float(l)}
ps = []; keys = []
for o in sorted(d[d.loss == 0].outage.unique()):
    w = d[(d.outage == o) & (d.loss == 0)].pivot(index='seed', columns='build', values='ratio')
    ws = d[(d.outage == o) & (d.loss == 0)].assign(lost=lambda z: z.sos_r - z.sos_d).pivot(index='seed', columns='build', values='lost')
    for other in ('no_store', 'plain_fifo'):
        diff = (w['design'] - w[other]).values; dl = (ws[other] - ws['design']).values
        e4['tests'][f'{other}|{int(o)}|ratio'] = {'diff_mean': float(diff.mean()), 'ci': boot_ci(diff), 'p': wilcoxon_p(diff), 'rb': rank_biserial(diff), 'seeds_pos': int((diff > 0).sum())}
        e4['tests'][f'{other}|{int(o)}|sos'] = {'diff_mean': float(dl.mean()), 'ci': boot_ci(dl), 'p': wilcoxon_p(dl), 'rb': rank_biserial(dl), 'seeds_pos': int((dl > 0).sum()), 'lost_total': int(ws[other].sum()), 'design_lost_total': int(ws['design'].sum())}
        ps += [e4['tests'][f'{other}|{int(o)}|ratio']['p'], e4['tests'][f'{other}|{int(o)}|sos']['p']]; keys += [f'{other}|{int(o)}|ratio', f'{other}|{int(o)}|sos']
for key, hp in zip(keys, holm(ps)): e4['tests'][key]['holm'] = hp
e4['n_tests'] = len(ps)
e4['design_sos_total'] = [int(d[(d.build == 'design')].sos_d.sum()), int(d[(d.build == 'design')].sos_r.sum())]
e4['runs'] = int(len(d)); e4['hours'] = float(len(d) * 6)
S['e4'] = e4

# ---------------------------------------------------------------- E5 arbitration and SOS timing
lines = open(os.path.join(R, 'e5.csv')).read().splitlines()
A = pd.DataFrame([l.split(',') for l in lines if l.startswith('E5A')], columns=['e', 'build', 'seed', 'code', 'kind', 'lat']).astype({'seed': int, 'code': int, 'kind': int, 'lat': float})
A = A[~((A.code == 1) & (A.kind == 3))]          # the fault code is raised by removing the ground sensor, so a drop cannot follow it
e5 = {'a': {}, 'b': {}}
ps = []; keys = []
CODE = {0: 'ring', 1: 'fault'}
for (c, k), g in A.groupby(['code', 'kind']):
    cell = {}
    for b in ('design', 'no_hazard_first'):
        x = g[g.build == b].lat
        cell[b] = {'n': int(len(x)), 'missed': int((x < 0).sum()), 'median': q(x, 50), 'p95': q(x, 95), 'max': float(x.max())}
    w = g.groupby(['build', 'seed']).lat.median().unstack(0); diff = (w['no_hazard_first'] - w['design']).values
    cell.update({'diff_mean': float(diff.mean()), 'ci': boot_ci(diff), 'p': wilcoxon_p(diff), 'rb': rank_biserial(diff), 'seeds_pos': int((diff > 0).sum())})
    e5['a'][f'{CODE[c]}|{KIND[k]}'] = cell; ps.append(cell['p']); keys.append(f'{CODE[c]}|{KIND[k]}')
for key, hp in zip(keys, holm(ps)): e5['a'][key]['holm'] = hp
e5['a_design_max'] = float(A[A.build == 'design'].lat.max()); e5['a_abl_max'] = float(A[A.build == 'no_hazard_first'].lat.max())
e5['a_design_median'] = q(A[A.build == 'design'].lat, 50); e5['a_abl_median'] = q(A[A.build == 'no_hazard_first'].lat, 50)
B = pd.DataFrame([l.split(',') for l in lines if l.startswith('E5B')], columns=['e', 'build', 'seed', 'cond', 'heard', 'stored', 'sent', 'help']).astype({'seed': int, 'cond': int, 'heard': float, 'stored': float, 'sent': float, 'help': float})
B = B[B.build == 'design']
for c, g in B.groupby('cond'):
    e5['b'][COND[c]] = {'n': int(len(g)), **{m: {'median': q(g[m], 50), 'p95': q(g[m], 95), 'max': float(g[m].max()), 'missing': int((g[m] < 0).sum())} for m in ('heard', 'stored', 'sent', 'help')}}
S['e5'] = e5

# ---------------------------------------------------------------- E6 long runs
cols = 'e build seed days millis_end raised delivered sos_r sos_d probes missed worst_ms qf_signal qf_event posts probe_ms buffer_max'.split()
d = pd.read_csv(os.path.join(R, 'e6.csv'), header=None, names=cols)
S['e6'] = {'seeds': int(len(d)), 'days_each': float(d.days.iloc[0]), 'rows': d.drop(columns=['e', 'build']).to_dict('records'), 'raised': int(d.raised.sum()), 'delivered': int(d.delivered.sum()),
           'sos': [int(d.sos_d.sum()), int(d.sos_r.sum())], 'probes': int(d.probes.sum()), 'missed': int(d.missed.sum()), 'worst_ms': float(d.worst_ms.max()), 'queue_refusals': int(d.qf_signal.sum() + d.qf_event.sum()),
           'counted_raised': int(d.raised.sum() - len(d)), 'posts': int(d.posts.sum()), 'probe_ms': [float(d.probe_ms.min()), float(d.probe_ms.max())], 'buffer_max': int(d.buffer_max.max()), 'sim_days': float(d.days.sum())}

# ---------------------------------------------------------------- E8 loop period
lines = open(os.path.join(R, 'e8.csv')).read().splitlines()
E = pd.DataFrame([l.split(',') for l in lines if l.startswith('E8,')], columns=['e', 'build', 'seed', 'scene', 'n', 'mean', 'median', 'p95', 'p99', 'max']).astype({'seed': int, 'n': int, 'mean': float, 'median': float, 'p95': float, 'p99': float, 'max': float})
S['e8'] = {f'{b}|{sc}': {'n': int(g.n.iloc[0]), 'mean': float(g['mean'].mean()), 'median': float(g['median'].mean()), 'p95': float(g.p95.mean()), 'p99': float(g.p99.mean()), 'max': float(g['max'].max())} for (b, sc), g in E.groupby(['build', 'scene'])}
T = [int(l.split(',')[2]) for l in lines if l.startswith('E8T')]
S['e8']['trace_n'] = len(T)

# ---------------------------------------------------------------- E7 server
e7 = {}
for f in sorted(glob.glob(os.path.join(R, 'e7_server_*.csv'))):
    name = os.path.basename(f)[10:-4]; rows = []
    for line in open(f):
        p = line.rstrip('\n').split(',', 4)
        if len(p) == 5 and p[0] == 'SRV': rows.append({'id': p[2], 'verdict': p[3], 'detail': p[4]})
    e7[name] = {'n': len(rows), 'passed': sum(r['verdict'] == 'PASS' for r in rows), 'failed': [r['id'] for r in rows if r['verdict'] == 'FAIL'], 'rows': rows}
tf = os.path.join(R, 'e7_timing.json')
if os.path.exists(tf): e7['timing'] = json.load(open(tf))
S['e7'] = e7
ef = os.path.join(R, 'e9_e2e.json')
if os.path.exists(ef): S['e9'] = json.load(open(ef))
df = os.path.join(R, 'derived.json')
if os.path.exists(df): S['derived'] = json.load(open(df))

json.dump(S, open(os.path.join(R, 'summary.json'), 'w'), indent=1)
print('summary written; keys:', list(S.keys()))

#!/usr/bin/env python3
"""Host test: response time of the project's PHP server against the amount of stored telemetry.
The database is pre-filled directly (one row per 3 s, as the stick sends), then requests are timed over HTTP.
usage: server_timing.py <port> <server_dir>   -> ../results/e7_timing.json"""
import sys, json, time, glob, os, sqlite3, random, statistics, urllib.request, http.cookiejar, platform, subprocess
port, sdir = int(sys.argv[1]), sys.argv[2]
BASE = f'http://127.0.0.1:{port}'; KEY = 'bench-device-key-000001'
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'server_tests.py')).read().split('def telemetry')[0].split("port, sdir, label")[0])
def reset():
    for f in glob.glob(os.path.join(sdir, 'data', '*.sqlite*')) + glob.glob(os.path.join(sdir, 'data', 'alerts.lock')): os.remove(f)
def post(body):
    req = urllib.request.Request(BASE + '/push.php', data=json.dumps(body).encode(), headers={'Content-Type': 'application/json', 'X-Device-Key': KEY})
    t = time.perf_counter(); r = urllib.request.urlopen(req, timeout=30); r.read(); return (time.perf_counter() - t) * 1000
def body(i, ev=()):
    return {'fw': '3.1', 'up': 100 + i, 'cm': 120.0, 'mm': 120, 'tof_ok': True, 'us_ok': True, 'flame': 4095, 'soil': 3900, 'dry': 3900, 'obstacle': False, 'drop': False, 'fire': False, 'water': False,
            'hazard': 0, 'clock_ok': True, 'voice_ok': True, 'rssi': -60, 'cmd_done': 0, 'gps': {'sats': 8, 'hdop': 1.1, 'lat': 22.9006 + i * 1e-6, 'lng': 89.5024, 'age': 0, 'speed': 3.0}, 'events': list(ev)}
op = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(http.cookiejar.CookieJar()))
def api(a, params=''):
    req = urllib.request.Request(f'{BASE}/api.php?a={a}{params}', headers={'X-Requested-With': 'dashboard'})
    t = time.perf_counter(); r = op.open(req, timeout=60); n = len(r.read()); return (time.perf_counter() - t) * 1000, n
def login():
    r = urllib.request.Request(f'{BASE}/api.php?a=login', data=json.dumps({'password': 'bench-pass-01'}).encode(), headers={'Content-Type': 'application/json', 'X-Requested-With': 'dashboard'}); op.open(r, timeout=10).read()
def summ(x): x = sorted(x); return {'n': len(x), 'median': statistics.median(x), 'p95': x[int(0.95 * (len(x) - 1))], 'max': x[-1]}
reset(); post(body(0)); login()
db = glob.glob(os.path.join(sdir, 'data', '*.sqlite'))[0]
out = {'machine': platform.processor() or platform.machine(), 'cpus': os.cpu_count(), 'php': subprocess.run(['php', '-r', 'echo PHP_VERSION;'], capture_output=True, text=True).stdout,
       'sqlite': sqlite3.sqlite_version, 'rows_per_day': 28800, 'sizes': []}
now = int(time.time()); have = 0; rnd = random.Random(7)
for days in (0, 1, 7, 30, 90):
    want = days * 28800
    if want > have:
        con = sqlite3.connect(db); con.execute('PRAGMA synchronous=OFF')
        con.executemany('INSERT INTO telemetry(t,cm,mm,fire,water,hazard,lat,lng,speed,sats,hdop,rssi,rtt,demo) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,0)',
                        ((now - 10 - 3 * k, 120.0, 120, 0, 0, 0, 22.9006 + rnd.uniform(-1e-3, 1e-3), 89.5024 + rnd.uniform(-1e-3, 1e-3), 3.0, 8, 1.1, -60, 300) for k in range(have, want)))
        # events: about 60 per day of use
        con.executemany('INSERT OR IGNORE INTO events(uid,t,type,lat,lng,detail,received,notify,tries,ack) VALUES(?,?,?,?,?,?,?,1,1,NULL)',
                        ((f'fill-{k}', now - 10 - 1440 * k, 'obstacle', 22.9006, 89.5024, '', now) for k in range(have // 480, want // 480)))
        con.commit(); con.close(); have = want
    size_mb = os.path.getsize(db) / 1e6
    for _ in range(5): post(body(1)); api('state')
    p = [post(body(i)) for i in range(200)]
    pe = [post(body(i, [{'uid': f'ev-{days}-{i}', 'type': 'obstacle', 'ago': 1}])) for i in range(100)]
    st = [api('state')[0] for _ in range(100)]
    today = time.strftime('%Y-%m-%d'); hi = [api('history', f'&day={today}') for _ in range(10)]
    out['sizes'].append({'days': days, 'telemetry_rows': have, 'db_mb': size_mb, 'push': summ(p), 'push_with_event': summ(pe), 'state': summ(st), 'history': summ([h[0] for h in hi]), 'history_bytes': hi[0][1]})
    s = out['sizes'][-1]; print(days, have, f"{size_mb:.1f} MB push {s['push']['median']:.2f}/{s['push']['p95']:.2f} ms  event {s['push_with_event']['median']:.2f}  state {s['state']['median']:.2f}/{s['state']['p95']:.2f}  history {s['history']['median']:.1f} ms {s['history_bytes']} B", flush=True)
json.dump(out, open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'results', 'e7_timing.json'), 'w'), indent=1)

#!/usr/bin/env python3
"""Tests of the project's own PHP server (push.php, api.php) over HTTP on this machine.
usage: server_tests.py <port> <server_dir> <label>   -> prints CSV lines  SRV,<label>,<id>,<PASS|FAIL>,<detail>"""
import sys, json, time, glob, os, math, random, sqlite3, urllib.request, urllib.error, http.cookiejar

port, sdir, label = int(sys.argv[1]), sys.argv[2], sys.argv[3]
BASE = f'http://127.0.0.1:{port}'
KEY = 'bench-device-key-000001'
PW = 'bench-pass-01'

def reset():
    for f in glob.glob(os.path.join(sdir, 'data', '*.sqlite*')) + glob.glob(os.path.join(sdir, 'data', 'alerts.lock')):
        os.remove(f)

def dbfile():
    return glob.glob(os.path.join(sdir, 'data', '*.sqlite'))[0]

def rows(sql, args=()):
    con = sqlite3.connect(dbfile()); con.row_factory = sqlite3.Row
    try: return [dict(r) for r in con.execute(sql, args)]
    finally: con.close()

def push(body=None, key=KEY, raw=None, method='POST'):
    data = raw if raw is not None else json.dumps(body).encode()
    req = urllib.request.Request(BASE + '/push.php', data=data if method == 'POST' else None, method=method,
                                 headers={'Content-Type': 'application/json', 'X-Device-Key': key})
    try:
        with urllib.request.urlopen(req, timeout=10) as r: return r.status, json.loads(r.read() or b'null')
    except urllib.error.HTTPError as e:
        return e.code, json.loads(e.read() or b'null')

def telemetry(lat=None, lng=None, events=(), cmd_done=0, age=0, **kw):
    g = {'sats': 8, 'hdop': 1.1}
    if lat is not None: g.update(lat=lat, lng=lng, age=age, speed=3.0)
    b = {'fw': '3.x', 'up': 100, 'cm': 120.0, 'mm': 120, 'tof_ok': True, 'flame': 4095, 'soil': 3900, 'dry': 3900,
         'obstacle': False, 'drop': False, 'fire': False, 'water': False, 'hazard': 0, 'clock_ok': True, 'voice_ok': True,
         'rssi': -60, 'cmd_done': cmd_done, 'gps': g, 'events': list(events)}
    b.update(kw)
    return b

class Dash:
    def __init__(self):
        self.jar = http.cookiejar.CookieJar()
        self.op = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(self.jar))
    def call(self, a, body=None, hdr=True):
        h = {'Content-Type': 'application/json'}
        if hdr: h['X-Requested-With'] = 'dashboard'
        req = urllib.request.Request(BASE + '/api.php?a=' + a, data=None if body is None else json.dumps(body).encode(), headers=h if body is not None else {})
        try:
            with self.op.open(req, timeout=10) as r:
                txt = r.read()
                try: return r.status, json.loads(txt)
                except Exception: return r.status, txt.decode()
        except urllib.error.HTTPError as e:
            return e.code, json.loads(e.read() or b'null')
    def login(self, pw=PW): return self.call('login', {'password': pw})

def out(cid, ok, detail):
    print(f'SRV,{label},{cid},{"PASS" if ok else "FAIL"},{detail}', flush=True)

def offset(lat, lng, north_m):
    return lat + north_m / 111320.0, lng

def main():
    reset()
    # S01 access control on the device endpoint
    a = push(telemetry(), key='wrong-key-xxxxxxxxxxxx')[0]; b = push(method='GET')[0]; c = push(raw=b'{not json')[0]; d = push(telemetry())[0]
    out('S01', (a, b, c, d) == (401, 405, 400, 200), f'wrong key {a}; GET {b}; malformed body {c}; valid request {d}')
    # S02 telemetry stored and visible to a signed-in dashboard only
    dsh = Dash(); s0 = dsh.call('state')[0]; bad = dsh.login('nope')[0]; nox = dsh.call('login', {'password': PW}, hdr=False)[0]; good = dsh.login()[0]
    st, js = dsh.call('state')
    n = rows('SELECT COUNT(*) n FROM telemetry')[0]['n']
    out('S02', s0 == 401 and bad == 401 and nox == 403 and good == 200 and st == 200 and js['online'] and n == 1,
        f'state without session {s0}; wrong password {bad}; cross-site form {nox}; sign-in {good}; state shows the stick online; {n} telemetry row')
    # S03 an event is stored once, however often it is sent
    ev = {'id': 'b00t1d-7', 'type': 'sos', 'ago': 0, 'lat': 22.9006, 'lng': 89.5024}
    r1 = push(telemetry(events=[ev]))[1]; r2 = push(telemetry(events=[ev]))[1]; r3 = push(telemetry(events=[ev]))[1]
    n = rows("SELECT COUNT(*) n FROM events WHERE uid='b00t1d-7'")[0]['n']
    out('S03', n == 1 and all('b00t1d-7' in r['stored'] for r in (r1, r2, r3)), f'same SOS sent 3 times: {n} row stored; acknowledged each time')
    # S04 late delivery keeps the time of the event
    t0 = int(time.time()); push(telemetry(events=[{'id': 'b00t1d-8', 'type': 'obstacle', 'ago': 200}]))
    r = rows("SELECT t, detail, received FROM events WHERE uid='b00t1d-8'")[0]
    out('S04', abs((r['received'] - r['t']) - 200) <= 1 and 'late' in r['detail'], f"event sent 200 s late is dated {r['received'] - r['t']} s before its arrival; note: {r['detail']}")
    # S05 unknown event kind is neither stored nor acknowledged
    rr = push(telemetry(events=[{'id': 'b00t1d-9', 'type': 'reboot_me', 'ago': 0}]))[1]
    out('S05', rr['stored'] == [] and not rows("SELECT 1 FROM events WHERE uid='b00t1d-9'"), 'unknown kind not stored, not acknowledged')
    # S06 settings reach the stick with a new version; out-of-range values are refused
    v0 = push(telemetry())[1]['cfg']['version']; code_bad = dsh.call('settings', {'obstacle_cm': 5000})[0]; code_ok = dsh.call('settings', {'obstacle_cm': 60, 'volume': 20})[0]
    cfg = push(telemetry())[1]['cfg']
    out('S06', code_bad == 400 and code_ok == 200 and cfg['obstacle_cm'] == 60 and cfg['volume'] == 20 and cfg['version'] == v0 + 1,
        f"out-of-range value refused ({code_bad}); 40 to 60 cm accepted; reply to the stick carries version {cfg['version']} (was {v0})")
    # S07 safe zone with hysteresis
    lat0, lng0 = 22.9006, 89.5024
    dsh.call('settings', {'zone_on': 1, 'zone_lat': lat0, 'zone_lng': lng0, 'zone_r': 100})
    seq = [90, 105, 112, 120, 105, 101, 95]; got = []
    for m in seq:
        la, ln = offset(lat0, lng0, m); before = rows("SELECT COUNT(*) n FROM events WHERE type IN ('zone_out','zone_in')")[0]['n']
        push(telemetry(la, ln)); time.sleep(1.05)
        e = rows("SELECT type FROM events WHERE type IN ('zone_out','zone_in') ORDER BY id")
        got.append(e[-1]['type'] if len(e) > before else '-')
    out('S07', got == ['-', '-', '-', 'zone_out', '-', '-', 'zone_in'], 'radius 100 m; distances ' + ' '.join(map(str, seq)) + ' m gave ' + ' '.join(got))
    # S08 hysteresis against position noise at the boundary (same positions, rule with and without margin)
    random.seed(7); dsh.call('settings', {'zone_on': 1, 'zone_lat': lat0, 'zone_lng': lng0, 'zone_r': 100}); push(telemetry(*offset(lat0, lng0, 50))); time.sleep(1.05)
    base = rows("SELECT COUNT(*) n FROM events WHERE type IN ('zone_out','zone_in')")[0]['n']
    plain = 0; outside = False; N = 600
    for i in range(N):
        m = 100 + random.gauss(0, 5)
        if (m > 100) != outside: outside = not outside; plain += 1
        push(telemetry(*offset(lat0, lng0, m)))
    n = rows("SELECT COUNT(*) n FROM events WHERE type IN ('zone_out','zone_in')")[0]['n'] - base
    out('S08', n <= plain / 10, f'{N} positions on the boundary with 5 m noise: {n} zone events stored; a rule without margin would give {plain}')
    dsh.call('settings', {'zone_on': 0})
    # S09 one command: delivered until reported done, then cleared
    dsh.call('ring', {}); r1 = push(telemetry())[1]['cmd']; r2 = push(telemetry())[1]['cmd']; r3 = push(telemetry(cmd_done=r1['id']))[1]['cmd']
    out('S09', r1 and r1['do'] == 'ring' and r2 == r1 and r3 is None, f"'ring' offered until the stick reported it done, then cleared")
    # S10 two commands close together
    ev = {'id': 'b00t1d-20', 'type': 'sos', 'ago': 0}; push(telemetry(events=[ev]))
    time.sleep(1.1 - (time.time() % 1.0)); dsh.call('ack', {}); time.sleep(0.3); dsh.call('ring', {})
    seen = []; done = 0
    for _ in range(4):
        c = push(telemetry(cmd_done=done))[1]['cmd']
        if c and c['id'] > done: seen.append(c['do']); done = c['id']
    out('S10', seen == ['help_coming', 'ring'], "answer to the SOS and 'ring' 0.3 s apart: the stick was offered " + (' then '.join(seen) if seen else 'nothing'))
    # S11 same second, first already fetched
    time.sleep(1.05 - (time.time() % 1.0)); dsh.call('ring', {}); c1 = push(telemetry(cmd_done=done))[1]['cmd']; d1 = c1['id'] if c1 else done
    dsh.call('ack', {}); same = int(time.time()) == d1 or True
    c2 = push(telemetry(cmd_done=d1))[1]['cmd']
    out('S11', bool(c2) and c2['do'] == 'help_coming' and c2['id'] > d1, "'ring' fetched, answer issued in the same second: " + (f"offered with a new number ({c2['id']} after {d1})" if c2 else f"not offered (same number {d1} as the command already done)"))
    # S12 offline and online events (OFFLINE_ALERT_AFTER set to 20 s in config.php for this test)
    push(telemetry(lat0, lng0)); t0 = time.time(); time.sleep(21.5); dsh.call('state')
    off = rows("SELECT type, notify FROM events WHERE type='offline'"); push(telemetry(lat0, lng0)); on = rows("SELECT type FROM events WHERE type='online'")
    out('S12', len(off) == 1 and off[0]['notify'] == 1 and len(on) == 1, f'no data for 21.5 s (limit set to 20 s): {len(off)} offline event marked for the family; next data: {len(on)} online event')
    # S13 sign-in rate limit (one counter for all clients; the wrong password of S02 counts)
    d2 = Dash(); codes = [d2.login('x%d' % i)[0] for i in range(11)]; first = codes.index(429) if 429 in codes else -1
    right = d2.login()[0]; still = dsh.call('state')[0]
    out('S13', first == 9 and right == 429 and still == 200, f'sign-in locked after 10 wrong passwords in 5 minutes ({first + 1} here plus 1 earlier); during the lock the right password gets {right}; a session opened before stays valid ({still})')

if __name__ == '__main__':
    main()

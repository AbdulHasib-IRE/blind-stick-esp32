#!/usr/bin/env python3
"""End-to-end session: firmware on the bench <-> real PHP server. Writes ../results/e9_e2e.json
usage: e2e.py <port> <server_dir>   (server started with make_test_server.sh)"""
import subprocess, json, glob, os, sqlite3, sys
here = os.path.dirname(os.path.abspath(__file__)); port, sdir = int(sys.argv[1]), sys.argv[2]
for f in glob.glob(os.path.join(sdir, 'data', '*.sqlite*')) + glob.glob(os.path.join(sdir, 'data', 'alerts.lock')): os.remove(f)
out = subprocess.run([os.path.join(here, '..', 'bench', 'out', 'design'), 'e9', '--queue', '--real', str(port), 'bench-device-key-000001', '--family', f'python3 {here}/family.py {port}'], capture_output=True, text=True).stdout
dev = json.loads(out)
con = sqlite3.connect(glob.glob(os.path.join(sdir, 'data', '*.sqlite'))[0]); con.row_factory = sqlite3.Row
ev = [dict(r) for r in con.execute('SELECT uid,type,ack,notify,lat FROM events ORDER BY id')]
tel = con.execute('SELECT COUNT(*) FROM telemetry').fetchone()[0]
latest = json.loads(con.execute("SELECT v FROM kv WHERE k='latest'").fetchone()[0]); settings = json.loads(con.execute("SELECT v FROM kv WHERE k='settings'").fetchone()[0])
types = [e['type'] for e in ev]
srv = {'event_rows': len(ev), 'event_types': types, 'unique_uids': len(set(e['uid'] for e in ev)), 'telemetry_rows': tel, 'sos_rows': types.count('sos'), 'sos_answered': sum(1 for e in ev if e['type'] == 'sos' and e['ack']),
       'sos_has_position': all(e['lat'] is not None for e in ev if e['type'] == 'sos'), 'us_lost_rows': types.count('us_lost'), 'latest_us_ok': latest.get('us_ok'), 'latest_fw': latest.get('fw'), 'settings_version': settings.get('version'), 'settings_obstacle_cm': settings.get('obstacle_cm')}
checks = {
 'boot event stored': 'boot' in types,
 'obstacle warned on the stick and stored': dev['obstacle_first_beep_ms'] > 0 and 'obstacle' in types,
 'SOS: heard code, stored once with position, delivery code': dev['sos_pulses'] == 4 and srv['sos_rows'] == 1 and srv['sos_has_position'],
 'family answer reached the stick (code and voice) and is recorded': dev['help_pulses'] == 3 and dev['help_voice'] and srv['sos_answered'] == 1,
 'two commands 0.2 s apart both executed': dev['two_commands_ring_beeps'] == 8 and dev['two_commands_answer_beeps'] == 1,
 'new limit applied on the stick': dev['limit_after_settings'] == 60 and dev['warns_at_50cm'] and srv['settings_obstacle_cm'] == 60,
 'front sensor failure reported': srv['us_lost_rows'] == 1 and srv['latest_us_ok'] is False,
 'every successful exchange stored one telemetry row': srv['telemetry_rows'] == dev['posts_ok'],
 'every event raised is stored once': srv['event_rows'] == dev['events_raised'] and srv['unique_uids'] == srv['event_rows'] and dev['buffer_left'] == 0,
}
res = {'device': dev, 'server': srv, 'checks': checks, 'passed': sum(checks.values()), 'n': len(checks)}
json.dump(res, open(os.path.join(here, '..', 'results', 'e9_e2e.json'), 'w'), indent=1)
print(json.dumps(res, indent=1))

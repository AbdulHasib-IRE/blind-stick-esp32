#!/usr/bin/env python3
"""Plays the family member on the dashboard API: family.py <port> <action>"""
import sys, json, time, urllib.request, http.cookiejar
port, action = sys.argv[1], sys.argv[2]
op = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(http.cookiejar.CookieJar()))
def call(a, body):
    r = urllib.request.Request(f'http://127.0.0.1:{port}/api.php?a={a}', data=json.dumps(body).encode(), headers={'Content-Type': 'application/json', 'X-Requested-With': 'dashboard'})
    return json.loads(op.open(r, timeout=10).read())
call('login', {'password': 'bench-pass-01'})
if action == 'ack': call('ack', {})
elif action == 'ring': call('ring', {})
elif action == 'ack2ring': call('ack', {}); time.sleep(0.2); call('ring', {})
elif action == 'limit60': call('settings', {'obstacle_cm': 60, 'volume': 20})

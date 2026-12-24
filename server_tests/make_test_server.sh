#!/bin/sh
# usage: make_test_server.sh <port> [single_slot]
# Copies ../web_dashboard to a scratch folder with test credentials and starts PHP's built-in server on 127.0.0.1.
# The test key and password below are for this local test only; never use them on a real server.
set -e
cd "$(dirname "$0")"; PORT=${1:-8131}; DIR=${TMPDIR:-/tmp}/stick_test_server_$PORT
rm -rf "$DIR"; cp -r ../web_dashboard "$DIR"
sed -i "s/const DASH_PASSWORD = 'change-me';/const DASH_PASSWORD = 'bench-pass-01';/; s/const DEVICE_KEY = 'change-me-device-key';/const DEVICE_KEY = 'bench-device-key-000001';/; s/const OFFLINE_ALERT_AFTER = 180;/const OFFLINE_ALERT_AFTER = 20; /" "$DIR/config.php"
echo "server folder: $DIR"
exec php -S 127.0.0.1:$PORT -t "$DIR"

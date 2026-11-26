#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
node --check web/app.js
g++ -std=c++11 -Wall -Wextra -Werror -Iinclude tests/measurement.cpp -o /tmp/flowmeter-measurement-test
/tmp/flowmeter-measurement-test
python3 scripts/embed_web.py
printf 'checks passed\n'

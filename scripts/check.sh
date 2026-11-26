#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
node --check web/app.js
node tests/ui.cjs
g++ -std=c++11 -Wall -Wextra -Werror -Iinclude tests/measurement.cpp -o /tmp/flowmeter-measurement-test
/tmp/flowmeter-measurement-test
g++ -std=c++11 -Wall -Wextra -Werror -Iinclude tests/journal.cpp -o /tmp/flowmeter-journal-test
/tmp/flowmeter-journal-test
python3 scripts/embed_web.py
printf 'checks passed\n'

#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
node --check web/app.js
node --check web/analysis.js
node tests/analysis.cjs
node tests/ui.cjs
python3 tests/test_usb_ui.py
g++ -std=c++11 -Wall -Wextra -Werror -Iinclude tests/measurement.cpp -o /tmp/flowmeter-measurement-test
/tmp/flowmeter-measurement-test
g++ -std=c++11 -Wall -Wextra -Werror -Iinclude tests/journal.cpp -o /tmp/flowmeter-journal-test
/tmp/flowmeter-journal-test
g++ -std=c++11 -Wall -Wextra -Werror -Iinclude tests/clock.cpp -o /tmp/flowmeter-clock-test
/tmp/flowmeter-clock-test
python3 scripts/embed_web.py
printf 'checks passed\n'

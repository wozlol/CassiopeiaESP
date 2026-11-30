#!/bin/sh
# Tests the Markdown table drawing on a computer. The table code is cut out of app_reader.c so the test runs the real thing.
set -e
cd "$(dirname "$0")"
mkdir -p /tmp/rdtest_build
python3 - <<'PY'
s = open('../app_reader.c').read()
a = s.index('static uint32_t u8next(')
b = s.index('}\n', a) + 2
t0 = s.index('// ---------- Markdown tables ----------')
t1 = s.index('// Turns the pack and Markdown flavoured text into the document:')
open('/tmp/rdtest_build/extracted.inc', 'w').write(s[a:b] + '\n' + s[t0:t1])
PY
cc -O1 -g -fsanitize=address,undefined -std=gnu11 -Wall -Wno-unused -I /tmp/rdtest_build -o /tmp/rdtest_build/tabletest table_test.c
/tmp/rdtest_build/tabletest "$@"

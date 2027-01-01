#!/usr/bin/env python3
"""Exercise the firmware's actual query strings against legacy and 0.322 state."""
import ast
import json
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
LITERAL = r'"(?:\\.|[^"\\])*"'


def queries():
    text = (ROOT / 'src/evcc_client.cpp').read_text()
    hour_source, poll_source = text.split('char jq[')[1:]

    def extract(source, first_arg):
        size = int(source.split(']', 1)[0])
        format_part = source.split('sizeof(jq),', 1)[1].split(first_arg, 1)[0]
        return size, ''.join(map(ast.literal_eval, re.findall(LITERAL, format_part)))

    hour_size, hour = extract(hour_source, '(long long)dayStart')
    poll_size, poll = extract(poll_source, 'lps.c_str()')
    grid = ast.literal_eval(re.search(LITERAL, (ROOT / 'src/grid_price.h').read_text().split('JQ = ', 1)[1])[0])
    assert len(hour.replace('%lld', '-9223372036854775808').encode()) < hour_size
    assert len((poll % (','.join(['255'] * 6), grid)).encode()) < poll_size
    t0 = 1798761600
    hour = hour.replace('%lld', '%d') % (t0, t0 + 86400, t0, t0)
    return t0, poll % ('0', grid), hour


def main():
    t0, poll, hour = queries()
    raw = [[t0 + 3600, 4000], [t0 + 4500, 4000], [t0 + 86400, 8000]]
    old = {'solar': {'today': {'energy': 4000}, 'tomorrow': {'energy': 6000}, 'scale': 0.5, 'timeseries': raw}}
    adjusted = {'solar': [[ts, w / 2] for ts, w in raw], 'solarDetails': {'scale': 0.5, 'days': [{'energy': 2000}, {'energy': 3000}]}}
    unadjusted = {'solar': raw, 'solarDetails': {'scale': 0.5, 'days': [{'energy': 4000}, {'energy': 6000}]}}
    missing = {'solar': raw, 'solarDetails': {'scale': 0.5, 'days': [{'energy': 0}]}}
    cases = [(old, True), (old, False), (adjusted, True), (unadjusted, False), (missing, False), ({}, False)]
    data = [{'loadpoints': [{}], 'forecast': forecast, 'solarAdjusted': enabled} for forecast, enabled in cases]
    program = 'map({fc:((' + poll + ').fc), hour:(' + hour + ')})'
    if sys.argv[1:] == ['--gh-gojq']:
        # Optional local fallback when jq is unavailable. Only synthetic data and a read-only API call.
        expr = json.dumps(data, separators=(',', ':')) + '|' + program + '|tojson'
        call = subprocess.run(['gh', 'api', 'meta', '--jq', expr], check=True, text=True, capture_output=True)
    else:
        call = subprocess.run(['jq', '-c', program], input=json.dumps(data), check=True, text=True, capture_output=True)
    checks = json.loads(call.stdout)
    assert checks[0]['fc'][:3] == [4000, 6000, 0.5], checks[0]
    assert checks[0]['hour'] == [[1, 1000]], checks[0]
    assert checks[1]['hour'] == [[1, 2000]], checks[1]
    assert checks[2]['fc'] == [2000, 3000, 0.5, True], checks[2]
    assert checks[2]['hour'] == [[1, 1000]], checks[2]
    assert checks[3]['fc'] == [4000, 6000, None, True], checks[3]
    assert checks[3]['hour'] == [[1, 2000]], checks[3]
    assert checks[4]['fc'][:2] == [0, None], checks[4]
    assert checks[5]['fc'][:2] == [None, None] and checks[5]['hour'] == [], checks[5]
    print('Solar forecast: 6 fixtures pass (daily and hourly production queries)')


if __name__ == '__main__':
    main()

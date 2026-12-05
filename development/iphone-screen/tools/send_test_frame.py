#!/usr/bin/env python3
"""POST an existing 240x240 or 480x480 baseline JPEG to a real receiver (no discovery)."""
import argparse
import json
import pathlib
import time
import urllib.request

parser = argparse.ArgumentParser()
parser.add_argument('jpeg', type=pathlib.Path)
parser.add_argument('--host', default='http://192.168.4.1:8080')
args = parser.parse_args()
body = args.jpeg.read_bytes()
if not 4 <= len(body) <= 262144:
    raise SystemExit('Frame exceeds protocol size limit')
with urllib.request.urlopen(args.host + '/info', timeout=3) as response:
    info = json.load(response)
if info.get('protocol') != 1 or info.get('device') != 'Mosaico-Screen':
    raise SystemExit('Unexpected device')
request = urllib.request.Request(args.host + '/frame', body,
    {'Content-Type': 'image/jpeg'}, method='POST')
start = time.monotonic()
with urllib.request.urlopen(request, timeout=5) as response:
    acknowledgement = response.read()
    if acknowledgement not in (b'displayed', b'queued'):
        raise SystemExit('Receiver rejected the frame')
if acknowledgement == b'queued':
    # Stop other broadcasters before this isolated renderer test.
    before = info.get('displayed', 0)
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        with urllib.request.urlopen(args.host + '/info', timeout=3) as response:
            current = json.load(response)
        if current.get('displayed', 0) > before:
            break
        time.sleep(0.05)
    else:
        raise SystemExit('Queued frame did not reach the LCD within five seconds')
print('Receiver acknowledged display completion in %.3f s' % (time.monotonic() - start))
print('Check the physical display for correct orientation and RGB colors.')

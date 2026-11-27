#!/usr/bin/env python3
"""Verify the exact compiled bridge marker without assuming #US byte alignment."""
from pathlib import Path
import sys

MARKER='Decky item transfer bridge started'.encode('utf-16le')

def marker_offset(data):
    offset=data.find(MARKER)
    if offset<0:raise ValueError('Bridge marker missing')
    return offset

if __name__=='__main__':
    try:print(f'Exact bridge marker verified at file offset {marker_offset(Path(sys.argv[1]).read_bytes())}')
    except (OSError,ValueError) as error:raise SystemExit(str(error))

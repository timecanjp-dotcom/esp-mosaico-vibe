#!/usr/bin/env python3
"""Enable documented simulator control; the official runner owns the process."""
import os, sys
binary=os.environ['MOSAICO_REAL_SIM']
args=sys.argv[1:]
if not any(arg in args for arg in ['--version','-V','--help','--capabilities']):
    args+=['--api-listen',os.environ['MOSAICO_SIM_API'],
           '--api-json',os.environ['MOSAICO_SIM_API_JSON']]
os.execv(binary,[binary,*args])

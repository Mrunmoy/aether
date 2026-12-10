#!/usr/bin/env python3
"""Relocatable installed launcher; requires only the Python standard library."""
from pathlib import Path
import runpy
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "share" / "aether_ipcgen"))
runpy.run_module("ipcgen", run_name="__main__")

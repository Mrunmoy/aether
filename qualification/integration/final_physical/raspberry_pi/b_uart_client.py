#!/usr/bin/env python3
"""Run the preserved generated UART client over borrowed SSH stdio descriptors."""
import hashlib
import importlib.util
import json
from pathlib import Path
import socket
import sys
import driver

root = Path(__file__).parent
spec = importlib.util.spec_from_file_location('b_uart_api', root/'echo_core.py')
api = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = api
spec.loader.exec_module(api)
result = driver.run(api, driver.Link(0, 1), 32)
result.update(host=socket.gethostname(), topology='Pi -> SSH stdio -> Ubuntu -> H743-B probe UART',
              scope='Aether-only generated UART interoperability; separate from combined B image',
              driver_sha256=hashlib.sha256((root/'driver.py').read_bytes()).hexdigest(),
              generated_sha256=hashlib.sha256((root/'echo_core.py').read_bytes()).hexdigest())
print(json.dumps(result), file=sys.stderr, flush=True)

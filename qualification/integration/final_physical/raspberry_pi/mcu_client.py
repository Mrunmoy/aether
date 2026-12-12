import importlib.util,json,sys
from pathlib import Path
import driver
p=Path(__file__).parent/'mcu_echo_core.py';spec=importlib.util.spec_from_file_location('mcu_api',p);api=importlib.util.module_from_spec(spec);sys.modules[spec.name]=api;spec.loader.exec_module(api)
result=driver.run(api,driver.Link(0,1),32)
result.update(topology='Raspberry Pi -> SSH stdio -> Ubuntu relay -> H743-A native USB CDC',host=__import__('socket').gethostname())
print(json.dumps(result),file=sys.stderr,flush=True)

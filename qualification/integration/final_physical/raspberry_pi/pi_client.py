import importlib.util,json,sys,socket
from pathlib import Path
from driver import Link
p=Path(__file__).parent/'echo_core.py';spec=importlib.util.spec_from_file_location('pi_api',p);api=importlib.util.module_from_spec(spec);sys.modules[spec.name]=api;spec.loader.exec_module(api)
link=Link(0,1);client=api.Client(77,capacity=2);link.send(client.negotiate());assert client.accept_frame(link.frame())=='negotiated'
for i in range(32):
 data=[(i+j)&255 for j in range(8)];ticket,frame=client.submit_copy({'data':data});link.send(frame);assert client.accept_frame(link.frame())==ticket;result=client.collect(ticket);assert result.state=='completed' and result.remote_status==7 and result.value=={'result':data}
 if i%4==0:
  link.send(client.send_note({'value':i}));assert client.accept_frame(link.frame())==('note',{'value':i})
print(json.dumps(dict(passed=True,host=socket.gethostname(),completed=32,notifications=8,sent=link.sent,received=link.received)),file=sys.stderr,flush=True)

import argparse,os,select,subprocess,time,tty,termios,fcntl,json
from pathlib import Path
import driver
p=argparse.ArgumentParser();p.add_argument('--host',required=True);p.add_argument('--device',required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args()
a.output.mkdir(exist_ok=False)
err=open(a.output/'pi-client.json','wb')
proc=subprocess.Popen(['ssh','-T','-o','BatchMode=yes',a.host,'python3 /tmp/aether-final-physical/mcu-client/mcu_client.py'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=err)
fd=os.open(a.device,os.O_RDWR|os.O_NOCTTY|os.O_NONBLOCK);previous=termios.tcgetattr(fd);fcntl.ioctl(fd,termios.TIOCEXCL);tty.setraw(fd);driver.assert_dtr(fd);termios.tcflush(fd,termios.TCIFLUSH)
os.set_blocking(proc.stdout.fileno(),False);os.set_blocking(proc.stdin.fileno(),False)
to_mcu=bytearray();to_pi=bytearray();sent=received=0;start=time.monotonic_ns()
try:
 while proc.poll() is None:
  assert time.monotonic_ns()-start<60_000_000_000,'finite relay timeout'
  r,w,_=select.select([fd,proc.stdout],[fd] if to_mcu else [],[],.01)
  if proc.stdout in r:
   data=os.read(proc.stdout.fileno(),4096)
   if data:to_mcu.extend(data)
  if fd in r:
   data=os.read(fd,4096)
   if data:to_pi.extend(data)
  if to_mcu:
   try:n=os.write(fd,to_mcu);del to_mcu[:n];sent+=n
   except BlockingIOError:pass
  if to_pi:
   try:n=os.write(proc.stdin.fileno(),to_pi);del to_pi[:n];received+=n
   except BlockingIOError:pass
 assert proc.wait()==0
 err.close();result=json.loads((a.output/'pi-client.json').read_text())
 assert result['status']=='passed' and sent==result['total_host_tx_bytes'] and received==result['total_host_rx_bytes_including_terminal']
 summary=dict(host=a.host,device=a.device,elapsed_ns=time.monotonic_ns()-start,pi_to_usb_bytes=sent,usb_to_pi_bytes=received,passed=True,topology='Pi -> SSH stdio -> Ubuntu relay -> H743-A native USB CDC')
 (a.output/'relay.json').write_text(json.dumps(summary,indent=2)+'\n');print(json.dumps(summary))
finally:
 if proc.poll() is None:proc.kill();proc.wait()
 termios.tcsetattr(fd,termios.TCSANOW,previous);os.close(fd);err.close()

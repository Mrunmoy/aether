#!/usr/bin/env python3
"""Build-only H743 qualification inputs. Never opens a probe, serial device or network."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import tarfile

ROOT=Path(__file__).resolve().parents[4]
WORKSPACE=Path('/home/mrumoy/sandbox/embedded/stm32f407-zephyr')
INPUTS={
 'freertos':('/home/mrumoy/sandbox/embedded/rtos/FreeRTOS/FreeRTOS/Source','6cd736cfeb90ad31223c3c74eb17be6c454863f8',[]),
 'threadx':('/home/mrumoy/sandbox/embedded/rtos/threadx','4b6e8100d932a3a67b34c6eb17f84f3bffb9e2ae',['CMakeLists.txt','common','ports/cortex_m7/gnu','utility/rtos_compatibility_layers/FreeRTOS','LICENSE.txt']),
 'zephyr':(str(WORKSPACE/'zephyr'),'4c6971ba90a3231092758d876d03f8d73b41554e',['CMakeLists.txt','Kconfig','Kconfig.constants','Kconfig.zephyr','LICENSE','LICENSES','README.license','SDK_VERSION','VERSION','version.h.in','west.yml','arch','boards','cmake','drivers','dts','include','kernel','lib','misc','modules','scripts','share','snippets','soc','submanifests','subsys']),
 'cmsis':(str(WORKSPACE/'modules/hal/cmsis'),'512cc7e895e8491696b61f7ba8066b4a182569b8',[]),
 'cmsis_6':(str(WORKSPACE/'modules/hal/cmsis_6'),'b2dfbe1a20bbd49c2d2c605073799671074bbb30',[]),
 'hal_stm32':(str(WORKSPACE/'modules/hal/stm32'),'02baa06ccea3304d1f65ec6550c68e5e300fcc58',[]),
}
def sha(path):return hashlib.sha256(path.read_bytes()).hexdigest()
def audit_vectors(binary,toolchain,platform):
 raw=binary.with_suffix('.vectors.bin')
 subprocess.run([str(toolchain/'bin/arm-none-eabi-objcopy'),'-O','binary','-j','.isr_vector',str(binary),str(raw)],check=True)
 values=struct.unpack('<16I',raw.read_bytes()[:64])
 symbols={v[2]:int(v[0],16) for line in subprocess.check_output([str(toolchain/'bin/arm-none-eabi-nm'),str(binary)],text=True).splitlines() if len(v:=line.split())==3}
 required={'Reset_Handler':1,'Fault_Handler':3}
 if platform!='smoke':required['SysTick_Handler']=15
 if platform in ('freertos','threadx'):required['PendSV_Handler']=14
 if platform=='freertos':required['SVC_Handler']=11
 for name,index in required.items():
  if values[index]!=(symbols[name]|1) or symbols[name]==symbols['Default_Handler']:raise RuntimeError('Invalid vector '+name)
 return {name:hex(values[index]) for name,index in required.items()}
def main():
 p=argparse.ArgumentParser(description=__doc__)
 p.add_argument('--platform',choices=['smoke','baremetal','freertos','threadx','zephyr','uart'],required=True)
 p.add_argument('--out',type=Path,required=True)
 g=p.add_mutually_exclusive_group(required=True);g.add_argument('--revision');g.add_argument('--development',action='store_true')
 p.add_argument('--cache',action='store_true')
 p.add_argument('--cpu-profile',action='store_true',help='Separate finite TIM2/native CPU residency image')
 p.add_argument('--jobs',type=int,default=2)
 p.add_argument('--seconds',type=int,default=10)
 p.add_argument('--toolchain',type=Path)
 p.add_argument('--cmake',default='/nix/store/7va01f1pa6bkxy2a869dx148ajxx16dd-cmake-3.31.6/bin/cmake')
 p.add_argument('--python',default=str(WORKSPACE/'.venv/bin/python3'))
 p.add_argument('--dtc',default='/nix/store/gmrsn4zmv9slvywpqwi2f5pikw29612a-dtc-1.7.2/bin/dtc')
 a=p.parse_args()
 if a.toolchain is None:
  a.toolchain=Path('/nix/store/8im8fi1g72flhxjqarv43ykdcdjcl5sw-gcc-arm-embedded-15.3.rel1' if a.platform=='zephyr' else '/nix/store/dz5r86ziyyqxasvqsf7fzd6ah0qmj095-gcc-arm-embedded-12.3.rel1')
 if a.out.exists() or a.seconds<1 or a.seconds>86400:p.error('Use a new output directory and duration1..86400s')
 if a.cpu_profile and (a.platform not in ('baremetal','freertos','threadx','zephyr') or a.seconds>60):p.error('CPU profiling requires a mixed platform and <=60 seconds')
 if not 1<=a.jobs<=2:p.error('jobs must be 1 or 2')
 out=a.out.resolve();out.mkdir(parents=True); env=os.environ.copy();env['PATH']=str(a.toolchain/'bin')+':'+env['PATH']
 manifest={'platform':a.platform,'cache_requested':a.cache,'duration_seconds':a.seconds,'development':a.development,'commands':[],'dependencies':{},'hardware_access':False,'cpu_profile':a.cpu_profile}
 def run(args,name,timeout=240):
  manifest['commands'].append([str(x) for x in args]);(out/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
  try:
   with (out/name).open('w') as log:subprocess.run([str(x) for x in args],stdout=log,stderr=subprocess.STDOUT,env=env,check=True,timeout=timeout)
  except (subprocess.CalledProcessError,subprocess.TimeoutExpired) as error:
   manifest['result']='BUILD_FAILED';manifest['failure']={'log':name,'error':str(error)}
   (out/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
   raise
 def unpack(archive,destination):
  destination.mkdir()
  with tarfile.open(archive) as t:t.extractall(destination,filter='data')
 def archive(repo,revision,destination,paths):
  subprocess.run(['git','-C',str(repo),'archive','--output='+str(destination),revision,*paths],check=True,timeout=90)
 manifest['revision']=os.environ['AETHER_COMBINED_REVISION']
 if a.revision and a.revision != manifest['revision']:p.error('fixture fingerprint mismatch')
 source_archive=out/'aether.tar'
 if True:  # Frozen local fixture layered onto checksum-verified published sources.
  with tarfile.open(source_archive,'w') as t:
   for path in ['LICENSE','core','protocol','aether-lite/portable','tools/ipcgen','tools/__init__.py','qualification/physical/h743']:
    if (ROOT/path).exists():t.add(ROOT/path,arcname=path,filter=lambda entry:None if '__pycache__' in entry.name or '/evidence/' in entry.name else entry)
 manifest['source_archive_sha256']=sha(source_archive);unpack(source_archive,out/'source')
 needed=set()
 if a.platform in INPUTS:needed.add(a.platform)
 if a.cache or a.platform=='zephyr':needed.add('cmsis')
 if a.platform=='zephyr':needed.update(['cmsis_6','hal_stm32'])
 for name in sorted(needed):
  repo,revision,paths=INPUTS[name];paths=list(paths)
  if name=='threadx' and a.cpu_profile:paths.append('utility/execution_profile_kit')
  file=out/(name+'.tar');archive(repo,revision,file,paths);unpack(file,out/name)
  manifest['dependencies'][name]={'repository':repo,'revision':revision,'archive_sha256':sha(file)}
 source=out/'source/qualification/physical/h743/platforms'; build=out/'firmware'
 args=[a.cmake,'-S',source,'-B',build,'-DAETHER_H743_DURATION_SECONDS='+str(a.seconds),'-DAETHER_H743_REVISION='+('development-' if a.development else '')+manifest['revision']]
 if a.cpu_profile:args+=['-DAETHER_H743_CPU_PROFILE=ON']
 if a.platform=='zephyr':
  args[2]=source/'zephyr';env.update(ZEPHYR_BASE=str(out/'zephyr'),ZEPHYR_TOOLCHAIN_VARIANT='gnuarmemb',GNUARMEMB_TOOLCHAIN_PATH=str(a.toolchain))
  args+=['-DBOARD=aether_h743','-DBUILD_VERSION='+INPUTS['zephyr'][1],'-DPython3_EXECUTABLE='+a.python,'-DDTC='+a.dtc,'-DZEPHYR_MODULES='+';'.join(str(out/n) for n in ['cmsis','cmsis_6','hal_stm32'])]
  configs=[]
  if a.cache:configs.append(str(source/'zephyr/cache.conf'))
  if a.cpu_profile:
   configs.append(str(source/'zephyr/profile.conf'))
   args+=['-DDTC_OVERLAY_FILE='+str(source/'zephyr/profile.overlay')]
  if configs:args+=['-DEXTRA_CONF_FILE='+';'.join(configs)]
 else:
  args+=['-DCMAKE_TOOLCHAIN_FILE='+str(source/'common/toolchain.cmake'),'-DCMAKE_BUILD_TYPE=MinSizeRel','-DAETHER_H743_PLATFORM='+a.platform]
  if a.platform=='freertos':args+=['-DFREERTOS_KERNEL_DIR='+str(out/'freertos')]
  if a.platform=='threadx':args+=['-DTHREADX_DIR='+str(out/'threadx')]
  if a.cache:args+=['-DH743_ENABLE_CACHE=ON','-DCMSIS_DIR='+str(out/'cmsis')]
 run(args,'configure.log');run([a.cmake,'--build',build,'--parallel',str(a.jobs)],'build.log',360)
 binary=build/('zephyr/zephyr.elf' if a.platform=='zephyr' else 'aether_h743')
 run([a.toolchain/'bin/arm-none-eabi-size',binary],'size.log')
 run([a.toolchain/'bin/arm-none-eabi-nm','-S',binary],'symbols.log')
 run([a.toolchain/'bin/arm-none-eabi-gcc','--version'],'compiler.log')
 run([a.cmake,'--version'],'cmake.log')
 manifest['binary']={'path':str(binary),'sha256':sha(binary)}
 if a.platform!='zephyr':manifest['vector_audit']=audit_vectors(binary,a.toolchain,a.platform)
 manifest['hex']={'path':str(binary.parent/('zephyr.hex' if a.platform=='zephyr' else 'aether_h743.hex'))}
 manifest['hex']['sha256']=sha(Path(manifest['hex']['path']))
 manifest['result']='BUILD_PASS_NOT_PHYSICAL_EXECUTION'
 (out/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
 print(json.dumps(manifest['binary']))
if __name__=='__main__':main()

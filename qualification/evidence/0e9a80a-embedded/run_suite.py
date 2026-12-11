import os,json,subprocess,time,hashlib
from pathlib import Path
out=Path('/tmp/aether-final-0e9-qualification')
source=Path('/tmp/aether-final-0e9-source')
revision='0e9a80afe4c8bd6a0f5b1b98b4d37c372096d551'
arm='/nix/store/dz5r86ziyyqxasvqsf7fzd6ah0qmj095-gcc-arm-embedded-12.3.rel1'
qemu='/nix/store/b3y5973cmdf67x82053m46ly2g04d69r-qemu-8.2.7/bin'
arm15='/nix/store/h2r7c7sq42jziins82y5rk7ws7gav2jv-gcc-arm-embedded-15.2.rel1'
a64='/nix/store/9i3g254ixs9pbcr3c2n5ld3rdbjrvjii-aarch64-unknown-linux-gnu-gcc-wrapper-13.3.0/bin'
base=os.environ.copy(); base['PATH']=arm+'/bin:'+qemu+':'+base['PATH']; base['AETHER_JOBS']='2'
matrix={'revision':revision,'source':str(source),'tasks':{}}
subprocess.run(['git','archive','--format=tar.gz','--output',str(out/'source.tar.gz'),revision],cwd=source,check=True)
matrix['source_archive_sha256']=hashlib.sha256((out/'source.tar.gz').read_bytes()).hexdigest()
work=[
 ('arm-sdk-first',['python3','tools/package_arm.py','--revision',revision,'--output',str(out/'arm-first'),'--jobs','2'],{}),
 ('arm-sdk-repeat',['python3','tools/package_arm.py','--revision',revision,'--output',str(out/'arm-repeat'),'--jobs','2'],{}),
 ('generated-m0',['python3','tools/ipcgen/test/run_core_baremetal.py','--build-dir',str(out/'generated-m0')],{}),
 ('freertos',['integrations/freertos/run.sh'],{'FREERTOS_KERNEL_REPO':'/home/mrumoy/sandbox/embedded/rtos/FreeRTOS/FreeRTOS/Source','AETHER_FREERTOS_BUILD_DIR':str(out/'freertos')}),
 ('threadx',['integrations/threadx/run.sh'],{'THREADX_REPO':'/home/mrumoy/sandbox/embedded/rtos/threadx','AETHER_THREADX_BUILD_DIR':str(out/'threadx')}),
 ('zephyr',['integrations/zephyr/run.sh'],{'ZEPHYR_REPO':'/home/mrumoy/sandbox/embedded/stm32f407-zephyr/zephyr','CMSIS_REPO':'/home/mrumoy/sandbox/embedded/stm32f407-zephyr/modules/hal/cmsis','CMSIS6_REPO':'/home/mrumoy/sandbox/embedded/stm32f407-zephyr/modules/hal/cmsis_6','GNUARMEMB_TOOLCHAIN_PATH':arm15,'AETHER_CMAKE':'/nix/store/5qng39wihv3lfgr03cf7mqbg4lpf4m45-cmake-3.30.5/bin/cmake','ZEPHYR_PYTHON':'/home/mrumoy/sandbox/embedded/stm32f407-zephyr/.venv/bin/python','PATH':arm15+'/bin:/nix/store/gmrsn4zmv9slvywpqwi2f5pikw29612a-dtc-1.7.2/bin:'+base['PATH'],'AETHER_ZEPHYR_BUILD_DIR':str(out/'zephyr')}),
 ('aarch64',['tools/build.sh','arm64'],{'PATH':a64+':'+base['PATH']})]
for name,command,extra in work:
 env=base|extra; log=out/(name+'.log'); started=time.time()
 print('START',name,flush=True)
 with log.open('w') as file:
  try: result=subprocess.run(command,cwd=source,env=env,stdout=file,stderr=subprocess.STDOUT,timeout=600); code=result.returncode
  except subprocess.TimeoutExpired: code=124
 matrix['tasks'][name]={'command':command,'overrides':extra,'exit_status':code,'elapsed_seconds':round(time.time()-started,3),'log':str(log),'log_sha256':hashlib.sha256(log.read_bytes()).hexdigest()}
 (out/'matrix.json').write_text(json.dumps(matrix,indent=2)+'\n')
 print('DONE',name,code,flush=True)
if all(matrix['tasks'][x]['exit_status']==0 for x in ('arm-sdk-first','arm-sdk-repeat')):
 first=json.loads((out/'arm-first/qualification.json').read_text()); second=json.loads((out/'arm-repeat/qualification.json').read_text())
 matrix['sdk_reproducibility']={name:{'first':value['archive_sha256'],'second':second['targets'][name]['archive_sha256'],'identical':value['archive_sha256']==second['targets'][name]['archive_sha256']} for name,value in first['targets'].items()}
(out/'matrix.json').write_text(json.dumps(matrix,indent=2)+'\n')
print('FINISHED',flush=True)

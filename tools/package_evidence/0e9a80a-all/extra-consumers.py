from pathlib import Path
import tarfile,subprocess,re,json,os
base=Path('/tmp/aether-sdk-0e9a80a-extra');base.mkdir(exist_ok=True)
archives=Path('/tmp/aether-sdk-0e9a80a-all-run1')
assert (archives/'SHA256SUMS').is_file()
for key,pattern in [('source','aether-source-*.tar.gz'),('core','aether-core-wire-sdk-*.tar.gz'),('lite','aether-lite-c99-sdk-*.tar.gz'),('idl','aether-idl-sdk-*.tar.gz'),('linux','aether-linux-ipc-sdk-*.tar.gz')]:
    dest=base/key;dest.mkdir(exist_ok=True)
    with tarfile.open(next(archives.glob(pattern))) as t:t.extractall(dest,filter='data')
def run(args):
    print('COMMAND '+repr([str(x) for x in args]),flush=True)
    subprocess.run([str(x) for x in args],check=True,timeout=90,env=dict(os.environ,PYTHONDONTWRITEBYTECODE='1'))
prefix=';'.join(str(base/x) for x in ['core','lite','idl'])
for mode in ['ON','OFF']:
    build=base/('examples-'+mode)
    run(['cmake','-S',base/'source/examples/portable','-B',build,'-DCMAKE_BUILD_TYPE=Release',f'-DCMAKE_PREFIX_PATH={prefix}',f'-DAETHER_EXAMPLE_BLOCKING={mode}','-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF','-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF'])
    run(['cmake','--build',build,'--parallel','2'])
    run(['ctest','--test-dir',build,'--output-on-failure','--no-tests=error'])
    for line in (build/'CMakeCache.txt').read_text().splitlines():
        if re.match(r'aether_\w+_DIR:PATH=',line):
            p=Path(line.split('=',1)[1]).resolve()
            assert any(p.is_relative_to(base/k) for k in ['core','lite','idl']),line
build=base/'c-only'
run(['cmake','-S',base/'source/transports/hosted_c/tests/consumer','-B',build,'-DCMAKE_BUILD_TYPE=Release',f'-DCMAKE_PREFIX_PATH={base / "linux"}','-DAETHER_HOSTED_CONSUMER_SHARED_ONLY=ON','-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF','-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF'])
assert 'CMAKE_CXX_COMPILER:' not in (build/'CMakeCache.txt').read_text()
run(['cmake','--build',build,'--verbose','--parallel','2'])
run(['ctest','--test-dir',build,'--output-on-failure','--no-tests=error'])
run(['readelf','-d',base/'linux/lib/libaether_hosted_c.so.2.0.0'])
run(['nm','-D','--defined-only',base/'linux/lib/libaether_hosted_c.so.2.0.0'])
print('PASS: extracted examples ON/OFF and C-only shared consumer',flush=True)

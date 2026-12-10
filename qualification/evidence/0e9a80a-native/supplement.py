from run import *
stage=sys.argv[1]
b=base/stage
opts=['-DCMAKE_BUILD_TYPE=Release']
if stage=='posix':opts+=['-DAETHER_BUILD_HOSTED_IPC=ON','-DAETHER_HOSTED_IPC_POSIX_TEST=ON']
if stage=='alloc':opts+=['-DAETHER_CORE_DETECT_ALLOCATIONS=ON']
if stage=='tsan':opts+=['-DCMAKE_C_COMPILER=clang-20','-DCMAKE_CXX_COMPILER=clang++-20','-DAETHER_BUILD_SHARED_MEMORY=ON','-DCMAKE_C_FLAGS=-fsanitize=thread -fno-omit-frame-pointer','-DCMAKE_CXX_FLAGS=--gcc-install-dir=/usr/lib/gcc/x86_64-linux-gnu/11 -fsanitize=thread -fno-omit-frame-pointer','-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=thread']
if stage=='fuzz':opts+=['-DCMAKE_C_COMPILER=clang-20','-DCMAKE_CXX_COMPILER=clang++-20','-DCMAKE_CXX_FLAGS=--gcc-install-dir=/usr/lib/gcc/x86_64-linux-gnu/11','-DAETHER_CORE_BUILD_FUZZ=ON','-DAETHER_CORE_BUILD_TESTS=OFF','-DAETHER_WIRE_BUILD_TESTS=OFF']
for label,args in [('configure',['cmake','-S','.', '-B',str(b),*opts]),('build',['cmake','--build',str(b),'-j2'])]:
    if run(stage+'-'+label,args):sys.exit(1)
if stage=='fuzz':
    import shutil
    corpus=base/'fuzz-corpus';shutil.copytree(source/'core/fuzz/corpus',corpus,dirs_exist_ok=True)
    sys.exit(run('fuzz-run',[str(b/'core/aether_wire_fuzz'),'-runs=100000','-seed=20261210','-max_len=512',str(corpus)],{'ASAN_OPTIONS':'detect_leaks=1:halt_on_error=1','UBSAN_OPTIONS':'halt_on_error=1'}))
args=['ctest','--test-dir',str(b),'--output-on-failure','--timeout','60']
if stage=='posix':args+=['-R','aether_hosted_ipc_tests']
if stage=='tsan':args+=['-E','aether_shared_memory_tests|aether_process_rpc_tests|aether_terminated_borrower_tests|aether_shared_publication_tests']
sys.exit(run(stage+'-tests',args,{'TSAN_OPTIONS':'halt_on_error=1'} if stage=='tsan' else None))

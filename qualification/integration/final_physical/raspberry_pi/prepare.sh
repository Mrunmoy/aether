#!/bin/bash
# Run on a physical Pi after deploy.py stages verified release archives.
set -euo pipefail
cd "${1:-/tmp/aether-final-physical}"
if test -x tooling/root/usr/bin/cmake; then
    export PATH="$PWD/tooling/root/usr/bin:$PATH"
    export LD_LIBRARY_PATH="$PWD/tooling/root/usr/lib/arm-linux-gnueabihf"
fi
mkdir -p source/aether source/aeolus install/ouroboros logs
sha256sum -c assets/EXPECTED_SHA256SUMS
tar -xzf assets/aether-source-v0.1.0-9f37b5f2a7fd.tar.gz -C source/aether
tar -xzf assets/aeolus-0.1.1-src.tar.gz -C source/aeolus --strip-components=1
tar -xzf assets/ouroboros-v2.0.0.tar.gz -C install/ouroboros
cmake -S source/aether -B build/aether -DCMAKE_BUILD_TYPE=Release -DAETHER_BUILD_LINUX_IPC=ON -DAETHER_BUILD_BYTE_STREAM=ON -DAETHER_BUILD_LITE_CORE=ON -DCMAKE_INSTALL_PREFIX="$PWD/install/aether"
cmake --build build/aether -j2
ctest --test-dir build/aether --output-on-failure
cmake --install build/aether
cmake -S source/aeolus -B build/aeolus -DCMAKE_BUILD_TYPE=Release -DAEOLUS_BUILD_TESTS=OFF -DAEOLUS_BUILD_EXAMPLES=OFF -DCMAKE_INSTALL_PREFIX="$PWD/install/aeolus"
cmake --build build/aeolus -j2
cmake --install build/aeolus
mkdir -p ipc-fixture
cp source/aether/qualification/integration/aeolus/main.cpp ipc-fixture/
sed 's/find_package(aether_linux_ipc 2 /find_package(aether_linux_ipc 0.1 /' source/aether/qualification/integration/aeolus/CMakeLists.txt > ipc-fixture/CMakeLists.txt
if test "$(getconf LONG_BIT)" = 32; then
    echo 'target_link_libraries(integration PRIVATE atomic)' >> ipc-fixture/CMakeLists.txt
fi
cmake -S ipc-fixture -B build/integration-current -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PWD/install/aether;$PWD/install/aeolus"
cmake --build build/integration-current -j2
build/integration-current/integration standalone
build/integration-current/integration aeolus
cmake -S source/aether/transports/linux_ipc/tests/consumer -B build/consumer -DCMAKE_PREFIX_PATH="$PWD/install/aether"
cmake --build build/consumer -j2
ctest --test-dir build/consumer --output-on-failure
cmake -S fixture -B build/distributed -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PWD/install/aether;$PWD/install/aeolus;$PWD/install/ouroboros"
cmake --build build/distributed -j2

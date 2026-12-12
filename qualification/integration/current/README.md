# Current corrected-package integration

This is the current finite integration entry point for Aether 0.1.1, published
Aeolus 0.1.2 (`7adec432c7e9e96f43be9fea9098eeab90052733`) and Ouroboros 2.0.1
(`81c6dd10a06597a31e3edcbabf0115f271596c86`). It uses ordinary exact-version
`find_package` and exported targets on every architecture. There is no
consumer-side atomic linkage or manually imported Ouroboros header target.
Aeolus's own exported dependency supplies the ARM32 atomic link.

```sh
python3 qualification/integration/current/download.py --output /tmp/aether-current-assets
python3 qualification/integration/current/prepare.py --source . \
  --assets /tmp/aether-current-assets --output /tmp/aether-current-check
```

On Linux x86-64, add `--aeolus-binary` to consume its actual published native SDK.
The default rebuilds its exact published source for the host ABI. Aether is built
and installed from the selected candidate source; Ouroboros is the actual published
header-only package. No sibling checkout is used or modified. Place existing private CMake/CTest binaries on the command-local `PATH` if the
machine's installed tools are too old; `CMAKE` can also select the CMake executable. No system install
or configuration change is required.

The native IPC fixture executes real two-process shared-memory/native IPC in
native-poll and Aeolus epoll modes. The combined application reuses the accepted
mixed workload through installed Aether, Aeolus and Ouroboros targets: asynchronous
RPC, typed publications, cancellations, expiries, independent subscriber pressure,
resource exhaustion, transfer/reclaim and logical recovery. Its deterministic
clock/platform hooks make it a finite native functional test, not a physical
MCU/RTOS/timing test. Both terminal verifiers reconcile its output; CTest retains
failures. The output includes imported CMake target properties and all commands.

Historical `final_physical/` and `published/` fixtures deliberately retain their
original packages/workarounds. Their source hashes, accepted physical results and
replay commands are unchanged. Those versions are not the current integration
entry point, and old physical endurance is not attributed to these corrected
packages. No new endurance or STM32 hardware access is part of this verification.

## Embedded compile/link verification

`cross.py --arm-packages QUALIFIED_ARM_OUTPUT --aeolus-source EXACT_EXTRACTED_SOURCE
--ouroboros-prefix EXACT_EXTRACTED_PACKAGE --output NEW_OUTPUT` builds/installs
Aeolus for the five matching Aether SDK toolchains, then discovers all three
packages by exported targets and links a freestanding consumer. The fixture uses
Ouroboros's supported single-context policy because it dispatches one serialized
callback; M0/M0+ do not promise lock-free 32-bit atomic policy support. M0 executes
under QEMU; other profiles are link checks only. No STM32/debug-probe code is run.

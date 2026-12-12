# Elysium integration boundary and feature freeze

Aether's final standalone maintenance release is v0.1.1. Its current finite
integration consumes corrected published Aeolus 0.1.2 and Ouroboros 2.0.1 using
standard CMake exported targets. Both original Aeolus runtime findings and the
two ARM32 packaging obstacles are resolved in those published dependencies.
No sibling library repository was changed.

The accepted standalone and four-board physical campaigns remain preserved with
their original package versions, sources, firmware hashes and raw evidence. The
new package corrections do not inherit those historical execution identities.
See [physical scope](../qualification/integration/final_physical/REPORT.md) and
[current finite fixture](../qualification/integration/current/README.md).

Upon successful independently verified v0.1.1 publication, Aether enters feature
freeze alongside the other libraries. Further work belongs to Elysium integration;
it does not authorize new Aether features or protocol expansion. A genuine
production defect must be reported with evidence and impact before changing scope.

Remaining boundaries include privileged Elysium operation and DMA revocation,
physical cable/power removal, arbitrary RTOS/thread/ISR stack high-water coverage,
and platform-specific capabilities not established by the recorded tests. Native
finite CI, host models, emulator execution and physical endurance remain distinct.
Host-mediated SSH/USB/UART communication is not a direct MCU-to-MCU connection or
an Aether-native TCP transport. No new hardware/endurance campaign is implied.

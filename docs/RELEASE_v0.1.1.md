# Aether v0.1.1 — qualified integration maintenance release

This maintenance release concludes standalone engineering before Elysium integration.
It adds corrected-package integration qualification, retained physical evidence,
reproducible verification and cryptographic release-asset attestations. It introduces
no runtime feature, public protocol expansion or mandatory ecosystem dependency.
Production runtime implementations retain the v0.1.0 behavior; package version
metadata advances consistently to 0.1.1. Existing releases and attribution remain.

Current finite native qualification consumes actual published Aeolus 0.1.2
(`7adec432c7e9e96f43be9fea9098eeab90052733`) and Ouroboros 2.0.1
(`81c6dd10a06597a31e3edcbabf0115f271596c86`). Ordinary CMake discovery/exported targets
replace the ARM32 consumer-side atomic link and manual header import in the current
fixture. Historical fixtures retain the old package identities for reproduction.

Accepted physical endurance remains tied to its original sources and dependencies:
standalone H743 commit `5d088f0` covered 23,511,804 requests; four-board fixture
`078e6f48ec587978a531dc8eee4069dfe1d06cf2` covered 93,897,929 requests with
29,671.121894 seconds confirmed concurrent overlap. Those executions used Aeolus
0.1.1/Ouroboros 2.0.0 where applicable, not the corrected versions. The raw data,
firmware hashes, independent checks, failed attempts and limitations are retained
in Git-tracked evidence archives. No additional endurance or STM32 execution is
claimed for this maintenance release.

Publication requires a normal protected-main PR merge, successful CI on its exact
main-push revision and the same fail-closed checks for manual requests. Every
release asset is checksum verified and cryptographically attested by the release
workflow before publication. Standalone SDKs remain independently consumable.
The exact commit, native verification, downloaded-asset checks and remaining
limits are recorded in the final publication report. Upon successful delivery,
Aether enters feature freeze for Elysium integration.

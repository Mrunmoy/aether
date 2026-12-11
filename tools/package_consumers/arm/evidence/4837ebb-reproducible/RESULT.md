# Deterministic ARM SDK qualification

Exact source: `4837ebb22b55e2f71282a32a65f57d23179eef22`.
Both runs used the committed packager and consumer fixtures from that revision.
Independent output roots were `/tmp/aether-final-4837-arm/first` and
`/tmp/aether-final-4837-arm/repeat`. Each invocation was:

```sh
python3 /tmp/aether-final-4837-source/tools/package_arm.py \
  --revision 4837ebb22b55e2f71282a32a65f57d23179eef22 \
  --output <first-or-repeat-output-root> --jobs 2
```

The ARM12 and QEMU8 paths/versions are recorded in both qualification manifests.
Both invocations exited zero. Every profile (M0, M0+, M4, M7, A9) produced
**byte-identical SDK archives** across the two independent builds. Comparison used
actual file bytes as well as SHA256; source archives also matched. This closes
the archive timestamp defect observed at candidate `0e9a80a` without altering its
failed raw artifacts or reclassifying that earlier run.

All twenty independent extracted-package consumer builds passed (C99 and C++ for
five profiles in two runs). All four installed M0 consumer executions passed in
QEMU. C99 configurations did not configure a C++ compiler. Static archives and
linked consumers passed symbol audits; consumers had no unresolved symbols.
All SDKs use software floating ABI. Other architecture profiles were compiled
and linked only; no physical-board, RTOS or dependency integration execution is
claimed for these package probes.

Raw full command output is retained as gzip files, including compiler output,
package installation, symbol/ELF audits, linked sizes and QEMU results. Reports
preserve actual tested paths, archive/source/consumer hashes and tool versions.
The earlier RTOS/AArch64/generated-M0 qualification remains separately attributed
to source `0e9a80a`; it is not relabeled as a run of this packager-only correction.
No publication, eight-hour campaign or feature freeze was performed here.

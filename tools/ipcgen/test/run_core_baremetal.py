#!/usr/bin/env python3
"""Required-on-invocation generated C99 Cortex-M0/QEMU interoperability smoke.

This is separate from native pytest: missing cross tools fail, never skip.
"""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
FIXTURE = Path(__file__).parent / "fixtures" / "core"


def run(arguments, *, timeout=120):
    completed = subprocess.run([str(x) for x in arguments], cwd=ROOT, capture_output=True,
                               text=True, timeout=timeout)
    if completed.returncode:
        raise RuntimeError(f"Command failed ({completed.returncode}): {arguments}\n{completed.stdout}{completed.stderr}")
    return completed.stdout + completed.stderr


def load(path):
    spec = importlib.util.spec_from_file_location("generated_telemetry", path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


def require(condition):
    if not condition:
        raise RuntimeError("Host-generated golden vector validation failed")


def vectors(module):
    client = module.Client(77, capacity=1)
    output = {"offer": client.negotiate()}
    identity = module.decode_frame(output["offer"])[2]
    output["ack"] = module.encode_frame(4, 77, identity, 0, bytes.fromhex("00000000010000004000000000000000"))
    require(client.accept_frame(output["ack"]) == "negotiated")
    for prefix, values in (("", [0x1234, 9]), ("empty_", []), ("max_", [0, 65534, 42])):
        ticket, request = client.submit_exchange({"value": {"samples": values}})
        expected = {"result": {"samples": [value + 1 for value in values]}}
        response = module.encode_frame(4, 77, ticket.correlation, 42,
                                       (7).to_bytes(4, "little") + module.encode_exchange_response(expected))
        output[prefix + "request"] = request
        output[prefix + "response"] = response
        client.accept_frame(response)
        completion = client.collect(ticket)
        require(completion.state == "completed" and completion.value == expected)
    require(module.decode_frame(output["request"])[4].hex() == "030007000000020034120900")
    ticket, valid = client.submit_exchange({"value": {"samples": []}})
    payload = bytearray(module.decode_frame(valid)[4])
    payload[0] = 4  # Defined schema-version rejection, with a valid envelope CRC.
    output["bad_request"] = module.encode_frame(3, 77, ticket.correlation, 42, payload)
    output["bad_response"] = module.encode_frame(4, 77, ticket.correlation, 42, bytes.fromhex("02000080"))
    client.accept_frame(output["bad_response"])
    require(client.collect(ticket).remote_status == 0x80000002)
    output["notification"] = client.send_ready({"value": {"samples": [99]}})
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    args = parser.parse_args()
    names = ("cmake", "arm-none-eabi-gcc", "arm-none-eabi-size", "arm-none-eabi-nm", "arm-none-eabi-objdump", "qemu-system-arm")
    tools = {name: shutil.which(name) for name in names}
    missing = [name for name, path in tools.items() if path is None]
    if missing:
        parser.error("Required qualification tools missing: " + ", ".join(missing))
    out = args.build_dir.resolve()
    generated = out / "generated"
    generated.mkdir(parents=True, exist_ok=True)
    for backend in ("core_c", "core_python"):
        print(run([sys.executable, "-m", "tools.ipcgen", FIXTURE / "events.idl", "--backend", backend,
                   "--service-id", "42", "--schema-version", "3", "--outdir", generated]), end="")
    print(run([sys.executable, "-m", "tools.ipcgen", FIXTURE / "floats.idl", "--backend", "core_c",
               "--service-id", "43", "--schema-version", "1", "--outdir", generated]), end="")
    print(run([sys.executable, "-m", "tools.ipcgen", FIXTURE / "text.idl", "--backend", "core_c",
               "--service-id", "44", "--schema-version", "1", "--outdir", generated]), end="")
    golden = vectors(load(generated / "telemetry_core.py"))
    (generated / "golden_vectors.json").write_text(json.dumps({name: data.hex() for name, data in golden.items()}, indent=2) + "\n")
    lines = ["/* Generated from the host Python backend; not a firmware source template. */", "#include <stdint.h>"]
    for name, data in golden.items():
        lines.append(f"static const uint8_t k_{name}[] = {{" + ", ".join(f"0x{byte:02x}" for byte in data) + "};")
    (generated / "golden_vectors.h").write_text("\n".join(lines) + "\n")
    cmake_build = out / "firmware"
    print(run([tools["cmake"], "-S", FIXTURE / "baremetal", "-B", cmake_build,
               f"-DAETHER_ROOT={ROOT}", f"-DGENERATED_DIR={generated}",
               f"-DCMAKE_TOOLCHAIN_FILE={ROOT / 'protocol/examples/baremetal/toolchain.cmake'}",
               "-DCMAKE_BUILD_TYPE=MinSizeRel"]), end="")
    print(run([tools["cmake"], "--build", cmake_build, "--parallel", "2"]), end="")
    image = cmake_build / "generated_firmware"
    log = run([tools["qemu-system-arm"], "-M", "microbit", "-nographic",
               "-semihosting-config", "enable=on,target=native", "-kernel", image], timeout=20)
    (out / "run.log").write_text(log)
    print(log, end="")
    if "AETHER GENERATED C99 CORTEX-M0 PASS" not in log:
        raise RuntimeError("Firmware pass marker missing")
    capacity = re.findall(r"^STACK_CAPACITY_BYTES=(\d+)$", log, re.M)
    high_water = re.findall(r"^STACK_HIGH_WATER_BYTES=(\d+)$", log, re.M)
    if len(capacity) != 1 or len(high_water) != 1:
        raise RuntimeError("Missing or repeated firmware stack measurement")
    capacity, high_water = int(capacity[0]), int(high_water[0])
    if capacity != 8192 or not 0 < high_water <= capacity - 64:
        raise RuntimeError("Stack measurement invalid or guard exhausted")
    disassembly = run([tools["arm-none-eabi-objdump"], "-d", image])
    (out / "disassembly.txt").write_text(disassembly)
    reset = re.search(r"<reset_handler>:\n(.*?)<boot_entry>", disassembly, re.S)
    if reset is None or re.search(r"\b(?:push|pop|bl|blx|sp)\b", reset[1]):
        raise RuntimeError("Reset must paint the stack before any C prologue or stack access")
    symbols = run([tools["arm-none-eabi-nm"], image])
    undefined = run([tools["arm-none-eabi-nm"], "-u", image])
    (out / "symbols.txt").write_text(symbols)
    (out / "undefined.txt").write_text(undefined)
    if undefined.strip() or re.search(r" (_Z|__cxa_|__gxx_|__aeabi_atexit|__aeabi_unwind_cpp|_?(?:malloc|calloc|realloc|free|sbrk)(?:_r)?$)", symbols, re.M):
        raise RuntimeError("Unexpected undefined, allocation or C++ runtime symbols")
    if re.search(r" __aeabi_(?:[df]|c[df]|[iul]+2[df])", symbols):
        raise RuntimeError("Floating arithmetic/conversion runtime helper in bit-only firmware")
    if "CMAKE_CXX_COMPILER:" in (cmake_build / "CMakeCache.txt").read_text():
        raise RuntimeError("C++ compiler configured for C-only firmware")
    size = run([tools["arm-none-eabi-size"], image])
    (out / "size.txt").write_text(size)
    evidence = {"target": "Cortex-M0", "machine": "QEMU microbit", "physical_hardware": False,
                "stack": {"capacity_bytes": capacity, "observed_high_water_bytes": high_water,
                          "method": "reset-time sentinel before any C stack frame; scan at end",
                          "scope": "boot, generated checks and sampler; excludes subsequent reporting and exit",
                          "limitations": "includes sampler overhead; overwritten bytes only, not untouched reservations or worst-case bound; interrupts disabled; emulation"},
                "tools": {name: {"path": path, "version": run([path, "--version"]).splitlines()[0]} for name, path in tools.items()},
                "source_sha256": {str(path.relative_to(ROOT)): hashlib.sha256(path.read_bytes()).hexdigest()
                                  for path in (Path(__file__).resolve(), FIXTURE / "baremetal/firmware.c",
                                               FIXTURE / "baremetal/microbit.ld", FIXTURE / "baremetal/CMakeLists.txt")},
                "sha256": {str(path.relative_to(out)): hashlib.sha256(path.read_bytes()).hexdigest()
                           for path in (image, generated / "telemetry_core.c", generated / "telemetry_core.h",
                                        generated / "telemetry_core.py", generated / "golden_vectors.json",
                                        generated / "floats_core.c", generated / "floats_core.h",
                                        generated / "labels_core.c", generated / "labels_core.h")}}
    (out / "qualification.json").write_text(json.dumps(evidence, indent=2) + "\n")
    print(size, end="")
    print("Generated C99 service executed in Cortex-M0 QEMU; no physical-board qualification implied.")


if __name__ == "__main__":
    main()

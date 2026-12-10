"""Use only extracted-tool-generated Python and the installed-library C service."""
import subprocess
import sys

sys.path.insert(0, sys.argv[1])
import telemetry_core as api


def require(condition):
    if not condition:
        raise RuntimeError("Extracted generated contract check failed")


client = api.Client(77)
process = subprocess.Popen([sys.argv[2]], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, text=True)


def exchange(frame):
    process.stdin.write(frame.hex() + "\n")
    process.stdin.flush()
    line = process.stdout.readline()
    if not line:
        raise RuntimeError(process.stderr.read())
    return bytes.fromhex(line)


try:
    require(client.accept_frame(exchange(client.negotiate())) == "negotiated")
    ticket, frame = client.submit_exchange({"value": {"samples": [0x1234, 9]}})
    require(api.decode_frame(frame)[4].hex() == "030007000000020034120900")
    client.accept_frame(exchange(frame))
    result = client.collect(ticket)
    require(result.remote_status == 7 and result.value == {"result": {"samples": [0x1235, 10]}})
    require(client.accept_frame(exchange(client.send_ready({"value": {"samples": [99]}}))) ==
            ("ready", {"value": {"samples": [99]}}))
finally:
    process.stdin.close()
    require(process.wait(timeout=10) == 0)
print("Extracted generated Python/C99 contract passed")

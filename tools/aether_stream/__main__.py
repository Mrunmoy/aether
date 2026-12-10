"""One RPC on an explicitly inherited, already configured nonblocking descriptor."""
import argparse
from dataclasses import asdict
import importlib.util
import json
from pathlib import Path
import selectors
import sys
import time

from . import FDIO, StreamClient


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--module", type=Path, required=True, help="trusted generated core_python module")
    parser.add_argument("--fd", type=int, required=True, help="borrowed inherited nonblocking descriptor")
    parser.add_argument("--generation", type=int, required=True)
    parser.add_argument("--method", required=True)
    parser.add_argument("--request", required=True, help="JSON object matching generated request")
    parser.add_argument("--timeout-ms", type=int, default=5000)
    args = parser.parse_args(argv)
    driver = None
    try:
        if not 1 <= args.timeout_ms <= 3600000:
            raise ValueError("timeout must be 1..3600000 ms")
        request = json.loads(args.request)
        if not isinstance(request, dict):
            raise ValueError("request must be a JSON object")
        spec = importlib.util.spec_from_file_location("aether_stream_cli_contract", args.module)
        if spec is None or spec.loader is None:
            raise ValueError("cannot load generated module")
        module = importlib.util.module_from_spec(spec)
        sys.modules[spec.name] = module
        spec.loader.exec_module(module)
        client = module.Client(args.generation, capacity=1)
        io = FDIO(args.fd)
        duration = args.timeout_ms * 1000000
        driver = StreamClient(client, io, frame_timeout=duration)
        now = time.monotonic_ns()
        driver.advance(now)
        deadline = now + duration
        driver.negotiate(deadline)
        ticket = None
        with selectors.DefaultSelector() as selector:
            selector.register(io.fileno(), driver.selector_events)
            while driver.state == "active":
                now = time.monotonic_ns()
                driver.advance(now)
                if driver.state != "active":
                    break
                if ticket is not None and client.poll(ticket).state != "pending":
                    completion = client.collect(ticket)
                    print(json.dumps(asdict(completion), sort_keys=True))
                    return 0 if completion.state == "completed" else 1
                if now >= deadline:
                    raise TimeoutError("RPC deadline expired")
                selector.modify(io.fileno(), driver.selector_events)
                selected = selector.select((deadline - now) / 1000000000)
                mask = selected[0][1] if selected else 0
                progress = driver.step(tick=time.monotonic_ns(),
                                       readable=bool(mask & selectors.EVENT_READ),
                                       writable=bool(mask & selectors.EVENT_WRITE))
                for rejection in progress.rejected:
                    print("rejected frame: " + rejection, file=sys.stderr)
                if "negotiated" in progress.events:
                    ticket = driver.submit(args.method, request, deadline=deadline)
            # A final complete response may arrive immediately before EOF.
            if ticket is not None and client.poll(ticket).state != "pending":
                completion = client.collect(ticket)
                print(json.dumps(asdict(completion), sort_keys=True))
                return 0 if completion.state == "completed" else 1
            raise RuntimeError(driver.error or "stream stopped")
    except (OSError, ValueError, RuntimeError, OverflowError) as error:
        print(str(error), file=sys.stderr)
        return 1
    finally:
        if driver is not None:
            driver.shutdown()


if __name__ == "__main__":
    raise SystemExit(main())

"""Exercise the FASE component against actual rvcorevul pipelines and the FASE UDS client."""
import argparse
from contextlib import contextmanager
import os
from pathlib import Path
import resource
import socket
import struct
import subprocess
import sys
import tempfile
import time

from build import build_tools, build, model, FASE, OUT

# Reuse the software backend's independent workload result checkers.
sys.path.insert(0, str(FASE / "regression"))
from run import Case, file_data, verify, require


@contextmanager
def server(work, cores=2, sv48=False, dual_irq=False):
    work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="fase-") as temp, (work / "sim.log").open("w") as log:
        path = str(Path(temp) / "controller.sock")
        env = dict(os.environ, FASE_SOCKET=path)
        env.pop("FASE_TEST_DUAL_IRQ", None)
        if dual_irq:
            env["FASE_TEST_DUAL_IRQ"] = "1"
        sim = subprocess.Popen([model(cores, sv48) / "sim/Main_O3"], cwd=work,
                               env=env, stdout=log, stderr=subprocess.STDOUT)
        try:
            deadline = time.monotonic() + 10
            while not os.path.exists(path):
                if sim.poll() is not None or time.monotonic() > deadline:
                    raise RuntimeError(f"Socket unavailable, see {work}/sim.log")
                time.sleep(0.01)
            yield path
            require(sim.wait(timeout=10) == 0, f"simulation failed, see {work}/sim.log")
        finally:
            if sim.poll() is None:
                sim.kill()
                sim.wait()


def runtime(name, case=None):
    work = OUT / "logs" / name
    cores = case.cores if case else 2
    sv48 = bool(case and case.sv48)
    with server(work, cores, sv48) as path:
        config = work / "case.ini"
        config.write_text(f"[root]\ncore_num={cores}\nmemory_size_mb=64\n"
                          f"vm_is_sv48={int(sv48)}\nusing_asid={int(bool(case and case.asid))}\n"
                          "hide_page_fault_log=0\nout_dir=out\ncore_path=core.txt\n[test]\ntarget=udsocket\n")
        cmd = [FASE / "build/fase-rv64", "uds" if case else name, "-s", path,
               "-c", FASE / "build/conf/default.ini", "-c", config]
        if case:
            if case.program == "smp_mmap":
                (work / case.args[1]).write_bytes(file_data(False))
            cmd += ["-w", FASE / "build/example" / (case.program + ".riscv"), *map(str, case.args)]
        log = work / "runtime.log"
        with log.open("w") as out:
            result = subprocess.run(cmd, cwd=work, input=b"11" if name == "test3" else b"",
                                    stdout=out, stderr=subprocess.STDOUT, timeout=90)
        require(result.returncode == 0, f"runtime failed, see {log}")
        text = log.read_text(errors="replace")
        if not case:
            marker = "100 passed, 0 failed" if name == "test5" else f"Test {name[-1]} PASSED"
            require(marker in text, f"missing {marker}, see {log}")
            if name == "test4":
                require("@0x1000000c, Cause 8, Arg 0x64" in text, "wrong ECALL")
        elif case.program == "smp_futex":
            # A hardware run can complete a wake locally via the four-entry mask.
            require(f"PASS futex exchanges={2*case.args[0]}" in text and "-> EAGAIN" in text
                    and "All cores halted" in text and "WAITING" not in text and "FAIL" not in text,
                    f"futex workload failed, see {log}")
        else:
            verify(case, text, work)
    print("PASS", name, flush=True)


def le(value, size):
    return value.to_bytes(size, "little")


def protocol():
    # Bare U mode is sufficient for the controller protocol tests. The ELF
    # cases below install real Sv39/Sv48 page tables through FASE.
    with server(OUT / "logs/wire", dual_irq=True) as path, socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sock:
        sock.settimeout(15)
        sock.connect(path)

        def receive(n):
            result = bytearray()
            while len(result) < n:
                block = sock.recv(n-len(result))
                require(block, "unexpected EOF")
                result.extend(block)
            return result

        def request(op, hart, args=b"", size=0):
            sock.sendall(bytes([op, hart])+args)
            response = receive(1+size)
            require(response[0] == op, f"wrong ACK for op {op}")
            return int.from_bytes(response[1:], "little")

        def write(hart, index, value):
            request(9, hart, struct.pack("<HQ", index, value))

        def read(hart, index):
            return request(8, hart, le(index, 2), 8)

        def event():
            sock.sendall(b"\x00")
            reply = receive(15)
            require(reply[0] == 0, "NEXT opcode")
            return reply[1], reply[2], int.from_bytes(reply[3:9], "little"), int.from_bytes(reply[9:], "little")

        def code(addr, first, second):
            request(11, 0, le(addr, 6) + struct.pack("<II", first, second))

        require(event() == (255, 0, 0, 0), "reset state")
        for hart in range(2):
            for reg in range(64):
                write(hart, reg, 0x815533aa00000000 + 128*hart + reg)
        for hart in range(2):
            for reg in range(64):
                expected = 0x815533aa00000000 + 128*hart + reg if reg else 0
                require(read(hart, reg) == expected, f"hart={hart} reg={reg}")
            request(6, hart, le(0x1234, 2)+le(0x8080, 5))

        # Fragment the page payload and read it on the other hart. Force a
        # reply larger than a Unix socket buffer before reading any bytes.
        payload = bytes(range(256))*16
        ppn = le(0x80010, 5)
        sock.sendall(b"\x0e\x00"+ppn+payload[:13])
        time.sleep(0.01)
        sock.sendall(payload[13:]+(b"\x0c\x01"+ppn)*80)
        expected = b"\x0e"+(b"\x0c"+payload)*80
        require(receive(len(expected)) == expected, "fragmented/batched page transfer")

        base = 0x80020000
        code(base, 0x00000073, 0x00000073)
        code(base+8, 0x0000006f, 0x00000013)  # j .
        for hart in range(2):
            write(hart, 17, 123+hart)
            request(4, hart, le(base, 6))
        # Keep both events pending before the first NEXT.
        for _ in range(16):
            request(17, 0, size=8)
        require({event(), event()} == {(0, 8, base, 123), (1, 8, base, 124)}, "lost user traps")
        for hart in range(2):
            require(request(17, hart, size=8) > 0, "missing U ticks")
            for reg in (5, 6, 7):
                require(read(hart, reg) == 0x815533aa00000000 + 128*hart + reg, "scratch GPR clobbered")
            request(1, hart)

        # Masked FUTEX_WAKE resumes locally, unmasked WAKE returns to runtime.
        write(1, 17, 98)
        write(1, 10, 0x2000)
        write(1, 11, 129)
        request(18, 1, le(0x2000, 6))
        request(4, 1, le(base, 6))
        require(event() == (1, 8, base+4, 98) and read(1, 10) == 0, "masked wake")
        request(19, 1)
        write(1, 10, 0x2000)
        request(4, 1, le(base, 6))
        require(event() == (1, 8, base, 98), "unmasked wake")
        request(1, 1)
        request(4, 0, le(base+8, 6))
        request(2, 0)
        require(event() == (0, 11, base+8, 0), "external interrupt")
        request(4, 0, le(base+8, 6))
        request(1, 0)
        require(event() == (255, 0, 0, 0), "HALT leaked an interrupt")

        code(base+16, 0xffffffff, 0x00000013)
        request(4, 1, le(base+16, 6))
        require(event() == (1, 2, base+16, 0xffffffff), "illegal instruction mcause/mepc/mtval")
        request(1, 1)
        require(event() == (255, 0, 0, 0), "stale exception")

        # Both harts loop until the testbench pulses MEIP on the same edge.
        for hart in range(2):
            request(4, hart, le(base+8, 6))
        require([event(), event()] == [(0, 11, base+8, 0), (1, 11, base+8, 0)], "simultaneous traps")
    print("PASS wire", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("level", choices=["lite", "full"], nargs="?", default="lite")
    parser.add_argument("--skip-build", action="store_true")
    args = parser.parse_args()
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    full = args.level == "full"
    if not args.skip_build:
        build_tools()
        build(2, False)
        if full:
            build(1, False, archive=True)
            build(2, True)
    protocol()
    for n in range(1, 6):
        runtime(f"test{n}")
    suite = [Case("atomic", "smp_atomic", 2, (2, 128), asid=True),
             Case("futex", "smp_futex", 2, (32,))]
    if full:
        suite += [Case("hello", "helloworld", 1),
                  Case("stencil", "smp_stencil", 2, (3, 7), sv48=True, asid=True),
                  Case("cow", "smp_fork", 2, (4, 3), sv48=True, asid=True),
                  Case("shared-file", "smp_mmap", 2, (2, "scratch.bin"))]
    for case in suite:
        runtime(case.name, case)


if __name__ == "__main__":
    main()

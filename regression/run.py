"""Build FASE and run isolated RV64 workloads through the software SMP backend."""

import os
import re
import resource
import shlex
import struct
import subprocess
import sys
import time
from collections import Counter
from concurrent.futures import ThreadPoolExecutor, as_completed
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
EXAMPLES = BUILD / "example"
TEXT = tuple(EXAMPLES / f"i2048-{suffix}.txt" for suffix in ("a", "b", "asumb"))
BINARY = tuple(EXAMPLES / f"{prefix}i2048.bin" for prefix in "abc")


@dataclass(frozen=True)
class Case:
    name: str
    program: str
    cores: int
    args: tuple = ()
    sv48: bool = False
    asid: bool = False
    hard_fp: bool = True


def cases(level):
    yield Case("hello", "helloworld", 1)
    yield Case("text", "vecadd1core", 1, (31, *TEXT))
    yield Case("binary", "vecadd1core_mmap", 1, (1025, *BINARY), sv48=True)
    yield Case("pthread", "vecaddpt", 2, (3, 97, *TEXT))
    yield Case("fork", "vecaddfork", 4, (3, 101, *TEXT), asid=True)
    yield Case("mutex", "mutex_test", 2, (5, 10), sv48=True)
    yield Case("atomic", "smp_atomic", 4, (6, 128), asid=True)
    yield Case("futex", "smp_futex", 2, (32,))
    yield Case("stencil", "smp_stencil", 3, (5, 7), sv48=True, asid=True)
    yield Case("cow", "smp_fork", 2, (4, 3), sv48=True, asid=True)
    yield Case("shared-file", "smp_mmap", 4, (4, "scratch.bin"))

    if level == "full":
        yield Case("text-all", "vecadd1core", 1, (2048, *TEXT))
        yield Case("binary-all", "vecadd1core_mmap", 1, (2048, *BINARY))
        yield Case("pthread-all", "vecaddpt", 4, (7, 2048, *TEXT), sv48=True, asid=True)
        yield Case("pthread-empty-slices", "vecaddpt", 2, (7, 3, *TEXT))
        yield Case("fork-all", "vecaddfork", 4, (7, 2048, *TEXT), sv48=True)
        yield Case("mutex-long", "mutex_test", 4, (9, 100), asid=True)
        yield Case("futex-queued", "smp_futex", 1, (1024,))
        yield Case("futex-long", "smp_futex", 2, (4096,), sv48=True, asid=True)
        yield Case("atomic-integer", "smp_atomic", 2, (2, 4096), hard_fp=False)
        yield Case("stencil-queued", "smp_stencil", 1, (3, 64))
        yield Case("shared-file-strided", "smp_mmap", 3, (7, "scratch.bin"), sv48=True, asid=True)
        for sv48 in (False, True):
            for asid in (False, True):
                tag = f"sv{48 if sv48 else 39}-asid{int(asid)}"
                yield Case(f"cow-{tag}", "smp_fork", 4, (7, 32), sv48, asid)
                yield Case(f"atomic-{tag}", "smp_atomic", 8, (12, 4096), sv48, asid)
                yield Case(f"stencil-{tag}", "smp_stencil", 4, (7, 128), sv48, asid)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def file_data(updated):
    # Leave guard pages before and after the two mapped pages.
    words = [(i * 2654435761) & 0xffffffff for i in range(4096)]
    if updated:
        for i in range(2048):
            words[1024 + i] = (words[1024 + i] + i + 1) & 0xffffffff
    return struct.pack("<4096I", *words)


def stencil_checksum(steps):
    row = [0.0] + [float(i * 37 % 101 - 50) for i in range(1, 258)] + [0.0]
    for _ in range(steps):
        values = [(l + 2 * c + r) * 0.25 for l, c, r in zip(row, row[1:], row[2:])]
        row = [0.0, *values, 0.0]
    checksum = 0
    for value in row[1:-1]:
        bits, = struct.unpack("<Q", struct.pack("<d", value))
        checksum = (checksum * 31 + bits) % (1 << 64)
    return checksum


def verify(case, output, work):
    require("Simulation Finished with " in output and "All cores halted, exit" in output,
            "模拟未正常结束")
    require("WAITING" not in output and "FAIL " not in output, "仍有等待线程或示例自检失败")
    require(f"Config SV{48 if case.sv48 else 39} " in output, "页表配置不符")
    stats = output.partition("UTick per Core:")[2].partition("Simulation Finished")[0]
    ticks = re.findall(r"^ +([0-9]+): ([0-9]+)$", stats, re.M)
    require([int(i) for i, _ in ticks] == list(range(case.cores)), "核心数不符")
    require(all(int(t) > 0 for _, t in ticks), "存在未执行指令的核心")
    user = re.search(r"User Ticks: (\d+)", output)
    require(user and int(user[1]) == sum(int(t) for _, t in ticks), "用户周期数不符")

    prog, args = case.program, case.args
    workers = 0
    child_codes = []
    if prog == "helloworld":
        marker = "HelloWorld"
    elif prog.startswith("vecadd"):
        if prog in ("vecaddpt", "vecaddfork"):
            workers = args[0]
        marker = f"Success!! checked={args[1 if workers else 0]}"
    elif prog == "mutex_test":
        workers, rounds = args
        rows = re.findall(r"^Thread (\d+): (\d+)$", output, re.M)
        require([int(n) for _, n in rows] == list(range(workers * rounds)), "互斥计数不连续")
        require(Counter(int(i) for i, _ in rows) == {i: rounds for i in range(workers)},
                "各线程进入临界区的次数不符")
        marker = f"PASS mutex count={workers * rounds}"
    elif prog == "smp_atomic":
        workers, rounds = args
        count = workers * rounds
        marker = f"PASS atomic tickets={count} total={0xfffffff0 + count * (workers + 1) // 2}"
    elif prog == "smp_futex":
        workers = 1
        marker = f"PASS futex exchanges={2 * args[0]}"
        for result in ("EAGAIN", "WAIT"):
            require(re.search(rf"Syscall futex\(.*\) -> {result}$", output, re.M),
                    f"未覆盖 futex {result}")
        require(re.search(r"Syscall futex_wake\(.*\) -> 1$", output, re.M), "未唤醒等待线程")
    elif prog == "smp_stencil":
        workers, steps = args
        marker = f"PASS stencil workers={workers} steps={steps} checksum={stencil_checksum(steps):016x}"
    elif prog == "smp_fork":
        workers, pages = args
        child_codes = list(range(17, 17 + workers))
        marker = f"PASS fork children={workers} pages={pages}"
    elif prog == "smp_mmap":
        workers = args[0]
        marker = f"PASS mmap workers={workers} words=2048"
        require((work / args[1]).read_bytes() == file_data(True), "共享映射回写内容或边界有误")
    else:
        raise ValueError(f"没有校验器 {prog}")

    require(output.splitlines().count(marker) == 1, f"预期一行 {marker!r}")
    clones = re.findall(r"Syscall clone3?\(.*\) -> (\d+)$", output, re.M)
    require(len(set(clones)) == len(clones) == workers, f"期望创建 {workers} 个线程或子进程")
    if prog in ("vecaddfork", "smp_fork"):
        require(output.count("Syscall wait4(") == workers, "wait4 次数不符")
    if prog in ("smp_atomic", "smp_stencil") and workers > case.cores:
        require("-> Wait Queue" in output, "未覆盖就绪队列")
    exits = re.findall(r"Syscall exit(?:group)?\((-?\d+)\)", output)
    expected = [0] * (workers + 1 - len(child_codes)) + child_codes
    require(sorted(map(int, exits)) == expected, f"目标退出状态不符 {exits}")


def run_case(case, directory):
    work = directory / case.name
    work.mkdir(parents=True, exist_ok=True)
    if case.program == "smp_mmap":
        (work / case.args[1]).write_bytes(file_data(False))
    config = work / "case.ini"
    config.write_text(
        f"[root]\ncore_num={case.cores}\nmemory_size_mb=64\n"
        f"vm_is_sv48={int(case.sv48)}\nusing_asid={int(case.asid)}\n"
        f"hard_fp={int(case.hard_fp)}\nhide_page_fault_log=0\n"
        "out_dir=out\ncore_path=core.txt\n"
    )
    cmd = [str(BUILD / "fase-rv64"), "sim", "-c", str(BUILD / "conf/default.ini"),
           "-c", str(config), "-w", str(EXAMPLES / (case.program + ".riscv")), *map(str, case.args)]
    log = work / "run.log"
    with log.open("w") as stream:
        print("cd", shlex.quote(str(work)), file=stream)
        print(shlex.join(cmd), file=stream, flush=True)
        result = subprocess.run(cmd, cwd=work, stdout=stream, stderr=subprocess.STDOUT,
                                stdin=subprocess.DEVNULL, timeout=30)
    require(result.returncode == 0, f"模拟器返回 {result.returncode}")
    verify(case, log.read_text(errors="replace"), work)


def main():
    args = sys.argv[1:]
    usage = "Usage: bash regression.sh [lite|full|--lite|--full]\n  lite (default): 每次修改后\n  full: 每个版本提交前，包含 lite"
    if args in (["-h"], ["--help"]):
        print(usage)
        return 0
    if len(args) > 1 or (args and args[0] not in ("lite", "full", "--lite", "--full")):
        print(usage, file=sys.stderr)
        return 2
    level = args[0].lstrip("-") if args else "lite"
    jobs = os.getenv("FASE_REGRESSION_JOBS", str(min(8, os.cpu_count() or 1)))
    if not jobs.isdecimal() or int(jobs) < 1:
        print("FASE_REGRESSION_JOBS 必须是正整数", file=sys.stderr)
        return 2
    start = time.monotonic()
    subprocess.run(["cmake", "-S", str(ROOT), "-B", str(BUILD)], check=True)
    subprocess.run(["cmake", "--build", str(BUILD), "--parallel", jobs], check=True)
    directory = BUILD / "regression" / level
    suite = list(cases(level))
    require(len(suite) == len({case.name for case in suite}), "用例名称重复")
    # Bound log growth if a guest loops on a syscall or page fault.
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    limit = resource.getrlimit(resource.RLIMIT_FSIZE)[0]
    cap = 32 * 1024 * 1024
    if limit == resource.RLIM_INFINITY or limit > cap:
        resource.setrlimit(resource.RLIMIT_FSIZE, (cap, cap))
    failed = []
    with ThreadPoolExecutor(max_workers=int(jobs)) as pool:
        pending = {pool.submit(run_case, case, directory): case.name for case in suite}
        for task in as_completed(pending):
            name = pending[task]
            try:
                task.result()
                print(f"[PASS] {name}", flush=True)
            except (ValueError, OSError, subprocess.TimeoutExpired) as exc:
                failed.append(name)
                print(f"[FAIL] {name} {exc}  {directory / name / 'run.log'}", flush=True)
    print(f"{level}  {len(suite) - len(failed)}/{len(suite)} passed  {time.monotonic() - start:.1f}s")
    if failed:
        print("Failed:", ", ".join(sorted(failed)))
    return int(bool(failed))


if __name__ == "__main__":
    sys.exit(main())

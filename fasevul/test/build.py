"""Build a standalone sim-only FASE + rvcorevul test system."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import zipfile

TEST = Path(__file__).resolve().parent
FASE = TEST.parents[1]
VUL = FASE.parent
OUT = FASE / "build/fasevul"
PACKAGE = TEST.parent / "FaseController"


def model(cores, sv48):
    return OUT / f"rv{cores}-sv{48 if sv48 else 39}"


def build_tools():
    for source, targets in ((VUL, ["vulsimgen", "vulrtlgen"]), (FASE, [])):
        build = source / "build"
        subprocess.run(["cmake", "-S", source, "-B", build], check=True)
        subprocess.run(["cmake", "--build", build, "--parallel", "6",
                        *(["--target", *targets] if targets else [])], check=True)


def build(cores, sv48, archive=False):
    if not 1 <= cores <= 128:
        raise ValueError("CORES must be in 1..128")
    # Anchor relative compiler paths before the generators switch to the VUL root.
    env = os.environ.copy()
    compiler = env.get("VUL_CXX", "")
    if "/" in compiler:
        env["VUL_CXX"] = str(Path(compiler).absolute())
    dest = model(cores, sv48)
    dest.mkdir(parents=True, exist_ok=True)
    package = PACKAGE
    if archive:
        package = dest / "FaseController.vulcomp"
        with zipfile.ZipFile(package, "w", compression=zipfile.ZIP_DEFLATED) as output:
            for path in sorted(PACKAGE.rglob("*")):
                if path.is_file():
                    output.write(path, path.relative_to(PACKAGE))

    # VUL uses a single project source root. Stage the upstream sources
    # and add our adapter and two configuration values only to that copy.
    with tempfile.TemporaryDirectory(dir=dest) as temp:
        project = Path(temp) / "src"
        shutil.copytree(VUL / "rvcorevul/src", project)
        for name in ("Top.vul", "Main.utb"):
            shutil.copyfile(TEST / name, project / name)
        with (project / "header.uh").open("a") as header:
            header.write(f"\nCONFIG(FASE_HARTS, {cores});\nCONFIG(FASE_SV48, {int(sv48)});\n")
        args = ["-m", project / "Main.utb", "-c", package]
        rtl = subprocess.run([VUL / "build/vulrtlgen", *args, "-o", dest / "rtl"], cwd=VUL, env=env,
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if not rtl.returncode or "FaseController has no RTL implementation" not in rtl.stdout:
            raise RuntimeError(rtl.stdout)
        subprocess.run([VUL / "build/vulsimgen", *args, "-o", dest / "sim", "-f"],
                       cwd=VUL, env=env, check=True)
    subprocess.run(["bash", dest / "sim/release.sh"], env=env, check=True)
    print("Built", dest / "sim/Main_O3", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cores", type=int, default=2)
    parser.add_argument("--sv48", action="store_true")
    parser.add_argument("--archive", action="store_true")
    parser.add_argument("--models-only", action="store_true", help="use existing generators and FASE runtime")
    args = parser.parse_args()
    if not args.models_only:
        build_tools()
    build(args.cores, args.sv48, args.archive)

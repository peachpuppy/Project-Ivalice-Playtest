"""Execute ARM and Thumb output from a specific nds_recompile binary against DS hardware vectors."""
import argparse
import hashlib
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--recompiler", type=Path, required=True)
    parser.add_argument("--ndsrecomp", type=Path, required=True)
    parser.add_argument("--cmake", default="cmake", help="CMake executable or command on PATH")
    parser.add_argument("--scratch-parent", type=Path, default=Path.cwd(),
                        help="parent directory for a temporary, automatically removed build")
    args = parser.parse_args()
    cmake = shutil.which(args.cmake)
    if cmake is None:
        parser.error(f"CMake executable unavailable: {args.cmake}")
    with tempfile.TemporaryDirectory(prefix="halfword-", dir=args.scratch_parent) as scratch:
        return exercise(args.recompiler.resolve(), args.ndsrecomp.resolve(), Path(cmake), Path(scratch).resolve())


def exercise(recompiler, ndsrecomp, cmake, work):
    # ARM LDRH r2,[r0,#24] and LDRSH r2,[r1]. Thumb LDRH/LDRSH r0,[r1,r2].
    rows = [(0xe1d021b8, "arm", "arm_unsigned"), (0xe1d120f0, "arm", "arm_signed"),
            (0x5a88, "thumb", "thumb_unsigned"), (0x5e88, "thumb", "thumb_signed")]
    image = b"".join(word.to_bytes(4, "little") for word, _, _ in rows)
    base = 0x02000000
    (work / "fixture.bin").write_bytes(image)
    config = (f'[program]\nname="halfword"\nid="halfword"\ncpu="arm9"\n'
              f'load_address={base}\nsize={len(image)}\nentry_pc={base}\n'
              f'authoritative_entry_points=true\n[identity]\nsha1="{hashlib.sha1(image).hexdigest()}"\n')
    for index, (_, mode, name) in enumerate(rows):
        config += (f'[[entry_point]]\naddr={base + 4 * index}\nmode="{mode}"\n'
                   f'name="{name}"\nsize={2 if mode == "thumb" else 4}\n')
    (work / "fixture.toml").write_text(config)
    subprocess.run([str(recompiler), "--codegen-identity"], check=True)
    subprocess.run([str(recompiler), "--config", "fixture.toml", "--bin", "fixture.bin",
                    "--out", ".", "--bank", "halfword"], cwd=work, check=True)
    runtime = ndsrecomp / "recompiler/armv4t"
    declarations = re.findall(r"^extern\s+([^;\n]+);", (runtime / "runtime_arm.h").read_text(), re.M)
    definitions = {}
    for declaration in declarations:
        name = re.search(r"(\w+)\s*(?:\[[^]]*\])?$", declaration)
        if "(" not in declaration and name:
            definitions[name[1]] = declaration.strip() + " = {0};"
    (work / "globals.inc").write_text("\n".join(definitions.values()))
    shutil.copyfile(Path(__file__).with_name("halfword_probe.c"), work / "halfword_probe.c")
    (work / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.20)\nproject(halfword_check LANGUAGES C)\n"
        "add_executable(halfword_check halfword_probe.c halfword.c)\n"
        "target_compile_features(halfword_check PRIVATE c_std_11)\n"
        "target_compile_definitions(halfword_check PRIVATE NDS_PROFILE_MEM_TIMING=1)\n"
        'target_include_directories(halfword_check PRIVATE "${RUNTIME}" "${COMMON}")\n'
        "enable_testing()\nadd_test(NAME halfword_check COMMAND halfword_check)\n")
    common = ndsrecomp / "external/arm-recomp-core/common"
    subprocess.run([str(cmake), "-S", ".", "-B", "build", f"-DRUNTIME={runtime}", f"-DCOMMON={common}"],
                   cwd=work, check=True)
    subprocess.run([str(cmake), "--build", "build", "--config", "Release"], cwd=work, check=True)
    ctest = cmake.with_name("ctest" + cmake.suffix)
    return subprocess.run([str(ctest), "--test-dir", "build", "-C", "Release", "-V"],
                          cwd=work).returncode


if __name__ == "__main__":
    raise SystemExit(main())

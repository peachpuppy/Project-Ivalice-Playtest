"""Bounded ndsrecomp source-generation probe; never boots or executes a game.

Requires Python 3.8+ and an existing nds_recompile build. No downloads.
Retail inputs, generated C, compiler diagnostics and instruction listings remain
under an explicitly supplied private root. Console output is metadata only.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys


ROM_SHA256 = "3b5d469aae5d351de31a89cf2bf592c98cb5b68cb4efc30b34426a119fee2372"
UPSTREAM_COMMIT = "54967a4e26bcd6ad46445d51bab3214decc3fd59"


def inside(path, root):
    try:
        path.relative_to(root)
        return True
    except ValueError:
        return False


def digest(path):
    result = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            result.update(block)
    return result.hexdigest()


def run_logged(arguments, output, log_name, env=None):
    with (output / log_name).open("wb") as log:
        result = subprocess.run(arguments, stdout=log, stderr=subprocess.STDOUT,
                                cwd=str(output), env=env, timeout=120)
    if result.returncode:
        raise RuntimeError("Command failed; inspect local " + log_name)


def compile_objects(source, output, bank, vcvars):
    # Compile only: unresolved DS runtime services are intentionally not linked.
    # The batch file contains only fixed switches and quoted local paths.
    for path in (source, output, vcvars):
        if any(char in str(path) for char in '"%\r\n!&|<>^'):
            raise RuntimeError("Unsupported command-shell character in build path")
    lines = ['@echo off', 'call "{}" > developer-environment.log 2>&1'.format(vcvars),
             'if errorlevel 1 exit /b 1']
    for stem in (bank, bank + "_dispatch"):
        lines += [
            'cl /nologo /TC /std:c11 /W3 /DNDS_STATIC_CPU=0 '
            '/I"{}" /I"{}" /c "{}.c" /Fo"{}.obj" > "{}.compile.log" 2>&1'.format(
                source / "recompiler" / "armv4t",
                source / "external" / "arm-recomp-core" / "common", stem, stem, stem),
            'if errorlevel 1 exit /b 1',
        ]
    lines.append('exit /b 0')
    wrapper = output / "compile_objects.cmd"
    wrapper.write_text("\r\n".join(lines) + "\r\n", encoding="utf-8")
    run_logged([os.environ.get("COMSPEC", "cmd.exe"), "/d", "/c", str(wrapper)],
               output, "compile-driver.log")
    for stem in (bank, bank + "_dispatch"):
        obj = output / (stem + ".obj")
        if not obj.is_file():
            raise RuntimeError("Compiler reported success without an object file")
        with obj.open("rb") as stream:
            if stream.read(2) != b"\x64\x86":
                raise RuntimeError("Compiled object is not Windows x64 COFF")


def verify_provenance(output, bank, image, entry, file_offset):
    """Match emitted address/assembly records and validation bytes to input.

    This proves origin and lowering coverage, not semantic equivalence. An
    independent execution comparison is a later, separate milestone.
    """
    body = (output / (bank + ".c")).read_text(encoding="utf-8")
    dispatch = (output / (bank + "_dispatch.c")).read_text(encoding="utf-8")
    records = re.findall(r'/\* ([0-9A-Fa-f]{8})\s+([0-9A-Fa-f]{8}) A ([^\n]*?) \*/', body)
    if not records or len(records) * 4 > len(image):
        raise RuntimeError("Generated instruction records are empty or outside the fragment")
    arrays = re.findall(r'static const uint8_t (\w+)_bytes\[\] = \{(.*?)\};', dispatch, re.S)
    if len(arrays) != 1:
        raise RuntimeError("Expected exactly one bounded validation region")
    name, text = arrays[0]
    expected_bytes = bytes(int(word, 16) for word in re.findall(r'0x([0-9A-Fa-f]{2})u', text))
    span = re.search(r'static const NdsStaticValidation ' + re.escape(name) +
                     r' = \{0x([0-9A-Fa-f]+)u, (\d+)u,', dispatch)
    emitted_size = len(records) * 4
    if (not span or int(span[1], 16) != entry or int(span[2]) != emitted_size
            or expected_bytes != image[:emitted_size]):
        raise RuntimeError("Generated validation bytes differ from the original fragment")
    listing = ["address\trom_offset\toriginal_word\tgenerated_assembly_comment"]
    for index, (pc, source_pc, assembly) in enumerate(records):
        address = entry + 4 * index
        if int(pc, 16) != address or int(source_pc, 16) != address:
            raise RuntimeError("Generated instruction addresses do not match input positions")
        original_word = struct.unpack_from("<I", image, index * 4)[0]
        position = "fixture" if file_offset is None else "0x{:X}".format(file_offset + index * 4)
        listing.append("0x{:08X}\t{}\t0x{:08X}\t{}".format(
            address, position, original_word, assembly))
    (output / "instruction-provenance.tsv").write_text("\n".join(listing) + "\n", encoding="utf-8")
    without_comments = re.sub(r'/\*.*?\*/', '', body, flags=re.S)
    if re.search(r'\bruntime_unimplemented_op\s*\(', without_comments):
        raise RuntimeError("Generated source contains an unimplemented instruction abort")
    audit = (output / "audit.log").read_text(encoding="utf-8")
    if not re.search(r'undefined=0\b', audit):
        raise RuntimeError("Decoder audit reported undefined instructions")
    return len(records)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--synthetic", action="store_true")
    mode.add_argument("--rom", type=Path)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True,
                        help="Fresh directory; existing directories are never overwritten")
    parser.add_argument("--private-root", type=Path)
    parser.add_argument("--public-repo", type=Path, required=True)
    parser.add_argument("--vcvars", type=Path,
                        help="Existing vcvars64.bat; enables compile-only verification")
    args = parser.parse_args()
    source, output, public_repo = (p.resolve() for p in
                                   (args.source, args.out, args.public_repo))
    executable = source / "recompiler" / "build-ivalice" / "nds_recompile.exe"
    if not executable.is_file():
        raise RuntimeError("Existing translator executable not found")
    revision = subprocess.run(
        ["git", "--git-dir=" + str(source / ".git"), "rev-parse", "HEAD"],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True).stdout.decode().strip()
    if revision != UPSTREAM_COMMIT:
        raise RuntimeError("Upstream checkout is not at the tested revision")
    if output.exists():
        raise RuntimeError("Output directory already exists; choose a fresh path")
    if inside(output, source) or inside(output, public_repo):
        raise RuntimeError("Probe outputs must be outside both source repositories")
    if args.rom:
        if args.private_root is None:
            raise RuntimeError("Retail mode requires an explicit --private-root")
        private_root = args.private_root.resolve()
        rom = args.rom.resolve()
        if not inside(output, private_root) or output == private_root:
            raise RuntimeError("Retail output must be a child of the private root")
        if not inside(rom, private_root):
            raise RuntimeError("Retail input must be under the private root")
        if rom.stat().st_size != 134217728 or digest(rom) != ROM_SHA256:
            raise RuntimeError("ROM size or SHA-256 does not match the recorded A6FE revision")
        with rom.open("rb") as stream:
            header = stream.read(0x40)
            offset, entry, load, size = struct.unpack_from("<4I", header, 0x20)
            if header[12:16] != b"A6FE" or header[0x1e] != 0:
                raise RuntimeError("Unexpected ROM identification")
            if (offset, entry, load, size) != (0x4000, 0x02000800, 0x02000000, 0x121678):
                raise RuntimeError("ARM9 metadata differs from the recorded header")
            file_offset = offset + entry - load
            stream.seek(file_offset)
            image = stream.read(64)
        if len(image) != 64:
            raise RuntimeError("Truncated ARM9 entry fragment")
        bank = "ffta2_arm9_entry_probe"
        kind = "ffta2_arm9_entry_fragment"
    else:
        # Original test fixture: MOV r0,#7; ADD r0,r0,#5; BX lr.
        entry = 0x02010000
        image = struct.pack("<3I", 0xE3A00007, 0xE2800005, 0xE12FFF1E)
        file_offset = None
        bank = "synthetic_arm9_probe"
        kind = "synthetic_fixture"
    output.mkdir(parents=True)
    metadata = {
        "input_kind": kind, "region_address": "0x{:08X}".format(entry),
        "region_size": len(image), "rom_file_offset": file_offset,
        "image_sha1": hashlib.sha1(image).hexdigest(),
        "image_sha256": hashlib.sha256(image).hexdigest(),
        "translator_sha256": digest(executable),
        "upstream_commit": revision,
        "code_generated": False, "instruction_provenance_verified": False,
        "native_objects_compiled": False, "native_execution": False,
        "game_behavior_verified": False, "game_booted": False,
    }
    metadata_path = output / "result.json"
    try:
        # Disable automatic startup interpretation/relocation discovery. The
        # probe must decode only this fixed fragment, without hardware services.
        env = os.environ.copy()
        env["NDSRECOMP_NO_RELOC_SCAN"] = "1"
        run_logged([str(executable), "--codegen-identity"], output, "codegen-identity.txt", env)
        metadata["codegen_identity"] = (output / "codegen-identity.txt").read_text().strip()
        (output / "fragment.bin").write_bytes(image)
        config = output / "fragment.toml"
        config.write_text(
            '[program]\nname = "Bounded ARM9 entry probe"\nid = "{}"\n'
            'load_address = 0x{:08X}\nsize = {}\nentry_pc = 0x{:08X}\n'
            'authoritative_entry_points = true\n\n[identity]\nsha1 = "{}"\n\n'
            '[[entry_point]]\naddr = 0x{:08X}\nmode = "arm"\n'
            'name = "entry_fragment"\nsize = {}\n'.format(
                bank, entry, len(image), entry, hashlib.sha1(image).hexdigest(), entry, len(image)),
            encoding="utf-8")
        common = [str(executable), "--config", str(config), "--bin", str(output / "fragment.bin")]
        run_logged(common + ["--audit"], output, "audit.log", env)
        run_logged(common + ["--out", str(output), "--bank", bank,
                             "--validate-live-bytes", "--inline-leaf-max-insns", "0"],
                   output, "translation.log", env)
        required = [output / (bank + suffix) for suffix in (".c", ".h", "_dispatch.c")]
        if not all(path.is_file() and path.stat().st_size for path in required):
            raise RuntimeError("Missing or empty generated source artifact")
        metadata["code_generated"] = True
        metadata["generated_sha256"] = {path.name: digest(path) for path in required}
        metadata["verified_instruction_count"] = verify_provenance(
            output, bank, image, entry, file_offset)
        metadata["instruction_provenance_verified"] = True
        if args.synthetic:
            # Check concrete lowering for our independently authored fixture.
            body = required[0].read_text(encoding="utf-8")
            expected = ["_r_02010000 = 0x00000007u;",
                        "_r_02010004 = _rn_02010004 + 0x00000005u;",
                        "_bxt_02010008 = g_cpu.R[14];"]
            if not all(line in body for line in expected):
                raise RuntimeError("Synthetic MOV/ADD/BX lowering differs from expected operations")
        if args.vcvars:
            compile_objects(source, output, bank, args.vcvars.resolve())
            metadata["native_objects_compiled"] = True
    finally:
        metadata_path.write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(metadata, indent=2))
    print("Local artifacts: " + str(output))


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, subprocess.TimeoutExpired) as exc:
        print("Probe stopped: " + str(exc), file=sys.stderr)
        sys.exit(1)

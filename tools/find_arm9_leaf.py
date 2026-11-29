"""Local-only leaf discovery. Never prints instructions or game-derived source."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from probe_arm9_translation import ROM_SHA256, digest, inside

MASK = 0xffffffff
BASE = 0x02000000


def operation(word):
    # Deliberately small independent decoder: unconditional data processing,
    # register r0 result, no flags, no PC/memory/coprocessor operations.
    if word >> 28 != 14 or (word >> 26) & 3 or (word >> 20) & 1:
        return None
    opcode, rn, rd = (word >> 21) & 15, (word >> 16) & 15, (word >> 12) & 15
    if rd != 0 or opcode not in (0, 1, 2, 3, 4, 12, 13, 14, 15):
        return None
    if opcode not in (13, 15) and rn not in (0, 1):
        return None
    if word & (1 << 25):
        amount = ((word >> 8) & 15) * 2
        immediate = word & 255
        rhs = ((immediate >> amount) | (immediate << (32 - amount))) & MASK if amount else immediate
        return opcode, rn, ('immediate', rhs)
    if word & (1 << 4):
        return None
    rm, kind, amount = word & 15, (word >> 5) & 3, (word >> 7) & 31
    if rm not in (0, 1) or (kind == 3 and amount == 0):
        return None
    return opcode, rn, ('register', rm, kind, amount)


def reference(words, r0, r1):
    registers = [r0 & MASK, r1 & MASK]
    for word in words:
        decoded = operation(word)
        if decoded is None:
            raise ValueError('Outside independent decoder contract')
        opcode, rn, operand = decoded
        left = registers[rn] if opcode not in (13, 15) else 0
        if operand[0] == 'immediate':
            right = operand[1]
        else:
            _, rm, kind, amount = operand
            value = registers[rm]
            if kind == 0:
                right = value << amount
            elif kind == 1:
                right = value >> (amount or 32)
            elif kind == 2:
                signed = value if value < 0x80000000 else value - 0x100000000
                right = signed >> (amount or 32)
            else:
                right = (value >> amount) | (value << (32 - amount))
        right &= MASK
        if opcode == 0: result = left & right
        elif opcode == 1: result = left ^ right
        elif opcode == 2: result = left - right
        elif opcode == 3: result = right - left
        elif opcode == 4: result = left + right
        elif opcode == 12: result = left | right
        elif opcode == 13: result = right
        elif opcode == 14: result = left & ~right
        elif opcode == 15: result = ~right
        registers[0] = result & MASK
    return registers[0]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--private-root', type=Path, required=True)
    parser.add_argument('--rom', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--public-repo', type=Path, required=True)
    args = parser.parse_args()
    root, rom, output = (p.resolve() for p in (args.private_root, args.rom, args.out))
    public_repo = args.public_repo.resolve()
    if inside(output, public_repo) or inside(rom, public_repo):
        raise RuntimeError('Original and generated game code must stay outside the public repository')
    if not inside(rom, root) or not inside(output, root) or output == root or output.exists():
        raise RuntimeError('Use private input and a fresh private child output directory')
    if rom.stat().st_size != 134217728 or digest(rom) != ROM_SHA256:
        raise RuntimeError('ROM identity mismatch')
    with rom.open('rb') as stream:
        header = stream.read(0x40)
        offset, entry, base, size = struct.unpack_from('<4I', header, 0x20)
        if (offset, entry, base, size) != (0x4000, 0x02000800, BASE, 0x121678):
            raise RuntimeError('Unexpected ARM9 layout')
        stream.seek(offset)
        image = stream.read(size)
    if len(image) != size:
        raise RuntimeError('Truncated ARM9 image')
    words = [word[0] for word in struct.iter_unpack('<I', image[:len(image) & ~3])]
    inbound = {}
    for index, word in enumerate(words):
        if (word >> 24) & 15 == 11 and word >> 28 != 15:
            signed = word & 0xffffff
            if signed & 0x800000: signed -= 0x1000000
            target = base + index * 4 + 8 + signed * 4
            if base <= target < base + len(image):
                inbound.setdefault(target, []).append(base + index * 4)
    candidates = []
    for address, sites in inbound.items():
        start = (address - base) // 4
        for length in range(1, 5):
            block = words[start:start + length]
            if len(block) != length or start + length >= len(words): break
            if any(operation(word) is None for word in block): break
            if words[start + length] != 0xE12FFF1E: continue
            sample = [reference(block, a, b) for a, b in [(0, 0), (1, 0), (0, 1),
                       (0xffffffff, 0), (0x12345678, 0x89abcdef)]]
            if len(set(sample)) < 2: continue
            # Favor directly called, small, data-dependent functions with
            # multiple operations. Nothing is inferred about gameplay roles.
            score = (length >= 2, len(sites), length)
            candidates.append((score, address, block, sites))
    output.mkdir(parents=True)
    if not candidates:
        raise RuntimeError('No candidate inside the strict leaf contract')
    candidates.sort(reverse=True)
    _, address, block, sites = candidates[0]
    binary = struct.pack('<{}I'.format(len(block) + 1), *(block + [0xE12FFF1E]))
    (output / 'function.bin').write_bytes(binary)
    private = {'address': address, 'rom_offset': offset + address - base,
               'words': block, 'direct_call_sites': sites, 'rom_sha256': ROM_SHA256,
               'bytes': len(binary), 'sha256': hashlib.sha256(binary).hexdigest(),
               'scope': 'register-only leaf candidate; gameplay role and dynamic reachability unverified'}
    (output / 'candidate-private.json').write_text(json.dumps(private, indent=2) + '\n')
    listing = ['address\toriginal_word'] + ['0x{:08X}\t0x{:08X}'.format(address + i*4, word)
               for i, word in enumerate(block + [0xE12FFF1E])]
    (output / 'original-instructions.tsv').write_text('\n'.join(listing) + '\n')
    print(json.dumps({'candidate_count': len(candidates), 'selected_address': '0x{:08X}'.format(address),
                      'selected_bytes': len(binary), 'instruction_count': len(block) + 1,
                      'direct_call_site_count': len(sites), 'private_evidence': str(output)}, indent=2))


if __name__ == '__main__':
    main()

"""Authored checks for the stored-address audit and the table root rule; no guest inputs."""
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import audit_stored_address_roots as audit  # noqa: E402
import prepare_private_overlay_literal_roots as roots  # noqa: E402

LOAD = 0x02132fc0
PUSH, POP, NOP, LEAF, BX = 0xe92d4008, 0xe8bd8008, 0xe1a00000, 0xe3a00001, 0xe12fff1e


def image(*values):
    return b''.join(struct.pack('<I', value) for value in values)


def sort_table():
    """Three functions and a table of their addresses that no LDR literal names, like the roster's sorts."""
    code = [PUSH, POP] * 3 + [NOP]
    table = [LOAD, LOAD + 8, LOAD + 16]
    return image(*code, *table), LOAD + 4 * len(code)


class StoredAddresses(unittest.TestCase):
    def test_every_function_of_a_table_is_a_root(self):
        raw, table = sort_table()
        self.assertEqual(audit.stored_roots(raw, LOAD),
                         {(LOAD + 8 * n, 'arm'): [table + 4 * n] for n in range(3)})
        self.assertEqual(roots.literal_roots(raw, LOAD), {})  # the older rule cannot see them
        self.assertEqual(sorted(roots.table_roots(raw, LOAD)), [LOAD, LOAD + 8, LOAD + 16])

    def test_only_the_compiled_entry_is_left_out(self):
        raw, table = sort_table()
        images = [('main', 0x02000000, image(NOP, NOP)), ('overlay11', LOAD, raw)]
        banks = [(LOAD, raw, {(LOAD, 'arm'), (LOAD + 4, 'arm')})]
        gaps, leaves = audit.audit(images, banks)
        self.assertEqual([(g['image'], g['address'], g['stored_at']) for g in gaps],
                         [('overlay11', hex(LOAD + 8 * n), [['overlay11', hex(table + 4 * n)]]) for n in (1, 2)])
        self.assertEqual(leaves, [])
        banks.append((LOAD, raw, {(LOAD + 8, 'arm'), (LOAD + 16, 'arm')}))
        self.assertEqual(audit.audit(images, banks), ([], []))

    def test_a_bank_of_other_bytes_does_not_count(self):
        raw, _ = sort_table()
        other = image(NOP) + raw[4:]
        gaps, _ = audit.audit([('overlay11', LOAD, raw)], [(LOAD, other, {(LOAD, 'arm')})])
        self.assertEqual(len(gaps), 3)

    def test_images_that_share_addresses_do_not_name_each_other(self):
        target = image(PUSH, POP, NOP, NOP)
        gaps, _ = audit.audit([('overlay1', LOAD, target), ('overlay2', LOAD, image(LOAD, NOP, NOP, NOP))], [])
        self.assertEqual(gaps, [])
        # The main program is in memory together with every overlay.
        gaps, _ = audit.audit([('main', 0x02000000, image(LOAD)), ('overlay1', LOAD, target)], [])
        self.assertEqual([g['stored_at'] for g in gaps], [[['main', '0x2000000']]])

    def test_copied_code_counts_where_it_is_stored(self):
        code = [PUSH, POP] + [NOP] * 16
        raw = image(*code, LOAD)
        bank = (0x01ff8000, image(*code), {(0x01ff8000, 'arm')})
        self.assertEqual(audit.audit([('main', LOAD, raw)], [bank]), ([], []))
        self.assertEqual(len(audit.audit([('main', LOAD, raw)], [])[0]), 1)

    def test_thumb_functions(self):
        raw = struct.pack('<HH', 0xb510, 0xbd10) + image(LOAD | 1, LOAD)
        self.assertEqual(audit.stored_roots(raw, LOAD), {(LOAD, 'thumb'): [LOAD + 4]})
        self.assertEqual(roots.table_roots(raw, LOAD), {})  # the preparer seeds ARM only

    def test_numbers_and_misaligned_words_are_not_functions(self):
        self.assertEqual(audit.stored_roots(image(LOAD + 2, LOAD + 4, LOAD + 0x1000, PUSH), LOAD), {})

    def test_leaf_in_a_table_is_listed_for_reading(self):
        # push function, two leaf functions, then the table of all three
        raw = image(PUSH, POP, LEAF, BX, LEAF, BX, NOP, LOAD, LOAD + 8, LOAD + 16)
        gaps, leaves = audit.audit([('o', LOAD, raw)], [(LOAD, raw, {(LOAD, 'arm'), (LOAD + 8, 'arm')})])
        self.assertEqual(gaps, [])
        self.assertEqual([x['address'] for x in leaves], [hex(LOAD + 16)])

    def test_allowed_images(self):
        result = dict(gaps=[dict(image='overlay13'), dict(image='overlay11')])
        self.assertEqual(audit.open_gaps(result, ['overlay13']), [dict(image='overlay11')])


class PackageAudit(unittest.TestCase):
    """The command itself on an authored package and cartridge header."""

    def build(self, folder, compiled):
        raw, _ = sort_table()
        main = image(*[NOP] * 8)
        rom = bytearray(0x400)
        struct.pack_into('<3I', rom, 0x48, 0x200, 8, 0x240)
        struct.pack_into('<I', rom, 0x54, 32)
        struct.pack_into('<2I', rom, 0x200, 0x280, 0x280 + len(raw))
        struct.pack_into('<8I', rom, 0x240, 11, LOAD, len(raw), 0, 0, 0, 0, 0)
        rom[0x280:0x280 + len(raw)] = raw
        (folder / 'rom.nds').write_bytes(rom)
        (folder / 'boot_header.bin').write_bytes(rom[:0x170])

        def bank(stem, binary, dispatch, load, data, addresses):
            (folder / (stem + '.toml')).write_text('[program]\nload_address=%d\n' % load)
            (folder / binary).write_bytes(data)
            (folder / dispatch).write_text(''.join('    {0x%08Xu, 0u, f, &g_validation_x},\n' % a for a in addresses))
        bank('cpu0', 'image0.bin', 'authored_cpu0_dispatch.c', 0x02000000, main, [0x02000000])
        bank('copy_cpu0_100', 'copy_cpu0_100.bin', 'copy_cpu0_100_dispatch.c', LOAD, raw, compiled)

    def run_audit(self, compiled, *extra):
        with tempfile.TemporaryDirectory() as name:
            folder = Path(name)
            self.build(folder, compiled)
            return audit.main(['--package', name, '--rom', str(folder / 'rom.nds'), '--json', *extra])

    def test_exit_codes(self):
        self.assertEqual(self.run_audit([LOAD]), 1)
        self.assertEqual(self.run_audit([LOAD], '--allow', 'overlay11'), 0)
        self.assertEqual(self.run_audit([LOAD, LOAD + 8, LOAD + 16]), 0)


if __name__ == '__main__':
    unittest.main()

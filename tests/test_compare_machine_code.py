"""tools/compare_machine_code.py on made-up objdump texts: new names are no difference, everything else is one."""
import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / 'tools'))
import compare_machine_code as compare  # noqa: E402

DUMP = """
window.o:\tfile format coff-x86-64

RELOCATION RECORDS FOR [.text$_Z4drawv]:
OFFSET           TYPE                     VALUE
0000000000000003 IMAGE_REL_AMD64_REL32    _Z5pixelii
0000000000000009 IMAGE_REL_AMD64_REL32    .rdata$_ZL5ground

RELOCATION RECORDS FOR [.debug_info]:
OFFSET           TYPE                     VALUE
0000000000000001 IMAGE_REL_AMD64_SECREL   .debug_abbrev

Contents of section .text$_Z4drawv:
 0000 4883ec28 e8000000 00488d0d 00000000  H..(.....H......
 0010 c3                                   .
Contents of section .text$_Z5pixelii:
 0000 8d0411c3                             ....
Contents of section .rdata$_ZL5ground:
 0000 384da200                             8M..
Contents of section .debug_info:
 0000 01020304                             ....
"""


def differences(new_dump):
    return compare.differences(compare.read_sections(DUMP), compare.read_sections(new_dump))


class CompareMachineCode(unittest.TestCase):
    def test_sections_are_read_whole(self):
        draw, pixel, ground = compare.read_sections(DUMP)
        self.assertEqual(draw.contents, '4883ec28e800000000488d0d00000000c3')
        self.assertEqual(len(draw.uses), 2)
        self.assertEqual((pixel.name, pixel.contents, pixel.uses), ('.text$_Z5pixelii', '8d0411c3', []))
        self.assertEqual(ground.contents, '384da200')

    def test_new_names_are_no_difference(self):
        renamed = DUMP.replace('_Z5pixelii', '_Z12screen_pixelii').replace('_ZL5ground', '_ZL11list_ground')
        self.assertEqual(differences(renamed), [])

    def test_debug_information_is_no_difference(self):
        self.assertEqual(differences(DUMP.replace('01020304', '05060708')), [])

    def test_another_instruction_is_found(self):
        self.assertEqual(differences(DUMP.replace('8d0411c3', '8d0412c3')), ['.text$_Z5pixelii'])

    def test_another_constant_is_found(self):
        self.assertEqual(differences(DUMP.replace('384da200', '384da300')), ['.rdata$_ZL5ground'])

    def test_a_call_of_another_function_is_found(self):
        other_call = DUMP.replace('REL32    _Z5pixelii', 'REL32    _Z4drawv')
        self.assertIn('.text$_Z4drawv', differences(other_call))

    def test_a_missing_function_is_found(self):
        without_pixel = DUMP.replace('Contents of section .text$_Z5pixelii:\n 0000 8d0411c3', '')
        self.assertEqual(differences(without_pixel), ['only before: .text$_Z5pixelii'])


if __name__ == '__main__':
    unittest.main()

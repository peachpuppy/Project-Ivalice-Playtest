"""Independent literal boundary vectors; imports neither emitter nor runtime."""
import json
from rendered_source import rendered_form, rendered_sha256


def run_vectors():
    same = [
        ('++x;', '++x;'),
        ('a\r\nb\n', 'a\nb\n'),
        ('a\t/**/ b', 'a\t/**/ b'),
        ('"a \\" /*b*/"', '"a \\" /*b*/"'),
        ("'\\n'", "'\\n'"),
        ('#define X 1\r\n', '#define X 1\n'),
        ('#define X a\\\r\nb\r\n', '#define X a\\\nb\n'),
    ]
    different = [
        ('++x', '+ +x'), ('--x', '- -x'), ('x+=1', 'x+ =1'),
        ('x>>=1', 'x> >=1'), ('x&&y', 'x& &y'), ('x!=y', 'x! =y'),
        ('++x', '+/**/+x'), ('++x', '+/* gap */+x'), ('++x', '+// gap\n+x'),
        ('ab', 'a/**/b'), ('a b', 'a/**/b'), ('x+=1', 'x+/**/=1'),
        ('x\ty', 'xy'), ('x\ny', 'xy'),
        ('"a b"', '"ab"'), ('"/*x*/"', '" "'), ('"//x"', '""'),
        ("'\\n'", "'n'"), ('"a\\\"b"', '"a\\\" b"'),
        ('"a" "b"', '"ab"'),
        ('1u', '1 u'), ('0x10', '0 x10'), ('1e+2', '1e +2'),
        ('0.5', '0 .5'), ('name1', 'name 1'), ('uint32_t x', 'uint32_tx'),
        ('#include "a.h"\n', '#include "a. h"\n'),
        ('#define X 1\nx', '#define X 1 x'),
        ('ab\\\ncd', 'abcd'), ('#define X a\\\nb', '#define X ab'),
        ('#include "a.h"', '# include "a.h"'),
    ]
    for left, right in same:
        assert rendered_form(left) == right, (left, right)
        assert rendered_sha256(left) == rendered_sha256(right)
    for left, right in different:
        assert rendered_form(left) != rendered_form(right), (left, right)
        assert rendered_sha256(left) != rendered_sha256(right)
    invalid = ('x\x00y', 'x\ry', b'++x', None)
    for value in invalid:
        for operation in (rendered_form, rendered_sha256):
            try:
                operation(value)
            except (TypeError, ValueError):
                pass
            else:
                raise AssertionError('invalid source accepted')
    # Fixed published SHA256 vector; not a digest learned from native execution.
    assert rendered_sha256('abc') == 'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad'
    return {'same_transport_vectors':len(same),'different_render_vectors':len(different),
            'invalid_input_vectors':len(invalid),'fixed_digest_vectors':1,
            'assertions':2*len(same)+2*len(different)+2*len(invalid)+1}


if __name__ == '__main__':
    print('PASS: '+json.dumps(run_vectors(),sort_keys=True))

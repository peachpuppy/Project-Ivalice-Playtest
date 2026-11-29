"""Exact-render comparisons: independent boundaries plus real current callers."""
import hashlib
from pathlib import Path
import sys
import unittest
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from rendered_source import rendered_form,rendered_sha256
from rendered_source_vectors import run_vectors
import result_classification_profile as result
import post_classification_profile as post
import prepare_authored_result_classification as authored_result
import prepare_authored_post_classification as authored_post

def function(pc,body,name=None):
    return ('\nvoid %s(void) {\n'
        '    if (g_cpu.R[15] != 0x%08Xu) {\n'
        '        switch (g_cpu.R[15]) {\n'
        '            default: runtime_dispatch_bad_entry(g_cpu.R[15]); return;\n'
        '        }\n    }\nL_%08X:\n'
        '    /* %08X  %08x A authored */\n%s\n}\n')%(name or 'probe_%08x'%pc,pc,pc,pc,pc,body)

def result_profile():
    return result.derive({'entry':0x1000,'words':[0xe1b06000,0x1a00000d],
        'stop':[{'pc':0x1008,'word':0xe3500000,'dispatched':False},
                {'pc':0x1040,'word':0xe3500000,'dispatched':False}]})

class RenderedEmissionTests(unittest.TestCase):
    def test_independent_literal_vectors(self):
        self.assertEqual(run_vectors(),{'same_transport_vectors':7,'different_render_vectors':31,
            'invalid_input_vectors':4,'fixed_digest_vectors':1,'assertions':85})
        self.assertEqual(hashlib.sha256((ROOT/'tools/rendered_source.py').read_bytes()).hexdigest(),
            'cf6bbad3055d38448f5c465378eca58f01d3403af4c4ff1bc572193bea958f02')
    def test_extraction_preserves_render_and_rejects_unsupported_grammar(self):
        body='    ++counter;\n    /* preserve { } spacing */\n    value = a + ++b;'
        good=function(0x1000,body)
        expected='\n'+body+'\n}'
        self.assertEqual(result.instruction_section(good,0x1000),expected)
        self.assertEqual(result.instruction_section(good.replace('\n','\r\n'),0x1000),expected)
        for text in [good.replace('++counter','+ +counter'),good.replace('a + ++b','a++ + b'),
                     good.replace('preserve { } spacing','preserve {} spacing')]:
            self.assertNotEqual(result.instruction_section(text,0x1000),expected)
        for bad in ['    char *s="{";','    char c=\'}\';','    // }\n    ++counter;',
                    '    #define X 1\n    ++counter;','    coun\\\nter++;','    /* unterminated',
                    '    /* nested /* comment */ ++counter;','    ++counter;\x00']:
            with self.assertRaises(ValueError):result.instruction_section(function(0x1000,bad),0x1000)
        for changed in [good.replace('L_00001000:','L_00001004:'),good.replace('switch (g_cpu.R[15])','switch (g_cpu.R[14])'),
                        good.replace('    /* 00001000','    ++counter;\n    /* 00001000'),good.replace('00001000 A','00001004 A'),
                        good.replace('++counter;','/* 00001004  00001004 A extra */ ++counter;')]:
            with self.assertRaises(ValueError):result.instruction_section(changed,0x1000)
    def test_real_profile_comparers_reject_old_operator_collisions(self):
        profiles=[(result.check_private_emission,result_profile()),(post.check_private_emission,post.authored()[2])]
        for compare,p in profiles:
            body='    ++g_insn_count[g_nds_active];\n    value = a + ++b;'
            reference=''.join(function(pc,body) for pc in p['pc'])
            compare(reference,reference,p);compare(reference.replace('\n','\r\n'),reference,p)
            for old,new in [('++g_insn_count','+ +g_insn_count'),('++g_insn_count','+/**/+g_insn_count'),
                            ('a + ++b','a++ + b'),('value = a','value= a')]:
                changed=reference.replace(old,new,1);self.assertNotEqual(changed,reference)
                with self.assertRaises(ValueError):compare(changed,reference,p)
    def test_fixture_substitutions_keep_literal_comment_and_tag_spelling(self):
        before='    _value_0000100C = 0x0000100Cu; /* fall-through 0x0000100C */'
        after='    _value_00ABCDE0 = 0x00ABCDE0u; /* fall-through 0x00ABCDE0 */'
        self.assertEqual(result.replace_instruction_addresses(before,{0x100c:0x00abcde0}),after)
        p=result_profile();p.update(entry=0x2000,pc=[0x2000,0x2004],stop=[0x2008,0x2040],destination=4)
        reference=function(0x1000,'    g_cpu.R[6] = g_cpu.R[0];\n    g_cpu.R[15] = 0x00001004u;')+function(0x1004,'    /* fall-through to 0x00001008 */\n    g_cpu.R[15] = 0x00001040u;')
        actual=function(0x2000,'    g_cpu.R[4] = g_cpu.R[0];\n    g_cpu.R[15] = 0x00002004u;')+function(0x2004,'    /* fall-through to 0x00002008 */\n    g_cpu.R[15] = 0x00002040u;')
        result.check_private_emission(actual,reference,p)
    def test_marker_line_cannot_hide_executable_code_between_comments(self):
        for compare,p in [(result.check_private_emission,result_profile()),
                          (post.check_private_emission,post.authored()[2])]:
            reference=''.join(function(pc,'    ++g_insn_count[g_nds_active];') for pc in p['pc'])
            compare(reference,reference,p)
            for insertion in [' g_cpu.R[0] = 0u; /* hidden */', ' /* second comment */']:
                changed=reference.replace(' A authored */\n',' A authored */'+insertion+'\n',1)
                self.assertNotEqual(changed,reference)
                with self.assertRaises(ValueError):compare(changed,reference,p)
    def test_current_fixtures_are_versioned_and_legacy_bytes_unchanged(self):
        for path,wanted in [('tests/fixtures/result-classification-v1/accounting.json','e3b3876212f93dc554d1a4055adedcf2f1d0daf2584218fa000df5637b7e01ea'),
                            ('tests/fixtures/post-classification-v1/accounting.json','e32420f68a009bf91cfbd5ced089698b6a6ae458124220493c9f48eb0d2504ed')]:
            self.assertEqual(hashlib.sha256((ROOT/path).read_bytes()).hexdigest(),wanted)
        for authored in (authored_result,authored_post):
            self.assertIn('-v2/',authored.ACCOUNTING_PATH)
            self.assertEqual(authored.accounting()['normalizer_sha256'],'cf6bbad3055d38448f5c465378eca58f01d3403af4c4ff1bc572193bea958f02')
        raw=b'++counter;\n';crlf=raw.replace(b'\n',b'\r\n')
        self.assertNotEqual(hashlib.sha256(raw).hexdigest(),hashlib.sha256(crlf).hexdigest())
        self.assertEqual(rendered_sha256(raw.decode()),rendered_sha256(crlf.decode()))
    def test_copy_tail_has_no_whitespace_erasing_backdoor(self):
        prefix='/* 00001000 00001000 A */ '
        suffix='\n/* 00001004 00001004 A */\n/* 00006000 00006000 T */\n/* 00006002 00006002 T */'
        good=prefix+authored_result.COPY_TAIL+'runtime_tick(1);'+suffix
        authored_result.check_copy_tail(good)
        for old,new in [('g_cpu.R[6]','g_cpu .R[6]'),(' = _rm',' =  _rm'),('cpsr_c()','cpsr_c( )')]:
            changed=good.replace(old,new,1);self.assertNotEqual(changed,good)
            with self.assertRaises(ValueError):authored_result.check_copy_tail(changed)
if __name__=='__main__':unittest.main()

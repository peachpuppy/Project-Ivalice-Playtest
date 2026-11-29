"""Authored ABI-review binding boundaries; no game input or execution."""
import copy
import hashlib
import json
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import prepare_private_r2_callback_roots as prep


class ReviewBinding(unittest.TestCase):
    def setUp(self):
        self.load=0x02000000;self.raw=bytes(range(128))
        self.review=dict(schema='ivalice-r2-object-callback-review-v1',status='STATIC_REVIEWED_NOT_NEW_CALLBACK_EXECUTION',
            resident_load=self.load,resident_sha256=hashlib.sha256(self.raw).hexdigest(),callee=self.load+16,
            callback_register=2,record_callback_offset=0,ranges=[dict(start=self.load,size=32,sha256=hashlib.sha256(self.raw[:32]).hexdigest())])

    def bind(self,review=None,raw=None,callee=None):
        data=json.dumps(review or self.review).encode()
        request=dict(independent_review_sha256=hashlib.sha256(data).hexdigest(),contract=dict(callee=callee or self.load+16))
        return prep.bind_review(request,data,self.raw if raw is None else raw,self.load)

    def test_exact_review_binds_own_resident_bytes(self):
        self.assertEqual(self.bind(),self.review)

    def test_same_addresses_in_another_image_cannot_reuse_review(self):
        with self.assertRaisesRegex(ValueError,'binding differs'):self.bind(raw=b'x'+self.raw[1:])
        with self.assertRaisesRegex(ValueError,'binding differs'):self.bind(callee=self.load+20)

    def test_changed_review_bytes_require_new_independent_hash(self):
        data=json.dumps(self.review).encode();request=dict(independent_review_sha256='0'*64,contract=dict(callee=self.load+16))
        with self.assertRaisesRegex(ValueError,'binding differs'):prep.bind_review(request,data,self.raw,self.load)

    def test_missing_wrong_or_out_of_range_instruction_evidence_refuses(self):
        for alteration in ('missing','digest','bounds','mode'):
            review=copy.deepcopy(self.review)
            if alteration=='missing':review['ranges']=[]
            elif alteration=='digest':review['ranges'][0]['sha256']='0'*64
            elif alteration=='bounds':review['ranges'][0]['start']=self.load+128
            else:review['callback_register']=1
            with self.subTest(alteration=alteration),self.assertRaises(ValueError):self.bind(review)


if __name__=='__main__':unittest.main()

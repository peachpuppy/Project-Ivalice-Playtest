"""Authored copied-code bounds and immutable-source version selection only."""
from pathlib import Path
import sys,tempfile,unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from private_dev_copies import copied_target_allowed,copied_config_sources
class CopyTests(unittest.TestCase):
    def test_bounds(self):
        for cpu,start in [(0,0),(0,0x01fffff0),(0,0x02200000),(0,0x023ffff0),(1,0x02000000),(1,0x037f8000)]:
            self.assertTrue(copied_target_allowed(cpu,start,start,16))
        for cpu,start,size in [(0,0x023ffff8,16),(0,0x02400000,16),(0,-4,16),(2,0x02200000,16),(0,0x02200000,4),(0,0x02200000,16388)]:
            self.assertFalse(copied_target_allowed(cpu,start,start,size))
        self.assertFalse(copied_target_allowed(0,0x02200000,0x02200010,16))
    def test_source_mapping(self):
        with tempfile.TemporaryDirectory() as folder:
            p=Path(folder);data=bytes(range(64));load=0x02000000;target=0x02200000
            copy=dict(id='copy_cpu0_0',cpu=0,source_start=load+8,runtime_start=target,size=16,source_kind='loader_image_copy')
            (p/'copy_cpu0_0.bin').write_bytes(data[8:24])
            overlay=dict(copy,id='copy_cpu0_1',source_kind='owned_rom_overlay')
            different=dict(copy,id='copy_cpu0_2',source_start=load+24)
            result=copied_config_sources(p,[copy,overlay,different],0,load+12,target+4,load,data)
            self.assertEqual(result,[p/'copy_cpu0_0.toml'])
            old=dict(copy);old.pop('source_kind')
            self.assertEqual(copied_config_sources(p,[old],0,load+8,target,load,data),result)
            (p/'copy_cpu0_0.bin').write_bytes(b'wrong')
            with self.assertRaisesRegex(ValueError,'differs'):copied_config_sources(p,[copy],0,load+8,target,load,data)
    def test_resident_mapping(self):
        with tempfile.TemporaryDirectory() as folder:
            p=Path(folder);data=bytes(range(64));load=0x02000000
            bank=dict(id='copy_cpu0_0',cpu=0,source_start=load,runtime_start=load,size=64,source_kind='resident_initial_image')
            (p/'copy_cpu0_0.bin').write_bytes(data)
            self.assertEqual(copied_config_sources(p,[bank],0,load+4,load+4,load,data),[p/'cpu0.toml',p/'copy_cpu0_0.toml'])
            bank['size']=65
            with self.assertRaisesRegex(ValueError,'outside'):copied_config_sources(p,[bank],0,load,load,load,data)
if __name__=='__main__':unittest.main()

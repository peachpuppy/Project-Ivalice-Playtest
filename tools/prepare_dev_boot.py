"""Connected authored boot demo for both generated native CPU banks. No ROM."""
import argparse
import struct
from pathlib import Path
from prepare_dev_banks import BASE,prepare


def immediate(value):
    for rot in range(16):
        for imm in range(256):
            if ((imm>>(2*rot))|(imm<<((32-2*rot)%32)))&0xffffffff==value:return rot<<8|imm
    raise ValueError('authored immediate not encodable')


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source',type=Path,required=True);p.add_argument('--out',type=Path,required=True);a=p.parse_args()
    image=bytearray(2048);entries=[]
    def arm(off,word):
        struct.pack_into('<I',image,off,word);entries.append(('a'+str(off),BASE+off,'arm',4))
    def mov(reg,value):return 0xe3a00000|reg<<12|immediate(value)
    def branch(off,target,link=False,cond=14):return cond<<28|0x0a000000|(int(link)<<24)|(((target-off-8)//4)&0xffffff)
    words=[0xe588c000,mov(1,0x80),0xe5c61000,mov(1,0x20000),0xe5851000,
           mov(1,0x8000),0xe1c210b0,mov(1,1),0xe5841000,mov(1,42),0xe5831000,
           branch(44,128,True),0xe1a0e00b,0xe12fff1a]
    for i,w in enumerate(words):arm(i*4,w)
    for o,w in [(96,0xe5901000),(100,0xe351001f),(104,branch(104,0x1f0,False,1)),
                (108,0xe2444004),(112,0xe1d420b0),(116,0xe1c420b0),(120,branch(120,124)),
                (128,0xe92d4000),(132,0xe2899001),(136,0xe8bd8000)]:arm(o,w)
    for i,w in enumerate([0x211f,0x8039,0x6001,0x4770]):
        struct.pack_into('<H',image,256+2*i,w);entries.append(('t'+str(i),BASE+256+2*i,'thumb',2))
    arm(288,0xe121f001) # MSR cpsr_c,r1: exercise supported/unsupported mode requests.
    arm(292,0xee111f10) # MRC p15,0,r1,c1,c0,0: control readback.
    struct.pack_into('<H',image,264,0x434b);entries.append(('thumb_mul',BASE+264,'thumb',2))
    arm(312,0xe16f3f11) # CLZ r3,r1.
    arm(308,0xe0030291) # MUL r3,r1,r2.
    arm(300,0xe121f001) # MSR cpsr_c,r1, followed by privileged-only MCR.
    arm(304,0xee012f10) # MCR p15,0,r2,c1,c0,0.
    # Connected TCM load-mode copy, then execution through the remapped fetch view.
    for off,word in [(144,0xee091f31),(148,0xee012f10),(152,0xe89000f0),
                     (156,0xe88000f0),(160,0xe5c0a000),(164,0xee013f10),
                     (168,0xee118f10),(172,mov(9,0x66)),(176,0xe12fff1e)]:arm(off,word)
    cpu1=[mov(1,0x8000),0xe1c210b0,0xe1d210b0,0xe3110000|immediate(0x100),
          branch(400,392,False,1),0xe5931000,0xe5801004,0xe1c410b0,0xe1d560b0,branch(420,448)]
    for i,w in enumerate(cpu1):arm(384+4*i,w)
    # Second post-loader layout: separate entry points and DS shared/private RAM.
    for off,words2 in [(320,[mov(1,7),0xe5801000,0xe5831000,0xe12fff1e]),
                       (352,[mov(1,9),0xe5801004,0xe5821000,0xe12fff1e])]:
        for i,w in enumerate(words2):arm(off+4*i,w)
    for off,word in [(452,0xe8900030),(456,0xe8810030),(460,0xe5c12000),(464,0xe12fff11)]:arm(off,word)
    for off,word in [(628,0xee097f11),(632,0xee018f10),(636,0xe5806000),
                     (640,0xe5840000),(644,0xe5841004),(648,0xe5842008),(652,0xe1d430ba),
                     (656,0xe5915000),(660,0xe5909000),(664,0xe12fff1e)]:arm(off,word)
    for off,word in [(672,0xe5840000),(676,0xe5841004),(680,0xe5842008),
                     (684,0xe1d430ba),(688,0xe12fff1e)]:arm(off,word)
    for off,word in [(704,0xe5840000),(708,0xe1a07007),(712,0xe1d430b0),(716,0xe1c420b2),
                     (720,0xe1d450b0),(724,0xe1a07007),(728,0xe1d460b0),(732,0xe12fff1e)]:arm(off,word)
    for off,word in [(744,0xe1d430b0),(748,0xe5c40000),(752,0xe1d450b0),
                     (756,0xe1c420b0),(760,0xe1d460b0),(764,0xe12fff1e)]:arm(off,word)
    for off,word in [(864,0xe1c400b0),(868,0xe1d430b0),(872,0xe12fff1e)]:arm(off,word)
    for off,word in [(896,0xee018f10),(900,0xe5867000),(904,0xe121f001),
                     (908,mov(9,0x66)),(912,0xe12fff1e)]:arm(off,word)
    for off,word in [(560,0xee018f10),(564,0xe5867000),(568,0xe121f001),(572,0xe12fff1a)]:arm(off,word)
    for i,word in enumerate([0x46c0,0x4802,0x6002,0x4699,0x4770]):
        struct.pack_into('<H',image,520+2*i,word);entries.append(('irq_thumb_resume_'+str(i),BASE+520+2*i,'thumb',2))
    struct.pack_into('<I',image,532,0x04000208)
    for off,word in [(928,0xe10f2000),(932,0xe5842008),(936,0xe14f2000),(940,0xe584200c),
                     (944,mov(1,1)),(948,0xe5841000),(952,mov(2,0x04000000)),(956,0xe5825214),
                     (960,mov(0,0x44)),(964,mov(1,0x55)),(968,mov(2,0x66)),(972,mov(3,0x77)),
                     (976,mov(12,0x88)),(980,0xe12fff1e)]:arm(off,word)
    for i,word in enumerate([0x4804,0x6005,0x2001,0x6020,0x2044,0x2155,0x2266,0x2377,0x4770]):
        struct.pack_into('<H',image,1000+2*i,word);entries.append(('irq_thumb_'+str(i),BASE+1000+2*i,'thumb',2))
    struct.pack_into('<I',image,1020,0x04000214)
    for off,word in [(1100,0xe1c400b0),(1104,0xe1c410b2),(1108,0xe1d450b0),(1112,0xe3150080),
                     (1116,branch(1116,1108,False,1)),(1120,0xe1c420b0),(1124,0xe1c430b2),
                     (1128,0xe1d450b0),(1132,0xe3150080),(1136,branch(1136,1128,False,1)),
                     (1140,0xe1d460b2),(1144,0xe5947054),(1148,0xe12fff1e)]:arm(off,word)
    # Native MMIO writes, hardware busy polling, then quotient/remainder reads.
    for off,word in [(1200,0xe1c400b0),(1204,0xe5841010),(1208,0xe5843014),
                     (1212,0xe5842018),(1216,0xe584301c),(1220,0xe1d450b0),
                     (1224,0xe3150902),(1228,branch(1228,1220,False,1)),
                     (1232,0xe5946020),(1236,0xe5947028),(1240,0xe594a024),(1244,0xe12fff1e)]:arm(off,word)
    for off,word in [(1260,0xe1c400b0),(1264,0xe5841008),(1268,0xe584200c),
                     (1272,0xe1d450b0),(1276,0xe3150902),(1280,branch(1280,1272,False,1)),
                     (1284,0xe5946004),(1288,0xe12fff1e)]:arm(off,word)
    struct.pack_into('<2H',image,1300,0xdf0e,0x4770);entries.append(('authored_crc16',BASE+1300,'thumb',4))
    for i,word in enumerate([0xdf0e,0x4441,0xdf0e,0x4770]):
        struct.pack_into('<H',image,1320+2*i,word);entries.append(('authored_crc_split_'+str(i),BASE+1320+2*i,'thumb',2))
    for off,word in [(1340,0xe5840000),(1344,0xe5945000),(1348,0xe1c410b4),
                     (1352,0xe5946004),(1356,0xe5872000),(1360,0xe5978000),
                     (1364,0xe5890000),(1368,0xe599a000),(1372,0xe5d4b001),
                     (1376,0xe5843008),(1380,0xe12fff1e)]:arm(off,word)
    for off,word in [(1420,0xe5840004),(1424,0xe5841008),(1428,0xe584200c),
                     (1432,0xe5853000),(1436,0xe5846000),(1440,0xe2577001),
                     (1444,branch(1444,1440,False,1)),(1448,0xe5948000),(1452,0xe12fff1e),
                     (1460,0xe2599001),(1464,branch(1464,1460,False,1)),(1468,0xe12fff1e)]:arm(off,word)
    for off,word in [(1480,0xe1c400b0),(1484,0xe1d450b0),(1488,0xe3150004),
                     (1492,branch(1492,1484,False,0)),(1496,0xe1d460b2),
                     (1500,0xe5947210),(1504,0xe12fff1e)]:arm(off,word)
    for off,word in [(1512,0xe1d450b0),(1516,0xe1c400b0),(1520,0xe1d460b0),
                     (1524,0xe5147004),(1528,0xe1d480b2),(1532,0xe12fff1e)]:arm(off,word)
    for off,word in [(1552,0xe1d450b0),(1556,0xe1c400b0),(1560,0xe1d460b0),(1564,0xe12fff1e)]:arm(off,word)
    for off,word in [(1600,0xe1c400b0),(1604,0xe1d450b0),(1608,0xe1c610b0),
                     (1612,0xe1c400b0),(1616,0xe1d470b0),(1620,0xe12fff1e)]:arm(off,word)
    for off,word in [(1640,0xe1c610b0),(1644,0xe1c400be),(1648,0xe1d451b0),
                     (1652,0xe1c720b0),(1656,0xe1d780b0),(1660,0xe5893000),
                     (1664,0xe599a000),(1668,0xe12fff1e)]:arm(off,word)
    for off,word in [(1680,0xe5840000),(1684,0xe12fff17),(1720,0xe5840000),
                     (1724,0xee072f90),(1728,0xe5956000),(1732,0xe12fff1e),
                     (1740,0xe5840000),(1744,0xef060000),(1748,0xe5956000),(1752,0xe12fff1e),
                     (1760,0xe5840000),(1764,0xe5c82000),(1768,0xe5956000),(1772,0xe12fff1e)]:arm(off,word)
    for i,word in enumerate([0xdf06,0x682e,0x4770]):
        struct.pack_into('<H',image,1696+2*i,word);entries.append(('halt_timer_'+str(i),BASE+1696+2*i,'thumb',2))
    # Native cartridge command, repeating one-word DMA, busy polling and IF.
    for off,word in [(1780,0xe1c430b0),(1784,0xe5840008),(1788,0xe584100c),
                     (1792,0xe5886000),(1796,0xe5887004),(1800,0xe5889008),
                     (1804,0xe5842004),(1808,0xe5945004),(1812,0xe3150102),
                     (1816,branch(1816,1808,False,1)),(1820,0xe597a000),
                     (1824,0xe59cb000),(1828,0xe12fff1e)]:arm(off,word)
    # Native geometry FIFO DMA, stalls, IRQ level and matrix-result readback.
    for off,word in [(1840,0xe1c530b0),(1844,0xe5869000),(1848,0xe5840000),
                     (1852,0xe5841004),(1856,0xe5842008),(1860,0xe5948008),
                     (1864,0xe3180102),(1868,branch(1868,1860,False,1)),
                     (1872,0xe5969000),(1876,0xe3190302),(1880,branch(1880,1872,False,1)),
                     (1884,0xe597a000),(1888,0xe597b03c),(1892,0xe59c0000),
                     (1896,0xe3a02000),(1900,0xe5862000),(1904,0xe59c1000),(1908,0xe12fff1e)]:arm(off,word)
    struct.pack_into('<2I',image,768,0xe3a09066,0xe12fff1e)
    for off,word in [(600,0xe89000f0),(604,0xe88100f0),(608,0xe12fff18)]:arm(off,word)
    struct.pack_into('<8H',image,832,0xb500,0xf000,0xf803,0x2334,0xbd00,0x46c0,0x2256,0x4770)
    struct.pack_into('<2H',image,480,0xdf03,0x4770);entries.append(('unadmitted_service',BASE+480,'thumb',4))
    struct.pack_into('<H',image,484,0x6822);entries.append(('peer_marker_read',BASE+484,'thumb',2))
    struct.pack_into('<2H',image,488,0xdf0b,0x4770);entries.append(('authored_cpuset',BASE+488,'thumb',4))
    struct.pack_into('<2H',image,496,0xdf01,0x4770);entries.append(('unsupported_swi1',BASE+496,'thumb',4))
    prepare(a.source.resolve(),a.out.resolve(),(image,entries),Path(__file__).resolve())
    path=a.out/'dev_image.inc'
    if not path.exists():path.write_text('static const unsigned char authored_image[] = {'+','.join(str(b) for b in image)+'};\n')


if __name__=='__main__':main()

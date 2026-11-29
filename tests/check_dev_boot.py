import os
import re
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

software_3d=len(sys.argv)>3 and sys.argv[3]=="1"
exe=sys.argv[1];root=Path(tempfile.mkdtemp(prefix='dev-run-',dir=sys.argv[2]))
for mode,reason in [('dma-hblank',None),('limit-wide',None),('wall-custom',None),('wall-invalid','invalid wall time profile'),('save-native',None),('save-native-wel',None),('geometry-native',None),('card-native-arm9',None),('card-native-arm7',None),('boot-header-first',None),('boot-header-fs',None),('boot-header-last',None),('boot-header-empty',None),('boot-header-write',None),('trace-dma-half','authored trace end'),('trace-dma-copy','authored trace end'),('trace-dma-timed','DMA timed trigger unavailable'),('trace-io','unsupported MMIO write'),('trace-tcm-stale','changed or unmapped compiled code'),('trace-spi-native-touch','SPI touchscreen transfer unavailable'),('halt-peer-arm7',None),('halt-both',None),('halt-noclock-arm7','halt requires cycle scheduler'),('halt-ime-off-arm9','halt idle limit'),('halt-arm7',None),('halt-arm9',None),('halt-pending-arm7',None),('halt-pending-arm9',None),('halt-cp15-arm9',None),('halt-arm-swi-arm7',None),('halt-arm-swi-arm9',None),('halt-port-arm7',None),('spi-native-temperature',None),('spi-native-touch-idle',None),('wifi-native',None),('wifi-wait-native',None),('rtc-native',None),('input-native',None),('video-2d',None),('video-3d','3D layer unsupported'),('video-fifo','main-memory display unsupported'),('raster-arm9',None),('raster-arm7',None),('sound-native',None),('sound-pcm-native',None),('copy-source-index','invalid copy source image'),('copy-source-hidden','copy source image hidden from CPU'),('crc16-9',None),('crc16-7',None),('crc16-zero-9',None),('crc16-zero-7',None),('crc16-split-9',None),('crc16-split-7',None),('crc16-address-9','GetCRC16 requires even address and size'),('crc16-odd-7','GetCRC16 requires even address and size'),('crc16-wrap-9','GetCRC16 address wrap'),('crc16-unmapped-7','unmapped memory (WRAM/TCM unavailable)'),('math-div',None),('math-div-negative',None),('math-div-zero',None),('math-sqrt',None),('math-sqrt64',None),('normal',None),('spi-native-status',None),('spi-native',None),('spi-native-battery',None),('spi-native-irq',None),('spi-native-firmware','SPI firmware transfer unavailable'),('spi-native-touch','SPI touchscreen transfer unavailable'),('irq-native9',None),('irq-native9-resume',None),('irq-native7-resume',None),('irq-native9-f-clear',None),('irq-wrapper-limit','IRQ wrapper limit'),('irq-native7',None),('irq-native9-thumb',None),('irq-masked',None),('irq-native7-thumb','ARM7 Thumb IRQ handler unsupported'),('irq-bad-stack','IRQ stack invalid'),('irq-bad-return','IRQ return without active wrapper'),('logo-read',None),('logo-end','BIOS memory unavailable'),('logo-execute','changed or unmapped compiled code'),('logo-write','unsupported MMIO write'),('logo-outside','BIOS memory unavailable'),('logo-arm7','unsupported MMIO read'),('bios-memory','BIOS memory unavailable'),('slot-rom',None),('slot-pattern',None),('slot-arm7',None),('slot-sram',None),('slot-unselected',None),('slot-timing',None),('slot-arm7-timing',None),('exmem',None),('exmem-mode','EXMEM physical RAM mode change unsupported'),('post-arm9',None),('post-arm7',None),('post-halt','halt idle limit'),('cpuset-word-9',None),('cpuset-word-7',None),('cpuset-half-9',None),('cpuset-half-7',None),('cpuset-fill-9',None),('cpuset-fill-7',None),('cpuset-overlap-9',None),('cpuset-zero-9',None),('cpuset-unaligned-9','CpuSet requires aligned addresses'),('timer-arm9',None),('timer-arm7',None),('dma-low',None),('dma-low-read','unmapped memory (WRAM/TCM unavailable)'),('dma-copy',None),('dma-half',None),('dma-fill',None),('dma-tcm',None),('dma-timed','DMA timed trigger unavailable'),('wait-arm9',None),('wait-zero9',None),('wait-invalid9','WaitByLoop invalid delay'),('wait-by-loop',None),('wait-peer',None),('wait-zero',None),('wait-invalid','WaitByLoop invalid delay'),('bios-unsupported','BIOS/SWI unsupported'),('wram-copy',None),('wram-thumb-copy',None),('wram-copy-stale','changed or unmapped compiled code'),('unsorted','native bank must be sorted'),('duplicate',None),('clz-0',None),('clz-1',None),('clz-2',None),('clz-3',None),('clz-4',None),('multiply-arm9',None),('multiply-arm7',None),('multiply-thumb9',None),('multiply-thumb7',None),('wram-0',None),('wram-1',None),('wram-2',None),('wram-3',None),('main-mirror',None),('second',None),('image-data',None),('overlap',None),('status',None),('vcount',None),('palette',None),('palette-native',None),('oam',None),('oam-native',None),('cp15',None),('tcm-copy',None),('tcm-stale','changed or unmapped compiled code'),('banked',None),('user-mrc','User coprocessor undefined-instruction exception unavailable'),('user-mcr','User coprocessor undefined-instruction exception unavailable'),('invalid-mode','invalid CPU mode/status request'),('shared-code','changed or unmapped compiled code'),('limit','instruction limit'),('ipc-limit','IPC event limit'),('missing','missing native code'),('io','unsupported MMIO write'),('irq','IRQ exception delivery unsupported'),('tcm','TCM unavailable'),('private','unmapped or read-only memory'),('dependency','changed or unmapped native dependency'),('bad-span','changed or unmapped compiled code'),('code-write',None)]:
    if mode=="geometry-native" and not software_3d:continue
    if mode=="video-3d" and software_3d:reason=None
    output=root/mode
    r=subprocess.run([exe,str(output),mode],capture_output=True,text=True,timeout=5)
    if mode=='limit-wide':assert 'configured_instruction_limit=64000000000' in r.stdout
    if reason:
        assert r.returncode==86 and reason in r.stderr,(mode,r.stdout,r.stderr)
        assert 'cpu=' in r.stderr and 'pc=' in r.stderr and 'mode=' in r.stderr
        if mode.startswith('trace-'):
            header=re.search(r'DEV_MEMORY_TRACE_BEGIN instructions=(\d+) buses=(\d+)',r.stderr);assert header
            assert 0<int(header[1])<=128 and 0<int(header[2])<=512
            assert r.stderr.count('TRACE_INSN step=')==int(header[1]) and r.stderr.count('TRACE_BUS step=')==int(header[2])
            assert 'DEV_MEMORY_TRACE_END' in r.stderr
            if mode in ('trace-tcm-stale','trace-dma-copy','trace-dma-timed','trace-dma-half'):
                assert 'DEV_WORD_WATCH_BEGIN' in r.stderr and 'DEV_WORD_WATCH_END' in r.stderr
                if mode=='trace-tcm-stale':
                    assert 'source=2' in r.stderr and 'width=1 before=' in r.stderr
                    assert 'DEV_WATCH_WINDOW_BEGIN' in r.stderr and 'trigger_hit=2' in r.stderr and 'DEV_WATCH_WINDOW_END' in r.stderr
                    assert 'WINDOW_BUS step=' in r.stderr and 'WINDOW_INSN step=' in r.stderr
                if mode=='trace-dma-timed':assert 'source=1' in r.stderr and 'after=11223344 complete=1' in r.stderr
                if mode=='trace-dma-half':assert 'WATCH_READ step=' in r.stderr and 'source=5' in r.stderr and 'DEV_WATCH_WINDOW_BEGIN' in r.stderr
                if mode=='trace-dma-copy':assert 'source=3' in r.stderr and 'after=11223344 complete=1' in r.stderr
            if mode=='trace-io':assert 'complete=0 device=0 kind=4' in r.stderr
            if mode=='trace-tcm-stale':assert 'complete=1 device=0 kind=1' in r.stderr and 'complete=1 device=0 kind=3' in r.stderr
            if mode=='trace-spi-native-touch':assert int(header[1])==128
        if mode=='post-halt':assert 'instructions=4' in r.stderr
        if mode=='halt-ime-off-arm9':assert 'instructions=3' in r.stderr
        if mode=='io':assert 'bus address=04000ffc width=4 write=1 value=00000001' in r.stderr
        if mode in ('user-mrc','user-mcr'):assert 'mode=ARM instructions=2' in r.stderr
        if mode=='tcm-stale':assert 'pc=020100a8 mode=ARM instructions=6' in r.stderr
        assert not output.exists()
        print('STOP_PASS',mode)
    else:
        assert r.returncode==0,(r.returncode,r.stdout,r.stderr)
        print(r.stdout.strip())
        if mode=='video-2d' or (mode=='video-3d' and software_3d):
            for screen,name in enumerate(['top.bmp','bottom.bmp']):
                raw=(output/name).read_bytes();assert len(raw)==196730
                expected=bytearray()
                for y in range(191,-1,-1):
                    for x in range(256):expected.extend([251,0,0,255] if screen else [0,251,0,255] if (x+y)&1 else [0,0,251,255])
                assert raw[122:]==expected,(mode,name)
            continue
        if mode in ('vcount','palette','oam'):
            assert not output.exists()
            continue
        if mode=='duplicate' or mode.startswith(('save-native','geometry-native','card-native-','boot-header-','halt-','wifi-native','wifi-wait-native','rtc-native','input-native','raster-','sound-native','sound-pcm-native','crc16-','math-','spi-native')) or mode=='exmem' or mode=='irq-masked' or mode.startswith(('irq-native',)) or mode.startswith(('dma-','timer-','cpuset-','post-','slot-','logo-')):
            assert not output.exists()
            continue
        if mode=='wait-peer':
            assert 'native_instructions=31' in r.stdout and not output.exists()
            continue
        if mode in ('wait-by-loop','wait-zero','wait-arm9','wait-zero9'):
            assert 'native_instructions=2' in r.stdout and 'thumb=2' in r.stdout and not output.exists()
            continue
        if mode=='wram-thumb-copy':
            assert 'native_instructions=10' in r.stdout and 'thumb=7' in r.stdout and not output.exists()
            continue
        if mode=='wram-copy':
            assert 'native_instructions=6' in r.stdout and not output.exists()
            continue
        if mode in ('palette-native','oam-native','main-mirror'):
            assert 'native_instructions=47' in r.stdout and not output.exists()
            continue
        if mode=='tcm-copy':
            assert 'native_instructions=9' in r.stdout and not output.exists()
            continue
        if mode.startswith(('multiply-','clz-')) or mode in ('status','cp15','banked','wram-0','wram-1','wram-2','wram-3'):
            assert 'native_instructions=1' in r.stdout and not output.exists()
            continue
        if mode in ('second','image-data','overlap','code-write'):
            assert 'native_instructions=8' in r.stdout and 'cpu0=4 cpu1=4' in r.stdout
            assert not output.exists()
            continue
        for screen,name in enumerate(['top.bmp','bottom.bmp']):
            raw=(output/name).read_bytes();assert raw[:2]==b'BM' and len(raw)==196730
            assert struct.unpack_from('<ii',raw,18)==(256,192)
            # Full literal pixel oracle, bottom-up BGRA.
            expected=bytearray([255,255,255,255] if screen else [0,0,0,255])*49152
            if not screen:expected[191*1024:191*1024+4]=bytes([0,0,251,255])
            assert raw[122:]==expected
            print(name,hashlib.sha256(raw).hexdigest())
frame=root/'first-visible-frame';env=dict(os.environ,IVALICE_DEV_FRAME_DIR=str(frame))
r=subprocess.run([exe,str(root/'clocked-authored-frame'),'video-2d'],capture_output=True,text=True,timeout=5,env=env)
assert r.returncode==0 and 'DEV_VISIBLE_FRAME_CAPTURED frame=1' in r.stderr,(r.stdout,r.stderr)
for name in ['top.bmp','bottom.bmp']:assert (frame/name).read_bytes()==(root/'clocked-authored-frame'/name).read_bytes()
blank=root/'blank-frame';env['IVALICE_DEV_FRAME_DIR']=str(blank)
r=subprocess.run([exe,str(root/'blank-vcount'),'vcount'],capture_output=True,text=True,timeout=5,env=env)
assert r.returncode==0 and not blank.exists(),(r.stdout,r.stderr)
capture=root/'copy-diagnostic';capture.mkdir()
r=subprocess.run([exe,str(capture),'copy-diagnostic'],capture_output=True,text=True,timeout=5)
assert r.returncode==86 and 'missing native code' in r.stderr,(r.stdout,r.stderr)
assert json.loads((capture/'native-copy.json').read_text())==dict(cpu=1,pc=0x037f8000,thumb=0,runtime_start=0x037f8000,source_start=0x02010300,size=64)
assert list(capture.iterdir())==[capture/'native-copy.json']
owned=root/'copy-owned-source';owned.mkdir()
r=subprocess.run([exe,str(owned),'copy-owned-source'],capture_output=True,text=True,timeout=5)
assert r.returncode==86 and 'missing native code' in r.stderr,(r.stdout,r.stderr)
assert json.loads((owned/'native-copy.json').read_text())==dict(cpu=1,pc=0x037f8000,thumb=0,runtime_start=0x037f8000,source_start=0x02010300,size=64)
assert list(owned.iterdir())==[owned/'native-copy.json']
ambiguous=root/'copy-ambiguous';ambiguous.mkdir()
r=subprocess.run([exe,str(ambiguous),'copy-ambiguous'],capture_output=True,text=True,timeout=5)
assert r.returncode==86 and 'native copy mapping unresolved' in r.stderr,(r.stdout,r.stderr)
assert not list(ambiguous.iterdir())
print('COPY_ADDRESS_DIAGNOSTIC_PASS')
print('DEV_BOOT_SUITE_PASS capture='+str(root/'normal'))

# A frame-zero press must be visible to the very first generated guest load.
recording=root/'first-step-input.txt';recording.write_text('0 1\n1 0\n')
replay_env=os.environ.copy();replay_env.pop('IVALICE_DEV_WINDOW',None)
replay_env['IVALICE_DEV_INPUT_REPLAY']=str(recording.resolve())
r=subprocess.run([exe,str(root/'input-replay-first'),'input-replay-first'],capture_output=True,text=True,timeout=5,env=replay_env)
assert r.returncode==0,(r.stdout,r.stderr)
assert 'DEV_WINDOW_INPUT frame=0 buttons=001' in r.stderr,r.stderr
print('first generated guest load observes frame-zero replay PASS')

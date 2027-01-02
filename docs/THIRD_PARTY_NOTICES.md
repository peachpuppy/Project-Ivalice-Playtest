# Third-party notices

## Quick reference: what ships where

Checked against the contents of the Windows playtest ZIP. "Repo" is this source repository;
"ZIP" is the playtest download (`Project Ivalice Playtest/...`). The detailed notes further down
are the development record and stay unchanged.

| Component | Licence | Where it ships | Notices | Source |
|---|---|---|---|---|
| Project Ivalice original code | GPL-3.0-or-later | Repo; ZIP `game/` | [LICENSE](../LICENSE) | this repository |
| ndsrecomp translator program (`nds_recompile.exe`) | PolyForm Noncommercial 1.0.0 (its own code); MIT parts: `recompiler/armv4t`, `recompiler/support`, arm-recomp-core (Matthew Stanley), toml++ (Mark Gillard) | ZIP `tools/ndsrecomp/recompiler/build-ivalice/` (prebuilt, unmodified source) | ZIP `tools/ndsrecomp/LICENSE`, `LICENSE-MIT`, `external/arm-recomp-core/LICENSE`, `recompiler/third_party/LICENSE-tomlplusplus.txt`, `BUILD-PROVENANCE.txt` | [ndsrecomp at 54967a4](https://github.com/RetroPortingToolKit/ndsrecomp/tree/54967a4e26bcd6ad46445d51bab3214decc3fd59) |
| ndsrecomp source files compiled into the game on the player's PC: `runner/src` (sound, 2D, VRAM, cartridge backup, generated configuration data) and `recompiler/armv4t` | MIT (Matthew Stanley) | ZIP `tools/ndsrecomp/runner/src/`, `tools/ndsrecomp/recompiler/armv4t/` (source only) | ZIP `tools/ndsrecomp/LICENSE-MIT` | ndsrecomp at 54967a4 |
| melonDS software 3D renderer sources (via ndsrecomp's vendored copy) | GPL-3.0-or-later (melonDS team; ndsrecomp changes by Matthew Stanley) | ZIP `tools/ndsrecomp/runner/vendor/melonds/` (source only) | ZIP `tools/ndsrecomp/LICENSE-GPL`; repo [docs/licenses/GPL-3.0-ndsrecomp.txt](licenses/GPL-3.0-ndsrecomp.txt); per-file headers | ndsrecomp at 54967a4 (`runner/vendor/melonds`), based on melonDS 1.0rc e3fa6f4 |
| arm-recomp-core shared headers used by the game build | MIT (Matthew Stanley) | ZIP `tools/ndsrecomp/external/arm-recomp-core/common/` (source only) | ZIP `tools/ndsrecomp/external/arm-recomp-core/LICENSE` | ndsrecomp at 54967a4 (submodule) |
| llvm-mingw 20261117 compiler (x86_64 parts; clang, lld, LLVM tools, MinGW-w64 headers and runtime) | Apache-2.0 WITH LLVM-exception; MinGW-w64 runtime and winpthreads terms | ZIP `tools/llvm-mingw.zip` (unmodified binaries, including parts Setup does not use: the LLDB debugger and lldb-mi, the LLVM OpenMP runtime `libomp.dll` (Apache-2.0 WITH LLVM-exception), the Python runtime for LLDB `libpython3.14.dll` (PSF License) and `libffi-8.dll` (MIT); the Playtest 1 ZIP also contains the unused GNU make and gendef, GPL-3.0, and widl, ZPL/LGPL, unmodified from that llvm-mingw release, whose build scripts name their upstream source; they are removed from v0.2.0 on) | ZIP `tools/llvm-mingw-licenses/` | [llvm-mingw](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261117) |
| Python 3.14.10 embeddable package (Windows x64) | PSF License 2.0; bundled libraries keep their own licences: OpenSSL 3 (`libcrypto-3.dll`, `libssl-3.dll`; Apache-2.0), bzip2, libffi (MIT), Zstandard (BSD), Expat (MIT), mpdecimal (BSD-2-Clause), SQLite (public domain), LibTomMath (public domain/Unlicense), HACL* (MIT), XZ Utils liblzma (0BSD), zlib-ng (zlib licence), Microsoft Visual C++ runtime (redistributable terms) | ZIP `tools/python/` (unmodified except its `._pth` search path) | ZIP `tools/python/LICENSE.txt` (PSF, OpenSSL/Apache-2.0, bzip2, libffi, Zstandard, Microsoft runtime terms); the others: ZIP `THIRD-PARTY-NOTICES.txt` | [python.org](https://www.python.org/downloads/release/python-31410/) |
| Hardware references: GBATEK by Martin Korth; Arm's ARM946E-S Technical Reference Manual and the ARM Architecture Reference Manual; endrift's hardware test suite; chip datasheets (for example ST M95512). melonDS and DeSmuME were used as behaviour references only (apart from the GPL melonDS 3D renderer sources listed above) | references only; no code or data copied | — | — | — |

The Linux archive (`project-ivalice-linux/`) has the same `game/` and the same ndsrecomp files under `tools/ndsrecomp/`,
with the program `nds_recompile` built for Linux. That program also contains the GNU C++ library and libgcc
(GPL-3.0-or-later with the GCC Runtime Library Exception, which allows this). The archive has no compiler and no Python:
Setup uses the computer's own, or asks before it downloads a public Ubuntu image. SDL2 comes from the system too. Its
`THIRD-PARTY-NOTICES.txt` and `tools/ndsrecomp/BUILD-PROVENANCE.txt` have the details.

No game code, graphics, sound, text, BIOS or firmware is included anywhere. The game is
translated and compiled on the player's own PC from the player's own copy.

## Project Ivalice's own code - GPL-3.0-or-later

Project Ivalice's original code is Copyright (C) 2026 Project Ivalice contributors and is licensed under the
GNU General Public License, version 3 or (at your option) any later version. The full text
is in [LICENSE](../LICENSE). Third-party components below keep their own licences and
credits; nothing here relabels them.

The status-emission layout reference used by the status-route/status-return
validators comes from the installed `arm-recomp-core` emitter
(`profiles/armv5te_nds/arm_codegen.cpp`), copyright 2026 Matthew Stanley. Its core
license is MIT. This notice covers that reference; the upstream implementation
remains external. It does not describe the entire ndsrecomp tool as MIT-licensed:
the installed tool's top-level LICENSE is PolyForm Noncommercial 1.0.0.

## arm-recomp-core — MIT License

Copyright (c) 2026 Matthew Stanley

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.


## Selectively linked native sound component - ndsrecomp runner (MIT)

The optional DevBoot build stages the pinned external runner/src/spu.cpp under the build directory, applies the Project Ivalice capture-input and channel-pair adjustments, and compiles that copy with the upstream spu.h, state.h, savestate.h and emu_profile.h declarations. It does not copy those files into this repository or link the upstream CPU, bus, scheduler, interpreter, BIOS, frontend or vendored melonDS trees. The pinned top-level LICENSE explicitly licenses project-owned runner/src code under LICENSE-MIT (copyright 2026 Matthew Stanley), excluding the specifically listed GPL components; spu.cpp is outside those excluded paths. The MIT permission and warranty terms above apply. Keep upstream LICENSE-MIT with any redistributed linked binary.

Source: RetroPortingToolKit/ndsrecomp commit 54967a4e26bcd6ad46445d51bab3214decc3fd59. The original Project Ivalice dev_audio adapter connects only sound registers, 33 MHz hardware time and CPU7 device memory transfers. It supplies authored partial-write/mask/power state and bounded output queues, not a traditional DS emulator runtime.


The same pinned MIT project-owned runner exception also covers the selectively compiled runner/src/gpu2d.cpp and vram.cpp already used by DevBoot. Normal 2D/VRAM routing now exposes their register, mapping and scanline-render interfaces through original Project Ivalice glue. No upstream 3D renderer, frontend, interpreter or GPL component is linked by this change. Retain the upstream MIT notice with redistributed linked binaries.


## Selected generated wireless configuration data (MIT runner source)

DevBoot additionally compiles pinned runner/src/generated_firmware.cpp in place under the same project-owned runner MIT exception and includes generated_firmware.h. Its comments attribute the common calibration/default layouts to the public melonDS/GBATEK reference; no vendor source is copied here or linked. The original dev_flash adapter keeps only calibration/header range 0x2A..0x1FF with the project-authored virtual MAC; generated user/AP data and all executable/boot ranges are discarded and remain inaccessible. This is synthetic nonbootable configuration data, not a firmware dump or firmware execution. Preserve upstream LICENSE-MIT with redistributed linked binaries.


## 2026-11-11 optional local software 3D device - GPL-3.0-or-later

Owner explicitly authorized this optional LOCAL-DEVELOPMENT backend after the architecture review. Compile existing pinned external sources in place; no third-party source copied into runtime, no download, whole runner, CPU interpreter, frontend, BIOS/firmware input or publication/distribution. This does not relabel the dependency MIT or change the entire project's license. Distribution compatibility was resolved on 2026-11-28: Project Ivalice's original code is GPL-3.0-or-later (see the top of this file), so builds combining it with these GPL-3.0-or-later sources are distributable under GPL-3.0-or-later with complete corresponding source; no private linked game binary or generated game code is conveyed.

Pin: ndsrecomp 54967a4e26bcd6ad46445d51bab3214decc3fd59. Compile only runner/vendor/melonds/GPU3D.cpp, GPU3D_Soft.cpp, Savestate.cpp plus Ivalice adapter. Vendor core is based on melonDS 1.0rc e3fa6f4224e0d706df3ee262ae41cfb0deadc593, copyright 2016-2024 melonDS team, GPL-3.0-or-later. Narrow NDS.h/GPU.h/Platform.h interfaces are likewise GPL-3.0-or-later, shim adaptation 2026 ndsrecomp. Matthew Stanley's 2026 modifications remain attributed; pinned THIRD_PARTY_ATTRIBUTION.md lists GPU3D core/software changes via patches 0009 (adaptive width/attributes/thread restart), 0016 (optional guest-wide viewport), 0020 (decoded FIFO ingress), 0021 (projection cache extraction), and GPL3+ cache/interface headers. Initial Ivalice selection uses native 256x192, ordinary packed parser, no projection/command cache, accelerated renderer or wide projection. All upstream sources remain untouched. The root PolyForm license expressly excludes these GPL components; MIT subset notices above do not cover them.

Exact GPL license retained at docs/licenses/GPL-3.0-ndsrecomp.txt. Upstream source headers and THIRD_PARTY_ATTRIBUTION.md retain the complete per-file notices/change history. Original Ivalice interface adapter is marked GPL-3.0-or-later in its own source; existing separate runtime source notices are unchanged. Build includes support headers under the same external vendor tree (GPU3D*.h, FIFO.h, NonStupidBitfield.h, Savestate.h, types.h, NDS.h/GPU.h/Platform.h and transitive shim declarations); no WiFi/CPU/network implementation is linked. Savestate.cpp satisfies device linkage, not a game save-state feature.

2026-11-27 (owner approval, docs/DECISIONS.md): tools/prepare_dev_soft3d_source.py stages reviewed opt-in edits to the pinned runner/vendor/melonds/GPU3D_Soft.cpp into the build tree only (dev-soft3d-source/), checked by pinned-source and result SHA-256; CMake compiles that staged copy instead of the pinned file. The pinned checkout is unchanged and no melonDS file is copied into this repository; only the GPL-3.0-or-later edit fragments live in tools/soft3d_renderer_edits.py, which the prepare script uses (SPDX header, melonDS attribution: copyright 2016-2024 melonDS team; ndsrecomp modifications copyright 2026 Matthew Stanley). The staged file keeps melonDS's own copyright and licence header.

2026-12-21: the same tool stages runner/vendor/melonds/GPU3D.cpp the same way (five edits, for exact widescreen columns). Its clipping and projection helper, runtime/dev_wide_clip.hpp, restates melonDS code for a wider view and is GPL-3.0-or-later with the same attribution (copyright 2016-2024 melonDS team; ndsrecomp modifications copyright 2026 Matthew Stanley).


## 2026-11-11 standalone cartridge backup component - MIT

Compile pinned runner/src/cart_backup.cpp in place with its cart_backup.h and cartridge_config.h interfaces, ndsrecomp 54967a4e26bcd6ad46445d51bab3214decc3fd59, copyright 2026 Matthew Stanley, covered by the runner's own-source MIT exception and retained LICENSE-MIT notice above. No upstream file is changed or copied. It is a standalone component (only its own header/vector/config dependencies), not the full runner. Its comments reference melonDS protocol behavior; no GPL database or backup implementation source is copied into Project Ivalice. Existing standalone cart_backup_test.cpp is compiled in place as an authored upstream regression, particularly WREN lifetime across status polls. New original adapter supplies timed AUXSPI, declared 64 KiB regular EEPROM,128-byte page wrap/protection/coarse program busy and fresh private file persistence.

Factual configuration reference only: official melonDS ROMList.cpp's A6FE entry uses SaveMemType 3; official NDSCart/CartRetail.cpp maps type 3 to 65536-byte regular EEPROM. No database code is imported. Hardware facts from ST M95512 datasheet: https://www.st.com/resource/en/datasheet/m95512-r.pdf . Virtual chip starts erased, /WP held high, coarse 1 ms program delay within documented 5 ms ceiling; no hardware save dump or existing user save imported.


2026-11-11 sound-volume API research: libnds bios.h and GBATEK supply public API ranges and hardware gain/divider facts. DeSmuME GPL2+ HLE was inspected as a behavior reference only; no GPL source/table was copied or linked. New dev_bios_sound.c is original mathematical compatibility code, explicitly not claimed firmware-table-bit-exact. No BIOS/firmware image or table imported.


2026-11-11 local window: dev_window_win32.cpp is original project code using installed Windows SDK interfaces; no third-party window/input source copied. Only system user32/gdi32 are linked on Windows. Other platforms compile a portable no-window stub; no SDL or additional dependency was downloaded or installed. The existing optional graphics-device licensing scope is unchanged.


2026-11-15 paired-call inventory: original Python validators and authored C snippets recognize the ordinary emitted instruction layout of `arm-recomp-core/profiles/armv5te_nds/arm_codegen.cpp` and ARMv5 Thumb pair arithmetic from `common/thumb_decode.cpp`, copyright 2026 Matthew Stanley, MIT notice above. Upstream implementation remains external. The installed ndsrecomp finder was inspected only as a behavior/format reference at commit 54967a4e26bcd6ad46445d51bab3214decc3fd59; no finder implementation was copied or compiled. Its top-level PolyForm license is not relabeled MIT.


2026-11-16 resident switch candidate discovery: original Python code and authored snippets recognize selected `arm-recomp-core` ordinary ARM emission fragments (`profiles/armv5te_nds/arm_codegen.cpp`) and decoded ARM format semantics (`common/arm_decode.cpp`, `common/arm_ir.cpp`), copyright 2026 Matthew Stanley, MIT notice above. No upstream implementation is copied or linked. Pinned ndsrecomp finder was inspected as a behavior reference at54967a4e26bcd6ad46445d51bab3214decc3fd59, including the bounded register-offset table and guard logic; its top-level PolyForm license is not relabeled MIT.

2026-11-16 observed-overlay inline switches: original Python recognition and
authored fixtures use the ordinary ARM emission format of the same pinned
`arm-recomp-core/profiles/armv5te_nds/arm_codegen.cpp`, copyright 2026 Matthew
Stanley, under the MIT notice above. No upstream implementation is copied or
linked by these preparation tools. The external finder remains separately
licensed and unchanged.

The multi-identity inline-switch inventory and batch preparer extend that same
original format recognition. They reuse the project's bounded collector and
pinned external finder; no upstream implementation or game source is copied
into public source or authored fixtures.

The R2 callback-row parser likewise recognizes that ordinary MIT emitter format
with original Python code and invented instruction fixtures. Original-game
callee inspection and its decoded instruction records remain private; no game
source or third-party allocator implementation is copied into the repository.

2026-11-16 CMP/MOV-zero/ADDLS recognition likewise uses original Python and
fictional authored instruction fixtures for the pinned MIT arm-recomp-core
ordinary emitter format identified above. No upstream implementation or original
game source is copied. Two fixture tests invoke the separately licensed pinned
external translator; its license is unchanged.

2026-11-16 broad CMP/MOV-zero inventory and optional batch mode are original
project Python extending the emitter-format recognition above. Their tests use
fictional authored overlays; no game or upstream implementation is imported.
The pinned external translator and existing software-3D licensing scope remain
unchanged.

2026-12-23: the same tool also stages runner/vendor/melonds/GPU3D_Soft.h (dev-soft3d-header/) with one edit (the widest picture the renderer can draw, 448 to 684 columns), and GPU3D.cpp got three edits for the same number. Same licence and attribution as above; the pinned checkout stays unchanged.

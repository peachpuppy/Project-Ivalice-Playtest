// Project-owned authored-data demonstration. No file inputs, interpreter or codegen.
// Links public upstream decoder/finder implementations in place; see docs/UPSTREAM_DECODER_REUSE.md.
#include "arm_decode.h"
#include "thumb_decode.h"
#include "function_finder.h"
#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <vector>

using namespace armv4t;
using namespace ndsrecomp;
constexpr uint32_t base = 0x02010000u;
static unsigned checks = 0;
static void require(bool ok, const char* message) {
    ++checks;
    if (!ok) throw std::runtime_error(message);
}
static std::vector<uint8_t> arm_image(std::initializer_list<uint32_t> words) {
    std::vector<uint8_t> bytes;
    for (auto w : words) for (unsigned i = 0; i < 4; ++i) bytes.push_back(uint8_t(w >> (8*i)));
    return bytes;
}
static bool has(const FunctionFinder& f, uint32_t addr, CpuMode mode) {
    for (const auto& fn : f.functions()) if (fn.addr == addr && fn.mode == mode) return true;
    return false;
}
static void report(const char* name, const FunctionFinder& f) {
    const auto& s = f.stats();
    std::printf("%s regions=%zu arm=%zu thumb=%zu seeds=%zu walk_only=%zu undefined=%zu indirect_unknown=%zu collisions=%zu\n",
        name, s.functions_total, s.functions_arm, s.functions_thumb, s.manual_seeds_total,
        s.discovered_by_walk_only, s.undefined_instr_count, s.indirect_unknown_count, f.collisions().size());
}

int main(int argc, char**) {
    if (argc != 1) return 2; // This demo cannot take a ROM, binary or private report.
    try {
        auto half = ArmDecoder::decode(0xE1D100B0u, base); // authored LDRH r0,[r1]
        require(half.op == IrOp::LDRH && !half.is_undefined && half.mem.rn == 1 && half.rd == 0, "ARM halfword decode");
        auto psr = ArmDecoder::decode(0xE10F0000u, base);
        require(psr.op == IrOp::MRS && !psr.is_undefined, "ARM MRS decode");
        auto mul = ArmDecoder::decode(0xE0000291u, base);
        require(mul.op == IrOp::MUL && !mul.is_undefined, "ARM MUL decode");
        auto conditional = ArmDecoder::decode(0x112FFF1Eu, base);
        require(conditional.is_return && conditional.is_indirect && conditional.cond == Cond::NE, "conditional return flags");
        auto thumb = ThumbDecoder::decode(0x4770u, base);
        require(thumb.thumb && thumb.is_return && !thumb.is_undefined, "Thumb return decode");
        require(ThumbDecoder::decode(0xF000u, base).op == IrOp::BL_prefix, "Thumb BL prefix");
        require(ThumbDecoder::decode(0xF802u, base+2).op == IrOp::BL_suffix, "Thumb BL suffix");
        std::puts("DECODE authored ARM LDRH/MRS/MUL and conditional return; Thumb return and BL halves: PASS");

        // Authored caller: save LR, call local callee, restore PC. No execution.
        auto bytes = arm_image({0xE92D4000u,0xEB000001u,0xE8BD8000u,0xE1A00000u,0xE12FFF1Eu});
        FunctionFinder normal(bytes.data(), bytes.size(), base);
        normal.add_seed({base,CpuMode::Arm,"authored_caller",0,0});
        normal.run(32);
        require(has(normal,base,CpuMode::Arm), "caller seed retained");
        require(has(normal,base+16,CpuMode::Arm), "local callee discovered");
        require(has(normal,base+8,CpuMode::Arm), "return continuation becomes region");
        require(normal.collisions().empty(), "normal discovery collisions");
        report("ARM_NORMAL", normal);

        FunctionFinder authoritative(bytes.data(), bytes.size(), base);
        authoritative.set_authoritative_seeds(true);
        authoritative.add_seed({base,CpuMode::Arm,"bounded_seed",0,12});
        authoritative.run(32);
        require(authoritative.functions().size()==1, "authoritative seed set");
        require(!has(authoritative,base+16,CpuMode::Arm), "authoritative suppresses callee seed");
        require(authoritative.functions()[0].end_addr <= base+12, "explicit size is upper bound");
        report("ARM_AUTHORITATIVE", authoritative);

        // Deliberately seed a valid interior instruction. Finder accepts caller
        // assertions; acceptance must not be interpreted as ownership evidence.
        FunctionFinder interior(bytes.data(), bytes.size(), base);
        interior.set_authoritative_seeds(true);
        interior.add_seed({base+8,CpuMode::Arm,"asserted_interior",0,4});
        interior.run(32);
        require(has(interior,base+8,CpuMode::Arm), "interior seed is accepted");
        report("ASSERTED_INTERIOR", interior);

        FunctionFinder collision(bytes.data(), bytes.size(), base);
        collision.add_data_range(base,base+4,"authored data exclusion");
        collision.add_seed({base,CpuMode::Arm,"conflicting_seed",0,0});
        collision.run(32);
        require(!collision.collisions().empty(), "data collision diagnostic");
        report("DATA_COLLISION", collision);

        const uint8_t thumb_bytes[] = {0x00,0xF0,0x02,0xF8,0x70,0x47,0x00,0x20,0x70,0x47};
        FunctionFinder thumb_finder(thumb_bytes,sizeof thumb_bytes,base);
        thumb_finder.add_seed({base,CpuMode::Thumb,"authored_thumb",0,0});
        thumb_finder.run(32);
        require(has(thumb_finder,base+8,CpuMode::Thumb), "Thumb BL pair target discovered");
        require(has(thumb_finder,base+4,CpuMode::Thumb), "Thumb continuation discovered");
        report("THUMB_PAIR", thumb_finder);

        auto indirect_bytes = arm_image({0xE12FFF13u}); // BX r3, input value unknown
        FunctionFinder indirect(indirect_bytes.data(),indirect_bytes.size(),base);
        indirect.add_seed({base,CpuMode::Arm,"unknown_target",0,0});
        indirect.run(32);
        require(indirect.stats().indirect_unknown_count != 0, "unknown indirect is unresolved");
        report("UNKNOWN_INDIRECT", indirect);
        std::printf("DEMO_PASS checks=%u game_inputs=0 interpreter_linked=0 codegen_linked=0\n",checks);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr,"DEMO_FAIL: %s\n",e.what());
        return 1;
    }
}

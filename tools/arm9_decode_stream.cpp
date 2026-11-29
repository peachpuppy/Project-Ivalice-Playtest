// Project-owned adapter to the external MIT decoder. Binary stdin, TSV stdout.
// Caller owns path/scope policy and must redirect game-derived output privately.
#include "arm_decode.h"
#include "thumb_decode.h"
#include "arm_ir.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif
#include <cstring>
int main(int argc, char** argv) {
    if (argc != 3 || (std::strcmp(argv[1],"arm") && std::strcmp(argv[1],"thumb"))) return 2;
    const bool thumb = !std::strcmp(argv[1],"thumb");
    char* end = nullptr;
    unsigned long long base = std::strtoull(argv[2], &end, 0);
    unsigned width = thumb ? 2u : 4u;
    if (!end || end == argv[2] || *end || base > 0xffffffffull || base%width) return 2;
#ifdef _WIN32
    if (_setmode(_fileno(stdin), _O_BINARY) == -1) return 1;
#endif
    std::vector<unsigned char> data;
    int c;
    while ((c=std::getchar()) != EOF) {
        data.push_back(static_cast<unsigned char>(c));
        if (data.size()>2u*1024u*1024u) return 2;
    }
    if (data.empty() || data.size()%width || base+data.size()>0x100000000ull) return 2;
    std::puts("pc\traw\top\tcond\trd\trn\trm\tflags\timmediate\timm\tsrm\tstype\tsreg\tsamount\tmrn\tpre\tadd\twb\tbyte\tmreg\tmoffset\tbrn\tregs\tbl_load\tbl_wb\tbl_pre\tbl_add\ttarget\tcall\tret\tindirect\tpcwrite\tundefined\tpair_target\tpair_bytes\tcontinuation_half");
    for (size_t off=0;off<data.size();off+=width) {
        uint32_t word=0;
        for(unsigned i=0;i<width;++i) word|=uint32_t(data[off+i])<<(8*i);
        auto ins=thumb?armv4t::ThumbDecoder::decode(uint16_t(word),uint32_t(base+off)):
                        armv4t::ArmDecoder::decode(word,uint32_t(base+off));
        uint32_t pair_target=0,pair_bytes=width,continuation=0;
        if(thumb && ins.op==armv4t::IrOp::BL_prefix) {
            if(off+4>data.size())return 2;
            auto lower=armv4t::ThumbDecoder::decode(uint16_t(data[off+2]|(uint16_t(data[off+3])<<8)),uint32_t(base+off+2));
            if(lower.op!=armv4t::IrOp::BL_suffix)return 2;
            pair_target=ins.branch_target+lower.swi_imm;
            if(lower.branch_exchange)pair_target&=~3u;
            pair_bytes=4;
        } else if(thumb && ins.op==armv4t::IrOp::BL_suffix) {
            if(off<2)return 2;
            auto upper=armv4t::ThumbDecoder::decode(uint16_t(data[off-2]|(uint16_t(data[off-1])<<8)),uint32_t(base+off-2));
            if(upper.op!=armv4t::IrOp::BL_prefix)return 2;
            continuation=1;pair_bytes=0;
        }
        std::printf("%u\t%u\t%s\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\n",
            ins.pc,ins.raw,armv4t::ir_op_name(ins.op),unsigned(ins.cond),ins.rd,ins.rn,ins.rm,ins.set_flags,
            ins.op2.kind==armv4t::Op2::Kind::Imm,ins.op2.imm_value,ins.op2.shifted.rm,unsigned(ins.op2.shifted.type),ins.op2.shifted.by_register,ins.op2.shifted.imm_or_rs,
            ins.mem.rn,ins.mem.pre_indexed,ins.mem.add,ins.mem.writeback,ins.mem.byte_access,ins.mem.by_register,ins.mem.imm_offset,
            ins.block.rn,ins.block.reg_list,ins.block.load,ins.block.writeback,ins.block.pre_indexed,ins.block.add,
            ins.branch_target,ins.is_call,ins.is_return,ins.is_indirect,ins.is_pc_writing,ins.is_undefined,pair_target,pair_bytes,continuation);
    }
    return std::ferror(stdout)?1:0;
}

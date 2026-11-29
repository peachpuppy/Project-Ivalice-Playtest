/* Project-owned ABI adapter. Instruction semantics exist only in generated C.
 * External MIT ABI declarations only; no runner/interpreter implementation. */
#include "runtime_arm.h"
#include "ivalice_native_arm_bridge.h"
#include <stdlib.h>
#include <string.h>
#include "abi_globals.inc"
NdsCpu g_nds_active;
static IvnArmBridge* bridge;
static void fail(const char* why) {if(bridge && bridge->reject)bridge->reject(why);abort();}
static void need(IvnResult z) {if(z!=IVN_OK)fail(ivn_result_name(z));}
static IvaliceNativeCpuContext* cpu(void) {return &bridge->world->cpu[bridge->active];}
static const IvnArmSite* find(unsigned c,uint32_t pc) {
    const IvnArmBank* b=&bridge->bank[c];
    const IvnArmSite* found=NULL;
    for(size_t i=0;i<b->site_count;++i)if(b->sites[i].pc==pc) {if(found)return NULL;found=&b->sites[i];}
    return found;
}
static void seal(unsigned c,uint32_t pc) {
    const IvnArmSite* s=find(c,pc);if(!s)fail("unadmitted ARM target");
    need(ivn_admit_instruction(bridge->world,c,pc,s->thumb?2:4,s->word));
}
static int hash64(const char* s) {
    if(!s || strlen(s)!=64)return 0;
    for(unsigned i=0;i<64;++i)if(!((s[i]>='0' && s[i]<='9') || (s[i]>='a' && s[i]<='f')))return 0;
    return 1;
}
static IvnResult port_binding(const IvnArmBridge* b,unsigned c) {
    if(c!=1 || !b->world->port_delay.version || b->port_pc_convention!=1 ||
       !b->compiled_bank_sha256[c] || !b->compiled_site_sha256[c] ||
       !hash64(b->port_bank_sha256) || !hash64(b->port_site_sha256))return IVN_UNSUPPORTED;
    const char *bank=b->compiled_bank_sha256[c](),*site=b->compiled_site_sha256[c]();
    if(!hash64(bank) || !hash64(site) || strcmp(bank,b->port_bank_sha256) || strcmp(site,b->port_site_sha256))return IVN_UNSUPPORTED;
    return IVN_OK;
}
static void edge(uint32_t to) {
    const IvnArmBank* b=&bridge->bank[bridge->active];
    for(size_t i=0;i<b->edge_count;++i)if(b->edges[i].from==bridge->site->pc && b->edges[i].to==to)return;
    fail("unadmitted ARM edge");
}
static unsigned block_reg(unsigned index) {
    for(unsigned r=0;r<16;++r)if(bridge->site->register_list&(1u<<r)) {if(!index)return r;--index;}
    fail("block memory count");return 0;
}
static int io(uint32_t a) {return a==0x04000180 || a==0x04000184 || a==IVALICE_EXMEM_ADDRESS || a==IVALICE_EXMEM_ADDRESS+1 || a==0x04000208 || a==0x04000210 || a==0x04000214;}
static uint32_t read_bus(uint32_t a,unsigned n) {
    uint32_t value=0;IvnResult z;
    if(bridge->site->kind==IVNA_EXCHANGE) {
        if(bridge->memory_index || a!=bridge->exchange_address || n!=bridge->exchange_width)fail("native exchange read order/address");
        need(ivn_read_memory(bridge->world,bridge->active,a,n,0,&value));
        ++bridge->memory_index;bridge->exchange_old=value;return value;
    }
    if(io(a)) {need(ivn_io_access(bridge->world,bridge->active,a,n,0,&value));return value;}
    z=ivn_read_memory(bridge->world,bridge->active,a,n,0,&value);
    if(z==IVN_UNKNOWN_VALUE && (bridge->site->kind==IVNA_LOAD_BLOCK || bridge->site->kind==IVNA_RETURN) &&
       ((bridge->site->word>>16)&15)==13 && n==4) {
        unsigned r=block_reg(bridge->memory_index);
        need(ivn_stack_restore_unknown(bridge->world,bridge->active,a,r));
        bridge->opaque_restored|=1u<<r;value=0;
    } else need(z);
    ++bridge->memory_index;return value;
}
static void write_bus(uint32_t a,unsigned n,uint32_t value) {
    if(bridge->site->kind==IVNA_EXCHANGE) {
        uint32_t expected=bridge->exchange_width==1?bridge->exchange_new&255u:bridge->exchange_new;
        if(bridge->memory_index!=1 || a!=bridge->exchange_address || n!=bridge->exchange_width || value!=expected)fail("native exchange write order/value");
        need(ivn_write_memory(bridge->world,bridge->active,a,n,value));++bridge->memory_index;return;
    }
    if(io(a)) {need(ivn_io_access(bridge->world,bridge->active,a,n,1,&value));return;}
    if(bridge->site->kind==IVNA_SAVE_BLOCK && !(cpu()->known&(1u<<block_reg(bridge->memory_index))))
        need(ivn_stack_save_unknown(bridge->world,bridge->active,a));
    else need(ivn_write_memory(bridge->world,bridge->active,a,n,value));
    ++bridge->memory_index;
}
uint32_t bus_read_u32_slow(uint32_t a) {return read_bus(a,4);}
uint16_t bus_read_u16_slow(uint32_t a) {return (uint16_t)read_bus(a,2);}
uint8_t bus_read_u8_slow(uint32_t a) {return (uint8_t)read_bus(a,1);}
void bus_write_u32_slow(uint32_t a,uint32_t v) {write_bus(a,4,v);}
void bus_write_u16_slow(uint32_t a,uint16_t v) {write_bus(a,2,v);}
void bus_write_u8_slow(uint32_t a,uint8_t v) {write_bus(a,1,v);}
void runtime_insn_slow(void) {
    if(++bridge->hooks!=1 || g_cpu.R[15]!=bridge->site->pc)fail("native instruction count/site");
    g_nds_unwinding=1; /* Current compiled instruction retires, then returns. */
}
IvnResult ivn_arm_step(IvnArmBridge* b,unsigned c) {
    if(!b || !b->world || c>1)return IVN_INVALID;
    bridge=b;b->active=c;IvaliceNativeCpuContext* p=cpu();const IvnArmBank* bank=&b->bank[c];
    IvnResult z=ivn_validate(b->world);if(z!=IVN_OK)return z;
    if(!b->world->prepared || p->blocked || p->halted)return IVN_INVALID;
    if(bank->cpu!=c || !bank->compiled_cpu || bank->compiled_cpu()!=c)return IVN_UNSUPPORTED;
    if((p->cpsr&31u)!=31u || !(p->known&0x8000u))return IVN_UNSUPPORTED;
    b->site=find(c,p->r[15]);if(!b->site || !b->site->fn)return IVN_UNSUPPORTED;
    const IvnArmSite* s=b->site;
    if(s->thumb!=((p->cpsr>>5)&1u))return IVN_UNSUPPORTED;
    if(s->thumb) {
        z=port_binding(b,c);if(z!=IVN_OK)return z;
        const IvnPortDelaySite* d=&b->world->port_delay;
        if(!((s->pc==d->pc && s->word==0xdf03 && s->kind==IVNA_SERVICE) ||
             (s->pc==d->pc+2 && s->word==0x4770 && s->kind==IVNA_RETURN)))return IVN_UNSUPPORTED;
    }
    if(s->kind==IVNA_SERVICE) {z=ivn_port_delay_check(b->world,c,3);if(z!=IVN_OK)return z;}
    if((p->flags_known&s->flags_required)!=s->flags_required)return IVN_UNKNOWN_VALUE;
    if((p->known&s->reads)!=s->reads)return IVN_UNKNOWN_VALUE;
    if(p->steps>=p->step_limit)return IVN_LIMIT;
    uint32_t old_pc=p->r[15],old_control=p->cpsr&255u,old_known=p->known;
    memset(&g_cpu,0,sizeof(g_cpu));memcpy(g_cpu.R,p->r,sizeof(g_cpu.R));g_cpu.cpsr=p->cpsr;
    g_nds_active=(NdsCpu)c;g_runtime_cycles=b->cycles[c];g_nds_fast_limit=UINT64_MAX;
    g_insn_count[0]=b->compiled_instructions[0];g_insn_count[1]=b->compiled_instructions[1];
    g_nds_unwinding=0;g_insn_hook_armed=1;g_runtime_deep_trace=0;
    g_arm9_code_pub_gen=g_cp15_timing_generation=1;g_arm9_code_class_shift=0;g_arm9_itcm_code_limit=0;
    b->hooks=b->memory_index=b->opaque_restored=b->call_hooks=0;
    int taken=s->thumb?1:arm_cond_passes_i(s->word>>28);
    int exchange=!s->thumb && (s->word&0x0fb00ff0u)==0x01000090u;
    uint32_t old_flags_known=p->flags_known;
    if(exchange || s->kind==IVNA_EXCHANGE) {
        const uint32_t predicates[16]={IVN_Z,IVN_Z,IVN_C,IVN_C,IVN_N,IVN_N,IVN_V,IVN_V,
            IVN_C|IVN_Z,IVN_C|IVN_Z,IVN_N|IVN_V,IVN_N|IVN_V,IVN_N|IVN_Z|IVN_V,IVN_N|IVN_Z|IVN_V,0,IVN_FLAGS};
        unsigned rn=(s->word>>16)&15,rd=(s->word>>12)&15,rm=s->word&15;
        if(!exchange || s->kind!=IVNA_EXCHANGE || s->word>>28==15 || rn>=13 || rd>=13 || rm>=13 || rn==rd || rn==rm ||
           s->reads!=((1u<<rn)|(1u<<rm)) || s->writes!=(1u<<rd) || s->flags_required!=predicates[s->word>>28] || s->register_list)return IVN_UNSUPPORTED;
        b->exchange_address=p->r[rn];b->exchange_width=s->word&(1u<<22)?1:4;b->exchange_new=p->r[rm];
        if(taken) {z=ivn_check_exchange(b->world,c,b->exchange_address,b->exchange_width);if(z!=IVN_OK)return z;}
    }
    seal(c,s->pc);
    if(s->kind==IVNA_SERVICE)seal(c,s->pc+2); /* Protect continuation through aliases while blocked. */
    s->fn();if(b->hooks!=1 || !g_nds_unwinding)fail("native retirement");
    if(exchange) {
        unsigned rd=(s->word>>12)&15;
        if(b->memory_index!=(taken?2u:0u) || g_cpu.cpsr!=p->cpsr || p->flags_known!=old_flags_known)fail("native exchange access count/flags");
        for(unsigned r=0;r<15;++r)if(g_cpu.R[r]!=(taken && r==rd?b->exchange_old:p->r[r]))fail("native exchange register effects");
    }
    if(g_insn_count[c]!=b->compiled_instructions[c]+1 ||
       g_insn_count[c^1u]!=b->compiled_instructions[c^1u])fail("native CPU instruction charge");
    ++b->compiled_instructions[c];
    uint32_t next=g_cpu.R[15];edge(next);
    uint32_t control=g_cpu.cpsr&255u;
    if((control^old_control)&32u) {
        need(port_binding(b,c));
        if(!(s->thumb && s->pc==b->world->port_delay.pc+2 && s->kind==IVNA_RETURN) &&
           !(!s->thumb && s->kind==IVNA_TAIL && next==b->world->port_delay.pc && (control&32u)))
            fail("unadmitted mixed-mode transfer");
    }
    if((control&31u)!=(old_control&31u) ||
       (((control^old_control)&~32u) && s->kind!=IVNA_MSR) ||
       ((control^old_control)&32u && s->kind!=IVNA_RETURN && s->kind!=IVNA_TAIL))fail("unsupported native mode change");
    if(s->kind==IVNA_SERVICE) {
        if(!p->blocked || !b->world->port_pending.active || next!=old_pc+2 || control!=old_control ||
           memcmp(p->r,g_cpu.R,15*sizeof(uint32_t)))fail("native service continuation");
        ++p->steps;b->cycles[c]=g_runtime_cycles;b->path_hash[c]=(b->path_hash[c]^old_pc)*16777619u;
        return IVN_OK; /* Context stays at request until logical completion. */
    }
    memcpy(p->r,g_cpu.R,sizeof(p->r));p->cpsr=g_cpu.cpsr;
    p->known=(old_known|(taken?s->writes:0))&~b->opaque_restored;
    p->r[15]=old_pc;
    p->cpsr=(p->cpsr&~32u)|(old_control&32u); /* Typed primitive owns exchange. */
    if(taken && s->kind==IVNA_CALL) {
        if(p->r[14]!=old_pc+4)fail("native link value");seal(c,next);seal(c,old_pc+4);
        need(ivn_call(b->world,c,next,old_pc+4));
    } else if(taken && s->kind==IVNA_RETURN) {
        uint32_t tag=next|((control>>5)&1u);seal(c,next);need(ivn_return_to(b->world,c,tag));
    } else if(taken && s->kind==IVNA_TAIL) {
        uint32_t tag=next|((control>>5)&1u);seal(c,next);need(ivn_tail(b->world,c,tag));
    }
    else p->r[15]=next;
    ++p->steps;b->cycles[c]=g_runtime_cycles;
    b->path_hash[c]=(b->path_hash[c]^old_pc)*16777619u;
    z=ivn_validate(b->world);if(z!=IVN_OK)fail(ivn_result_name(z));return IVN_OK;
}
static void flags(uint32_t mask,uint32_t value) {
    need(ivn_write_flags(bridge->world,bridge->active,mask,value));g_cpu.cpsr=cpu()->cpsr;
}
void arm_set_nz(uint32_t r) {flags(IVN_N|IVN_Z,(r&IVN_N)|(r==0?IVN_Z:0));}
void arm_set_nzc_logic(uint32_t r,uint32_t c) {
    uint32_t w=bridge->site->word,mask=IVN_N|IVN_Z;
    int changes=w&(1u<<25)?(w&0xf00u)!=0:
        (w&(1u<<4)?(g_cpu.R[(w>>8)&15]&255u)!=0:(w&0xff0u)!=0);
    if(changes)mask|=IVN_C;
    flags(mask,((r&IVN_N)|(r==0?IVN_Z:0)|((c&1)<<29))&mask);
}
void arm_set_nzcv_add(uint32_t a,uint32_t b,uint32_t r) {flags(IVN_FLAGS,(r&IVN_N)|(r==0?IVN_Z:0)|((uint64_t)a+b>UINT32_MAX?IVN_C:0)|((~(a^b)&(a^r)&IVN_N)?IVN_V:0));}
void arm_set_nzcv_adc(uint32_t a,uint32_t b,uint32_t c,uint32_t r) {flags(IVN_FLAGS,(r&IVN_N)|(r==0?IVN_Z:0)|((uint64_t)a+b+c>UINT32_MAX?IVN_C:0)|((~(a^b)&(a^r)&IVN_N)?IVN_V:0));}
void arm_set_nzcv_sub(uint32_t a,uint32_t b,uint32_t r) {flags(IVN_FLAGS,(r&IVN_N)|(r==0?IVN_Z:0)|(a>=b?IVN_C:0)|(((a^b)&(a^r)&IVN_N)?IVN_V:0));}
void arm_set_nzcv_sbc(uint32_t a,uint32_t b,uint32_t c,uint32_t r) {flags(IVN_FLAGS,(r&IVN_N)|(r==0?IVN_Z:0)|((uint64_t)a>=(uint64_t)b+1-c?IVN_C:0)|(((a^b)&(a^r)&IVN_N)?IVN_V:0));}
uint32_t runtime_mem_cycles_slow(uint32_t a,uint32_t n,uint32_t seq) {(void)seq;if((n!=1 && n!=2 && n!=4) || a&(n-1))fail("native memory alignment");return 1;}
uint32_t runtime_code_cycles(uint32_t p) {(void)p;return 1;}
uint32_t arm9_refill_cycles(uint32_t p) {(void)p;if(bridge->active!=0)fail("wrong refill CPU");return 1;}
uint32_t arm7_refill_cycles(uint32_t p) {(void)p;if(bridge->active!=1)fail("wrong refill CPU");return 1;}
uint32_t arm7_cycle_combine(uint32_t a,uint32_t b,uint32_t c,uint32_t d) {(void)b;(void)c;(void)d;if(bridge->active!=1)fail("wrong timing CPU");return a;}
uint32_t runtime_mul_cycles(uint32_t a,uint32_t b,uint32_t c) {(void)a;(void)b;(void)c;return 1;}
static void no_carry(int c) {if(c)fail("unsupported flag-changing shift helper");}
uint32_t arm_shift_lsl(uint32_t v,uint32_t n,int c) {no_carry(c);return n<32?v<<n:0;}
uint32_t arm_shift_lsr(uint32_t v,uint32_t n,int c) {no_carry(c);return n<32?v>>n:0;}
uint32_t arm_shift_asr(uint32_t v,uint32_t n,int c) {no_carry(c);if(!n)return v;if(n>=32)return v&IVN_N?UINT32_MAX:0;return (v>>n)|(v&IVN_N?UINT32_MAX<<(32-n):0);}
uint32_t arm_shift_ror(uint32_t v,uint32_t n,int c) {no_carry(c);n&=31;return n?(v>>n)|(v<<(32-n)):v;}
void runtime_call_push_return(uint32_t p) {if(bridge->site->kind!=IVNA_CALL || p!=bridge->site->pc+4 || ++bridge->call_hooks!=1)fail("native call hook");}
void runtime_call_cancel_return(uint32_t p) {(void)p;fail("cancelled native return");}
int runtime_call_should_return(uint32_t p) {(void)p;fail("unexpected return hook");return 0;}
void runtime_link_call(NdsLinkSlot* s) {edge(s->target_pc);}
void runtime_link_branch(NdsLinkSlot* s) {edge(s->target_pc);}
void runtime_link_fallthrough(NdsLinkSlot* s) {edge(s->target_pc);}
uint32_t runtime_mrs_cpsr(void) {if(cpu()->flags_known!=IVN_FLAGS)fail("unknown status");return g_cpu.cpsr;}
void runtime_msr_cpsr(uint32_t v,uint32_t mask) {if(mask!=255 || (v&31)!=31 || (v&32))fail("unsupported status write");g_cpu.cpsr=(g_cpu.cpsr&~mask)|(v&mask);}
void runtime_tick_slow(uint32_t n) {(void)n;fail("native cycle limit");}
bool runtime_should_yield_slow(void) {fail("native unexpected yield");return true;}
bool runtime_slice_yield(void) {fail("native unexpected slice");return true;}
void runtime_swi(uint32_t n) {
    if(bridge->site->kind!=IVNA_SERVICE || !bridge->site->thumb ||
       g_cpu.R[15]!=bridge->site->pc+2)fail("unsupported service/PC convention");
    need(port_binding(bridge,bridge->active));need(ivn_port_delay_begin(bridge->world,bridge->active,n));
}
void runtime_dispatch_bad_entry(uint32_t p) {(void)p;fail("bad native entry");}
void runtime_dispatch_with_exchange(uint32_t p) {(void)p;fail("unexpected native dispatch");}
void runtime_unimplemented_op(const char* op,uint32_t p) {(void)op;(void)p;fail("unsupported native operation");}
void runtime_live_transfer_slow(uint32_t a,uint32_t b,uint32_t k) {(void)a;(void)b;(void)k;fail("unexpected live transfer");}
void runtime_note_live_write(uint32_t a,uint32_t n,uint32_t o,uint32_t v) {(void)a;(void)n;(void)o;(void)v;fail("unchecked native write");}
void runtime_note_code_write_pages(const uint32_t* p,uint32_t n) {(void)p;(void)n;fail("unchecked native code write");}
void runtime_trace_event_slow(uint32_t k,uint32_t p,uint32_t a,uint32_t v,uint32_t n) {(void)k;(void)p;(void)a;(void)v;(void)n;fail("unexpected trace route");}

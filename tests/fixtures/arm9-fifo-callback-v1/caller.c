#include "runtime_arm.h"

void copy_cpu0_4_static_root_0(void);
void copy_cpu0_4_afunc_0201800C(void);

/* 0x02018000  mode=arm  end=0x0201800C  branches=2  indirect */
void copy_cpu0_4_static_root_0(void) {
    if (g_cpu.R[15] != 0x02018000u) {
        switch (g_cpu.R[15]) {
            case 0x02018004u: goto L_02018004;
            case 0x02018008u: goto L_02018008;
            default: runtime_dispatch_bad_entry(g_cpu.R[15]); return;
        }
    }
L_02018000:
    /* 02018000  02018000 A ldr r1,[r15,#0x38] */
    g_cpu.R[15] = 0x02018000u;
    if (runtime_should_yield()) return;
    ++g_insn_count[g_nds_active];
    if (g_insn_hook_armed) runtime_insn_slow();
    uint32_t _cyc_02018000 = 1u;
    uint32_t _code_02018000 = nds_code_numc(0x02018000u, NDS_ARM9_CODE_K(0x02018000u, 0));
    uint32_t _data_02018000 = 0u;
    uint32_t _int_02018000 = 0u;
    _cyc_02018000 = 2u;
    _int_02018000 = 0u;
    uint32_t _base_02018000 = 0x02018008u;
    uint32_t _off_02018000;
    _off_02018000 = 0x00000038u;
    uint32_t _ea_02018000 = _base_02018000 + _off_02018000;
    uint32_t _post_02018000 = _base_02018000 + _off_02018000;
    { uint32_t _m = runtime_mem_cycles(_ea_02018000, 4u, 0u); _cyc_02018000 += _m; _data_02018000 += _m; }
    uint32_t _v_02018000;
    { uint32_t _w = bus_read_u32(_ea_02018000 & ~3u); uint32_t _rot = (_ea_02018000 & 3u) * 8u; _v_02018000 = (_rot == 0u) ? _w : ((_w >> _rot) | (_w << (32u - _rot))); }
    g_cpu.R[1] = _v_02018000;
    g_cpu.R[15] = 0x02018004u;
    runtime_tick(g_nds_active == NDS_ARM9 ? arm9_cycle_combine(_code_02018000, _data_02018000, _int_02018000, 1u) : arm7_cycle_combine(_cyc_02018000, _data_02018000, 1u, (_int_02018000 != 0u)));
    if (runtime_unwinding()) return;
L_02018004:
    /* 02018004  02018004 A mov r0,#0xa */
    g_cpu.R[15] = 0x02018004u;
    if (runtime_should_yield()) return;
    ++g_insn_count[g_nds_active];
    if (g_insn_hook_armed) runtime_insn_slow();
    uint32_t _cyc_02018004 = 1u;
    uint32_t _code_02018004 = nds_code_numc(0x02018004u, NDS_ARM9_CODE_K(0x02018004u, 0));
    uint32_t _data_02018004 = 0u;
    uint32_t _int_02018004 = 0u;
    _cyc_02018004 = 1u;
    _int_02018004 = 0u;
    uint32_t _r_02018004;
    _r_02018004 = 0x0000000Au;
    g_cpu.R[0] = _r_02018004;
    g_cpu.R[15] = 0x02018008u;
    runtime_tick(g_nds_active == NDS_ARM9 ? arm9_cycle_combine(_code_02018004, _data_02018004, _int_02018004, 0u) : arm7_cycle_combine(_cyc_02018004, _data_02018004, 0u, (_int_02018004 != 0u)));
    if (runtime_unwinding()) return;
L_02018008:
    /* 02018008  02018008 A bl 0x02017000 */
    g_cpu.R[15] = 0x02018008u;
    if (runtime_should_yield()) return;
    ++g_insn_count[g_nds_active];
    if (g_insn_hook_armed) runtime_insn_slow();
    uint32_t _cyc_02018008 = 1u;
    uint32_t _code_02018008 = nds_code_numc(0x02018008u, NDS_ARM9_CODE_K(0x02018008u, 0));
    uint32_t _data_02018008 = 0u;
    uint32_t _int_02018008 = 0u;
    _cyc_02018008 = 3u;
    _int_02018008 = 0u;
    g_cpu.R[14] = 0x0201800Cu;
    g_cpu.R[15] = 0x02017000u;
    runtime_call_push_return(0x0201800Cu);
    runtime_tick(g_nds_active == NDS_ARM9 ? arm9_refill_cycles(0x02017000u) : arm7_refill_cycles(0x02017000u));
    if (runtime_unwinding()) return;
    _cyc_02018008 = 0u; _code_02018008 = 0u; _data_02018008 = 0u; _int_02018008 = 0u;
    runtime_live_transfer(0x02018008u, 0x02017000u, NDS_LIVE_TRANSFER_BL);
    { static NdsLinkSlot _lnk_02018008_c = {0, 0u, 0x02017000u, 0};
      runtime_link_call(&_lnk_02018008_c); }
    if (runtime_unwinding()) return;
    if (g_cpu.R[15] != 0x0201800Cu) { runtime_call_cancel_return(0x0201800Cu); return; }
    g_cpu.R[15] = 0x0201800Cu;
    runtime_tick(g_nds_active == NDS_ARM9 ? arm9_cycle_combine(_code_02018008, _data_02018008, _int_02018008, 0u) : arm7_cycle_combine(_cyc_02018008, _data_02018008, 0u, (_int_02018008 != 0u)));
    if (runtime_unwinding()) return;
    /* fall-through to 0x0201800C */
    g_cpu.R[15] = 0x0201800Cu;
    { static NdsLinkSlot _lnk_0201800C_f = {0, 0u, 0x0201800Cu, 0};
      runtime_link_fallthrough(&_lnk_0201800C_f); }
    return;
}

/* 0x0201800C  mode=arm  end=0x02018010  branches=0  indirect */
void copy_cpu0_4_afunc_0201800C(void) {
    if (g_cpu.R[15] != 0x0201800Cu) {
        switch (g_cpu.R[15]) {
            default: runtime_dispatch_bad_entry(g_cpu.R[15]); return;
        }
    }
L_0201800C:
    /* 0201800C  0201800c A bx r14 */
    g_cpu.R[15] = 0x0201800Cu;
    if (runtime_should_yield()) return;
    ++g_insn_count[g_nds_active];
    if (g_insn_hook_armed) runtime_insn_slow();
    uint32_t _cyc_0201800C = 1u;
    uint32_t _code_0201800C = nds_code_numc(0x0201800Cu, NDS_ARM9_CODE_K(0x0201800Cu, 0));
    uint32_t _data_0201800C = 0u;
    uint32_t _int_0201800C = 0u;
    _cyc_0201800C = 3u;
    _int_0201800C = 0u;
    uint32_t _bxt_0201800C = g_cpu.R[14];
    g_cpu.R[15] = _bxt_0201800C & ((_bxt_0201800C & 1u) ? ~1u : ~3u);
    if (_bxt_0201800C & 1u) g_cpu.cpsr |= CPSR_T_BIT; else g_cpu.cpsr &= ~CPSR_T_BIT;
    runtime_tick(g_nds_active == NDS_ARM9 ? arm9_refill_cycles(_bxt_0201800C) : arm7_refill_cycles(_bxt_0201800C));
    if (runtime_unwinding()) return;
    if (runtime_call_should_return(g_cpu.R[15])) return;
    runtime_live_transfer(0x0201800Cu, _bxt_0201800C, NDS_LIVE_TRANSFER_BX);
    runtime_dispatch_with_exchange(_bxt_0201800C);
    return;
    g_cpu.R[15] = 0x02018010u;
    runtime_tick(g_nds_active == NDS_ARM9 ? arm9_cycle_combine(_code_0201800C, _data_0201800C, _int_0201800C, 0u) : arm7_cycle_combine(_cyc_0201800C, _data_0201800C, 0u, (_int_0201800C != 0u)));
    if (runtime_unwinding()) return;
    /* fall-through to 0x02018010 */
    g_cpu.R[15] = 0x02018010u;
    { static NdsLinkSlot _lnk_02018010_f = {0, 0u, 0x02018010u, 0};
      runtime_link_fallthrough(&_lnk_02018010_f); }
    return;
}


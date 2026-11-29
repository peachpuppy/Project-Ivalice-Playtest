#include "runtime_arm.h"

void copy_cpu0_4_static_root_0(void);
void copy_cpu0_4_afunc_0201800C(void);
void copy_cpu0_4_afunc_02018018(void);

/* 0x02018000  mode=arm  end=0x0201800C  branches=4  indirect */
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
    /* 02018004  02018004 A mov r0,r6 */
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
    uint32_t _rm_02018004 = g_cpu.R[6];
    uint32_t _op2_02018004;
    uint32_t _co_02018004;
    _op2_02018004 = _rm_02018004;
    _co_02018004 = cpsr_c();
    uint32_t _r_02018004;
    _r_02018004 = _op2_02018004;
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

/* 0x0201800C  mode=arm  end=0x02018018  branches=2  indirect */
void copy_cpu0_4_afunc_0201800C(void) {
    if (g_cpu.R[15] != 0x0201800Cu) {
        switch (g_cpu.R[15]) {
            case 0x02018010u: goto L_02018010;
            case 0x02018014u: goto L_02018014;
            default: runtime_dispatch_bad_entry(g_cpu.R[15]); return;
        }
    }
L_0201800C:
    /* 0201800C  0201800c A ldr r1,[r15,#0x30] */
    g_cpu.R[15] = 0x0201800Cu;
    if (runtime_should_yield()) return;
    ++g_insn_count[g_nds_active];
    if (g_insn_hook_armed) runtime_insn_slow();
    uint32_t _cyc_0201800C = 1u;
    uint32_t _code_0201800C = nds_code_numc(0x0201800Cu, NDS_ARM9_CODE_K(0x0201800Cu, 0));
    uint32_t _data_0201800C = 0u;
    uint32_t _int_0201800C = 0u;
    _cyc_0201800C = 2u;
    _int_0201800C = 0u;
    uint32_t _base_0201800C = 0x02018014u;
    uint32_t _off_0201800C;
    _off_0201800C = 0x00000030u;
    uint32_t _ea_0201800C = _base_0201800C + _off_0201800C;
    uint32_t _post_0201800C = _base_0201800C + _off_0201800C;
    { uint32_t _m = runtime_mem_cycles(_ea_0201800C, 4u, 0u); _cyc_0201800C += _m; _data_0201800C += _m; }
    uint32_t _v_0201800C;
    { uint32_t _w = bus_read_u32(_ea_0201800C & ~3u); uint32_t _rot = (_ea_0201800C & 3u) * 8u; _v_0201800C = (_rot == 0u) ? _w : ((_w >> _rot) | (_w << (32u - _rot))); }
    g_cpu.R[1] = _v_0201800C;
    g_cpu.R[15] = 0x02018010u;
    runtime_tick(g_nds_active == NDS_ARM9 ? arm9_cycle_combine(_code_0201800C, _data_0201800C, _int_0201800C, 1u) : arm7_cycle_combine(_cyc_0201800C, _data_0201800C, 1u, (_int_0201800C != 0u)));
    if (runtime_unwinding()) return;
L_02018010:
    /* 02018010  02018010 A mov r0,r6 */
    g_cpu.R[15] = 0x02018010u;
    if (runtime_should_yield()) return;
    ++g_insn_count[g_nds_active];
    if (g_insn_hook_armed) runtime_insn_slow();
    uint32_t _cyc_02018010 = 1u;
    uint32_t _code_02018010 = nds_code_numc(0x02018010u, NDS_ARM9_CODE_K(0x02018010u, 0));
    uint32_t _data_02018010 = 0u;
    uint32_t _int_02018010 = 0u;
    _cyc_02018010 = 1u;
    _int_02018010 = 0u;
    uint32_t _rm_02018010 = g_cpu.R[6];
    uint32_t _op2_02018010;
    uint32_t _co_02018010;
    _op2_02018010 = _rm_02018010;
    _co_02018010 = cpsr_c();
    uint32_t _r_02018010;
    _r_02018010 = _op2_02018010;
    g_cpu.R[0] = _r_02018010;
    g_cpu.R[15] = 0x02018014u;
    runtime_tick(g_nds_active == NDS_ARM9 ? arm9_cycle_combine(_code_02018010, _data_02018010, _int_02018010, 0u) : arm7_cycle_combine(_cyc_02018010, _data_02018010, 0u, (_int_02018010 != 0u)));
    if (runtime_unwinding()) return;
L_02018014:
    /* 02018014  02018014 A bl 0x02017008 */
    g_cpu.R[15] = 0x02018014u;
    if (runtime_should_yield()) return;
    ++g_insn_count[g_nds_active];
    if (g_insn_hook_armed) runtime_insn_slow();
    uint32_t _cyc_02018014 = 1u;
    uint32_t _code_02018014 = nds_code_numc(0x02018014u, NDS_ARM9_CODE_K(0x02018014u, 0));
    uint32_t _data_02018014 = 0u;
    uint32_t _int_02018014 = 0u;
    _cyc_02018014 = 3u;
    _int_02018014 = 0u;
    g_cpu.R[14] = 0x02018018u;
    g_cpu.R[15] = 0x02017008u;
    runtime_call_push_return(0x02018018u);
    runtime_tick(g_nds_active == NDS_ARM9 ? arm9_refill_cycles(0x02017008u) : arm7_refill_cycles(0x02017008u));
    if (runtime_unwinding()) return;
    _cyc_02018014 = 0u; _code_02018014 = 0u; _data_02018014 = 0u; _int_02018014 = 0u;
    runtime_live_transfer(0x02018014u, 0x02017008u, NDS_LIVE_TRANSFER_BL);
    { static NdsLinkSlot _lnk_02018014_c = {0, 0u, 0x02017008u, 0};
      runtime_link_call(&_lnk_02018014_c); }
    if (runtime_unwinding()) return;
    if (g_cpu.R[15] != 0x02018018u) { runtime_call_cancel_return(0x02018018u); return; }
    g_cpu.R[15] = 0x02018018u;
    runtime_tick(g_nds_active == NDS_ARM9 ? arm9_cycle_combine(_code_02018014, _data_02018014, _int_02018014, 0u) : arm7_cycle_combine(_cyc_02018014, _data_02018014, 0u, (_int_02018014 != 0u)));
    if (runtime_unwinding()) return;
    /* fall-through to 0x02018018 */
    g_cpu.R[15] = 0x02018018u;
    { static NdsLinkSlot _lnk_02018018_f = {0, 0u, 0x02018018u, 0};
      runtime_link_fallthrough(&_lnk_02018018_f); }
    return;
}

/* 0x02018018  mode=arm  end=0x0201801C  branches=0  indirect */
void copy_cpu0_4_afunc_02018018(void) {
    if (g_cpu.R[15] != 0x02018018u) {
        switch (g_cpu.R[15]) {
            default: runtime_dispatch_bad_entry(g_cpu.R[15]); return;
        }
    }
L_02018018:
    /* 02018018  02018018 A bx r14 */
    g_cpu.R[15] = 0x02018018u;
    if (runtime_should_yield()) return;
    ++g_insn_count[g_nds_active];
    if (g_insn_hook_armed) runtime_insn_slow();
    uint32_t _cyc_02018018 = 1u;
    uint32_t _code_02018018 = nds_code_numc(0x02018018u, NDS_ARM9_CODE_K(0x02018018u, 0));
    uint32_t _data_02018018 = 0u;
    uint32_t _int_02018018 = 0u;
    _cyc_02018018 = 3u;
    _int_02018018 = 0u;
    uint32_t _bxt_02018018 = g_cpu.R[14];
    g_cpu.R[15] = _bxt_02018018 & ((_bxt_02018018 & 1u) ? ~1u : ~3u);
    if (_bxt_02018018 & 1u) g_cpu.cpsr |= CPSR_T_BIT; else g_cpu.cpsr &= ~CPSR_T_BIT;
    runtime_tick(g_nds_active == NDS_ARM9 ? arm9_refill_cycles(_bxt_02018018) : arm7_refill_cycles(_bxt_02018018));
    if (runtime_unwinding()) return;
    if (runtime_call_should_return(g_cpu.R[15])) return;
    runtime_live_transfer(0x02018018u, _bxt_02018018, NDS_LIVE_TRANSFER_BX);
    runtime_dispatch_with_exchange(_bxt_02018018);
    return;
    g_cpu.R[15] = 0x0201801Cu;
    runtime_tick(g_nds_active == NDS_ARM9 ? arm9_cycle_combine(_code_02018018, _data_02018018, _int_02018018, 0u) : arm7_cycle_combine(_cyc_02018018, _data_02018018, 0u, (_int_02018018 != 0u)));
    if (runtime_unwinding()) return;
    /* fall-through to 0x0201801C */
    g_cpu.R[15] = 0x0201801Cu;
    { static NdsLinkSlot _lnk_0201801C_f = {0, 0u, 0x0201801Cu, 0};
      runtime_link_fallthrough(&_lnk_0201801C_f); }
    return;
}


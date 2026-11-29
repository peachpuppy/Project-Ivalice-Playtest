/* Original ARM banked-register adapter for generated native semantics. */
#include "dev_cpu.h"
int dev_cpu_bank(uint32_t cpsr){
    switch(cpsr&31u){
    case 16:case 31:return ARM_BANK_USER;
    case 17:return ARM_BANK_FIQ;
    case 18:return ARM_BANK_IRQ;
    case 19:return ARM_BANK_SUPERVISOR;
    case 23:return ARM_BANK_ABORT;
    case 27:return ARM_BANK_UNDEFINED;
    default:return -1;
    }
}
int dev_cpu_set_cpsr(ArmCpuState* s,uint32_t value){
    int before=dev_cpu_bank(s->cpsr),after=dev_cpu_bank(value);
    if(before<0 || after<0)return 0;
    if(before!=after){
        s->banked_sp[before]=s->R[13];s->banked_lr[before]=s->R[14];
        if(before==ARM_BANK_FIQ || after==ARM_BANK_FIQ){
            uint32_t* outgoing=before==ARM_BANK_FIQ?s->r8_12_fiq:s->r8_12_user;
            const uint32_t* incoming=after==ARM_BANK_FIQ?s->r8_12_fiq:s->r8_12_user;
            for(unsigned i=0;i<5;++i){outgoing[i]=s->R[8+i];s->R[8+i]=incoming[i];}
        }
        s->R[13]=s->banked_sp[after];s->R[14]=s->banked_lr[after];
    }
    s->cpsr=value;return 1;
}
int dev_cpu_msr(ArmCpuState* s,uint32_t value,uint32_t fields,int saved){
    if(fields&~15u)return 0;
    int bank=dev_cpu_bank(s->cpsr);if(bank<0)return 0;
    uint32_t mask=(fields&8u?0xf8000000u:0u)|(fields&1u?0xffu:0u);
    if(saved){
        if(bank==ARM_BANK_USER)return 0;
        s->banked_spsr[bank]=(s->banked_spsr[bank]&~mask)|(value&mask);return 1;
    }
    /* MSR cannot change T; User mode can update condition flags only. */
    mask&=~32u;if((s->cpsr&31u)==16u)mask&=0xf8000000u;
    return dev_cpu_set_cpsr(s,(s->cpsr&~mask)|(value&mask));
}
int dev_cpu_spsr(const ArmCpuState* s,uint32_t* value){
    int bank=dev_cpu_bank(s->cpsr);if(bank<=0)return 0;
    *value=s->banked_spsr[bank];return 1;
}
int dev_cpu_restore(ArmCpuState* s){uint32_t value=0;return dev_cpu_spsr(s,&value) && dev_cpu_set_cpsr(s,value);}
uint32_t dev_cpu_user_read(const ArmCpuState* s,unsigned reg){
    int bank=dev_cpu_bank(s->cpsr);
    if(reg>=8 && reg<=12 && bank==ARM_BANK_FIQ)return s->r8_12_user[reg-8];
    if((reg==13 || reg==14) && bank!=ARM_BANK_USER)return reg==13?s->banked_sp[0]:s->banked_lr[0];
    return s->R[reg];
}
void dev_cpu_user_write(ArmCpuState* s,unsigned reg,uint32_t value){
    int bank=dev_cpu_bank(s->cpsr);
    if(reg>=8 && reg<=12 && bank==ARM_BANK_FIQ)s->r8_12_user[reg-8]=value;
    else if((reg==13 || reg==14) && bank!=ARM_BANK_USER){if(reg==13)s->banked_sp[0]=value;else s->banked_lr[0]=value;}
    else s->R[reg]=value;
}

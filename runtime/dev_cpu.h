#ifndef IVALICE_DEV_CPU_H
#define IVALICE_DEV_CPU_H
#include "runtime_arm_types.h"
int dev_cpu_bank(uint32_t cpsr);
/* Return zero on unsupported/invalid mode, leaving state unchanged. */
int dev_cpu_set_cpsr(ArmCpuState*,uint32_t);
int dev_cpu_msr(ArmCpuState*,uint32_t value,uint32_t fields,int saved);
int dev_cpu_spsr(const ArmCpuState*,uint32_t*);
int dev_cpu_restore(ArmCpuState*);
uint32_t dev_cpu_user_read(const ArmCpuState*,unsigned reg);
void dev_cpu_user_write(ArmCpuState*,unsigned reg,uint32_t);
#endif

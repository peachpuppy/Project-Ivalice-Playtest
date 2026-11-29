#include "dev_native_bank.h"
DevNativeSelection dev_native_select_reference(const DevNativeBank* bank,unsigned cpu,uint32_t pc,unsigned thumb,
                                    DevNativeBytesMatch matches,const NdsDispatchEntry** selected){
    if(selected)*selected=NULL;
    if(!bank || !bank->entries || !selected || !matches || cpu>1 || thumb>1)return DEV_NATIVE_MISSING;
    unsigned lower=0,upper=bank->count;
    while(lower<upper){unsigned mid=lower+(upper-lower)/2;const NdsDispatchEntry* e=&bank->entries[mid];
        if(e->addr<pc || (e->addr==pc && e->thumb<thumb))lower=mid+1;else upper=mid;}
    DevNativeSelection failure=DEV_NATIVE_MISSING;unsigned versions=0;
    for(unsigned i=lower;i<bank->count && bank->entries[i].addr==pc && bank->entries[i].thumb==thumb;++i){
        const NdsDispatchEntry* e=&bank->entries[i];const NdsStaticValidation* v=e->validation;
        if(++versions>65)return DEV_NATIVE_CODE_CHANGED;
        if(!e->fn)return DEV_NATIVE_BAD_FUNCTION;
        if(!v || !v->expected || v->addr>pc || v->size<(thumb?2u:4u) ||
           (uint64_t)pc+(thumb?2u:4u)>(uint64_t)v->addr+v->size ||
           (uint64_t)v->addr+v->size>0x100000000ull || !matches(cpu,v->addr,v->size,v->expected)){
            if(failure==DEV_NATIVE_MISSING)failure=DEV_NATIVE_CODE_CHANGED;
            continue;
        }
        if(v->dependency_count>1024 || (v->dependency_count && !v->dependencies))return DEV_NATIVE_BAD_DEPENDENCIES;
        unsigned j=0;
        for(;j<v->dependency_count;++j){const NdsStaticValidationRange* d=&v->dependencies[j];
            if(!d->size || !d->expected || (uint64_t)d->addr+d->size>0x100000000ull ||
               !matches(cpu,d->addr,d->size,d->expected))break;}
        if(j!=v->dependency_count){failure=DEV_NATIVE_DEPENDENCY_CHANGED;continue;}
        *selected=e;return DEV_NATIVE_MATCH;
    }
    return failure;
}

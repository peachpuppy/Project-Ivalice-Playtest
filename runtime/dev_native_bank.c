#include "dev_native_bank.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
static int entry_order(const void* left,const void* right){
    const NdsDispatchEntry* a=(const NdsDispatchEntry*)left;const NdsDispatchEntry* b=(const NdsDispatchEntry*)right;
    if(a->addr!=b->addr)return a->addr<b->addr?-1:1;
    return a->thumb<b->thumb?-1:a->thumb>b->thumb?1:0;
}
int dev_boot_merge_bank(DevNativeBank* bank,const DevNativeBank* extra,NdsDispatchEntry* storage,size_t capacity){
    if(!bank || !extra || !storage || !bank->entries || !extra->entries || !bank->compiled_cpu || !extra->compiled_cpu ||
       bank->compiled_cpu()!=extra->compiled_cpu() || bank->count>UINT_MAX-extra->count || (size_t)bank->count+extra->count>capacity)return 0;
    size_t count=(size_t)bank->count+extra->count;if(count>SIZE_MAX/sizeof(*storage))return 0;
    memcpy(storage,bank->entries,bank->count*sizeof(*storage));memcpy(storage+bank->count,extra->entries,extra->count*sizeof(*storage));
    qsort(storage,count,sizeof(*storage),entry_order);
    unsigned versions=1;
    for(size_t i=1;i<count;++i){versions=entry_order(&storage[i-1],&storage[i])?1:versions+1;if(versions>65)return 0;}
    bank->entries=storage;bank->count=(unsigned)count;return 1;
}
DevNativeSelection dev_native_select(const DevNativeBank* bank,unsigned cpu,uint32_t pc,unsigned thumb,
                                    DevNativeBytesMatch matches,const NdsDispatchEntry** selected){
    if(selected)*selected=NULL;
    if(!bank || !bank->entries || !selected || !matches || cpu>1 || thumb>1)return DEV_NATIVE_MISSING;
    unsigned lower=0,upper=bank->count;
    while(lower<upper){unsigned mid=lower+(upper-lower)/2;const NdsDispatchEntry* e=&bank->entries[mid];
        if(e->addr<pc || (e->addr==pc && e->thumb<thumb))lower=mid+1;else upper=mid;}
#include "dev_native_validate.inc"
}

/* The index stores only original row positions, never code-validity results. */
struct DevNativeIndex {
    const DevNativeBank* owner;
    const NdsDispatchEntry* entries;
    unsigned (*compiled_cpu)(void);
    unsigned count,cpu;
    size_t bytes;
    unsigned data[];
};
#define INDEX_ROOT (1u<<20)
#define INDEX_PAGE_SLOTS 4096u
#define INDEX_BYTE_LIMIT (32u*1024u*1024u)
DevNativeIndex* dev_native_index_create(const DevNativeBank* bank,unsigned cpu){
    if(!bank || !bank->entries || !bank->count || cpu>1 || !bank->compiled_cpu ||
       bank->compiled_cpu()!=cpu)return NULL;
    unsigned pages=0,last_page=UINT_MAX;
    for(unsigned i=0;i<bank->count;++i){
        const NdsDispatchEntry* row=&bank->entries[i];
        if(i && entry_order(row-1,row)>0)return NULL;
        if(row->thumb>1 || (row->addr&((row->thumb?2u:4u)-1u)))return NULL;
        unsigned page=row->addr>>12;
        if(page!=last_page){++pages;last_page=page;}
    }
    if((uint64_t)pages*64u>bank->count)return NULL; /* Do not expand sparse outliers. */
    uint64_t word_count=INDEX_ROOT+(uint64_t)pages*INDEX_PAGE_SLOTS;
    if(word_count>(INDEX_BYTE_LIMIT-sizeof(DevNativeIndex))/sizeof(unsigned))return NULL;
    size_t words=(size_t)word_count;
    size_t bytes=sizeof(DevNativeIndex)+words*sizeof(unsigned);
    DevNativeIndex* index=(DevNativeIndex*)malloc(bytes);if(!index)return NULL;
    index->owner=bank;index->entries=bank->entries;index->compiled_cpu=bank->compiled_cpu;
    index->count=bank->count;index->cpu=cpu;index->bytes=bytes;
    {
        memset(index->data,255,words*sizeof(unsigned));unsigned next=INDEX_ROOT;
        for(unsigned i=0;i<bank->count;++i){const NdsDispatchEntry* row=&bank->entries[i];
            unsigned page=row->addr>>12;
            if(index->data[page]==UINT_MAX){index->data[page]=next;next+=INDEX_PAGE_SLOTS;}
            unsigned slot=index->data[page]+(((row->addr&4095u)>>1)*2u)+row->thumb;
            if(index->data[slot]==UINT_MAX)index->data[slot]=i; /* First original equal key only. */
        }
    }
    return index;
}
void dev_native_index_destroy(DevNativeIndex* index){free(index);}
size_t dev_native_index_bytes(const DevNativeIndex* index){return index?index->bytes:0;}
DevNativeSelection dev_native_select_indexed(const DevNativeIndex* index,const DevNativeBank* bank,
    unsigned cpu,uint32_t pc,unsigned thumb,DevNativeBytesMatch matches,const NdsDispatchEntry** selected){
    if(!index || !bank || index->owner!=bank || index->entries!=bank->entries || index->count!=bank->count ||
       index->compiled_cpu!=bank->compiled_cpu || index->cpu!=cpu)
        return dev_native_select(bank,cpu,pc,thumb,matches,selected);
    if(selected)*selected=NULL;
    if(!bank->entries || !selected || !matches || cpu>1 || thumb>1)return DEV_NATIVE_MISSING;
    unsigned lower=bank->count;
    if(!(pc&((thumb?2u:4u)-1u))){
        unsigned page=index->data[pc>>12];
        if(page!=UINT_MAX){unsigned first=index->data[page+(((pc&4095u)>>1)*2u)+thumb];
            if(first!=UINT_MAX)lower=first;}
    }
#include "dev_native_validate.inc"
}

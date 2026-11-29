/* Native-mode table search; see dev_native_search.h. Original code. */
#include "dev_native_search.h"
const uint32_t dev_native_search_words[DEV_NATIVE_SEARCH_WORDS]={
    0xE3A0C000u, /* E: mov   r12,#0 */
    0xEA000007u, /*    b     T (+7 words) */
    0xE5902004u, /* L: ldr   r2,[r0,#4] */
    0xE792310Cu, /*    ldr   r3,[r2,r12,lsl #2] */
    0xE5932000u, /*    ldr   r2,[r3] */
    0xE1D220B0u, /*    ldrh  r2,[r2] */
    0xE1520001u, /*    cmp   r2,r1 */
    0x01A00003u, /*    moveq r0,r3 */
    0x012FFF1Eu, /*    bxeq  lr */
    0xE28CC001u, /*    add   r12,r12,#1 */
    0xE5902008u, /* T: ldr   r2,[r0,#8] */
    0xE15C0002u, /*    cmp   r12,r2 */
    0x3AFFFFF4u, /*    bcc   L (-12 words) */
    0xE3A00000u, /*    mov   r0,#0 */
    0xE12FFF1Eu, /*    bx    lr */
};
DevNativeSearchCheck dev_native_search_plan(const uint32_t r[16],DevNativeSearchRead read,void* context,DevNativeSearchPlan* plan){
    const uint32_t list=r[0],key=r[1];
    uint32_t count=0,array=0;
    /* Nothing writes memory while the routine runs, so the count and the array
     * pointer it re-reads on every pass are read once here. */
    if(!read(context,list+8u,4,&count))return DEV_NATIVE_SEARCH_MEMORY;
    if(count>DEV_NATIVE_SEARCH_MAX_COUNT)return DEV_NATIVE_SEARCH_COUNT;
    plan->found=0;plan->index=0;plan->count=count;plan->entry=0;plan->value=0;plan->last_entry=r[3];
    if(count && !read(context,list+4u,4,&array))return DEV_NATIVE_SEARCH_MEMORY;
    for(uint32_t i=0;i<count;++i){
        uint32_t entry=0,name=0,id=0;
        if(!read(context,array+(i<<2),4,&entry) || !read(context,entry,4,&name) || !read(context,name,2,&id))return DEV_NATIVE_SEARCH_MEMORY;
        id&=0xFFFFu;
        if(id==key){
            plan->found=1;plan->index=i;plan->entry=entry;plan->value=id;
            plan->instructions=12u+11u*(uint64_t)i;   /* mov,b,ldr,cmp,bcc + 11 per earlier pass + 7 */
            return DEV_NATIVE_SEARCH_OK;
        }
        plan->last_entry=entry;
    }
    plan->instructions=7u+11u*(uint64_t)count;        /* mov,b + 11 per pass + ldr,cmp,bcc,mov,bx */
    return DEV_NATIVE_SEARCH_OK;
}
void dev_native_search_apply(uint32_t r[16],uint32_t* cpsr,const DevNativeSearchPlan* plan){
    if(plan->found){r[0]=plan->entry;r[2]=plan->value;r[3]=plan->entry;r[12]=plan->index;}
    else{r[0]=0;r[2]=plan->count;r[3]=plan->last_entry;r[12]=plan->count;}
    /* Both exits follow an equal compare ("cmp r2,r1" on a match, "cmp r12,r2"
     * with r12 == count on a miss): N=0 Z=1 C=1 V=0. Then "bx lr". */
    const uint32_t lr=r[14];
    r[15]=lr&((lr&1u)?~1u:~3u);
    *cpsr=(*cpsr&0x0FFFFFDFu)|0x60000000u|((lr&1u)<<5);
}

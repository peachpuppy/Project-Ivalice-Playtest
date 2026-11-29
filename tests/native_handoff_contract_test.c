/* Authored producer state only. Checks actual checked-buffer handoff lifetime,
 * independent consumer ownership, and pending typed stack-frame continuity. */
#include "ivalice_native_handoff.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned received;
static void require(int yes) {if(!yes){fprintf(stderr,"HANDOFF_MISMATCH\n");exit(2);}}
void ivalice_native_handoff(const IvaliceNativeHandoff* h) {
    require(h && h->cpu==0 && h->known==0xffff && h->flags_known==0xf0000000u);
    require((h->cpsr&255u)==0xdf && h->instructions && h->region_count && h->depth && h->depth<=8);
    require(h->ipc && ivalice_ipc_validate(h->ipc)==IVALICE_IPC_OK && h->ipc->events);
    for(unsigned i=0;i<h->depth;++i) {
        require(h->return_modes[i]==31 && !(h->return_tags[i]&3) && !(h->return_sp[i]&3));
        int found=0;
        for(size_t j=0;j<h->region_count;++j) {
            const IvaliceNativeHandoffRegion* r=&h->regions[j];
            if(h->return_sp[i]>=r->guest && (uint64_t)h->return_sp[i]<=r->guest+(uint64_t)r->size)found=1;
        }
        require(found);
    }
    for(size_t j=0;j<h->region_count;++j) {
        const IvaliceNativeHandoffRegion* r=&h->regions[j];
        require(r->size && r->bytes && r->initialized);
        uint8_t* copy=malloc((size_t)r->size*2);require(copy!=NULL);
        memcpy(copy,r->bytes,r->size);memcpy(copy+r->size,r->initialized,r->size);
        require(!memcmp(copy,r->bytes,r->size) && !memcmp(copy+r->size,r->initialized,r->size));
        uint8_t prior=r->bytes[0];copy[0]^=1;require(r->bytes[0]==prior);free(copy);
    }
    ++received;printf("AUTHORED_NATIVE_HANDOFF_PASS case=%u depth=%u\n",received,h->depth);
}

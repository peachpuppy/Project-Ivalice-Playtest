/* Mod loader, runtime part; see dev_mods.h. Original portable C. */
#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS   /* plain fopen/fread are fine here */
#endif
#include "dev_mods.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct DevModPatch {uint64_t offset;uint32_t length,kind;const uint8_t* data;} DevModPatch;
struct DevMods {
    DevCardSource base;
    uint64_t virtual_size,modset_id,plan_hash;
    unsigned count;
    DevModPatch* patches;
    uint8_t* blob;
};

uint64_t dev_mods_fnv64(uint64_t h,const uint8_t* p,size_t n){
    for(size_t i=0;i<n;++i){h^=p[i];h*=0x100000001b3ull;}
    return h;
}
static uint32_t rd32(const uint8_t* p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static uint64_t rd64(const uint8_t* p){return (uint64_t)rd32(p)|(uint64_t)rd32(p+4)<<32;}
static void fail(char* err,size_t n,const char* why){if(err && n){snprintf(err,n,"%s",why);}}

/* Hash `size` bytes of the base source at `offset` (reads in bounded chunks). */
static int base_hash(DevCardSource s,uint64_t offset,uint64_t size,uint64_t* out){
    uint8_t buf[4096];uint64_t h=DEV_MODS_FNV_SEED;
    if(offset>s.size || size>s.size-offset)return 0;
    while(size){
        size_t n=size>sizeof(buf)?sizeof(buf):(size_t)size;
        if(!s.read(s.context,offset,buf,n))return 0;
        h=dev_mods_fnv64(h,buf,n);offset+=n;size-=n;
    }
    *out=h;return 1;
}
/* Ranges no mod may touch: header area, ARM9/ARM7 binaries, FNT, overlay
 * tables and every overlay file (FAT ranges of the overlay table's ids). */
static int refused_ranges(DevCardSource s,uint64_t (*r)[2],unsigned max,unsigned* count){
    uint8_t h[0x200];unsigned n=0;
    if(s.size<sizeof(h) || !s.read(s.context,0,h,sizeof(h)))return 0;
    const unsigned pairs[][2]={{0x20,0x2C},{0x30,0x3C},{0x40,0x44},{0x50,0x54},{0x58,0x5C}};
    uint32_t header_size=rd32(h+0x84);if(header_size<0x200)header_size=0x200;
    r[n][0]=0;r[n][1]=header_size;++n;
    for(unsigned i=0;i<5;++i){uint32_t o=rd32(h+pairs[i][0]),z=rd32(h+pairs[i][1]);if(z){r[n][0]=o;r[n][1]=(uint64_t)o+z;++n;}}
    uint32_t fat=rd32(h+0x48),fat_size=rd32(h+0x4C);
    for(unsigned t=0;t<2;++t){
        uint32_t o=rd32(h+(t?0x58:0x50)),z=rd32(h+(t?0x5C:0x54));
        for(uint32_t e=0;e+32<=z;e+=32){
            uint8_t ent[32],f[8];
            if(!s.read(s.context,(uint64_t)o+e,ent,32))return 0;
            uint32_t id=rd32(ent+24);
            if((uint64_t)id*8+8>fat_size || !s.read(s.context,(uint64_t)fat+id*8u,f,8))return 0;
            if(n>=max)return 0;
            r[n][0]=rd32(f);r[n][1]=rd32(f+4);++n;
        }
    }
    *count=n;return 1;
}

DevMods* dev_mods_load_memory(const uint8_t* p,size_t size,DevCardSource base,char* err,size_t en){
    if(!p || size<64 || memcmp(p,"IVMODPL1",8)){fail(err,en,"not an Ivalice mod plan");return NULL;}
    if(rd32(p+8)!=1){fail(err,en,"unsupported mod plan version");return NULL;}
    if(dev_mods_fnv64(DEV_MODS_FNV_SEED,p,size-8)!=rd64(p+size-8)){fail(err,en,"mod plan checksum mismatch");return NULL;}
    const unsigned count=rd32(p+12);
    const uint64_t base_size=rd64(p+16),virtual_size=rd64(p+24),header_fnv=rd64(p+32),fat_fnv=rd64(p+40);
    if(!base.read || base_size!=base.size){fail(err,en,"mod plan was made for a cartridge of another size");return NULL;}
    if(virtual_size<base_size || virtual_size>base.capacity){fail(err,en,"mod plan size exceeds the cartridge capacity");return NULL;}
    if(count>1000000u || 56ull+16ull*count>size-8){fail(err,en,"mod plan patch table is truncated");return NULL;}
    uint8_t h[0x200];uint64_t hv=0,fv=0;
    if(!base_hash(base,0,0x200,&hv) || !base.read(base.context,0,h,sizeof(h)) ||
       !base_hash(base,rd32(h+0x48),rd32(h+0x4C),&fv)){fail(err,en,"cannot read the cartridge header or FAT");return NULL;}
    if(hv!=header_fnv || fv!=fat_fnv){fail(err,en,"mod plan was made for a different cartridge");return NULL;}
    uint64_t refused[64][2];unsigned refused_count=0;
    if(!refused_ranges(base,refused,64,&refused_count)){fail(err,en,"cannot read the cartridge's protected ranges");return NULL;}
    DevMods* m=(DevMods*)calloc(1,sizeof(*m));
    if(!m){fail(err,en,"out of memory");return NULL;}
    m->patches=(DevModPatch*)calloc(count?count:1,sizeof(DevModPatch));
    m->blob=(uint8_t*)malloc(size);
    if(!m->patches || !m->blob){dev_mods_free(m);fail(err,en,"out of memory");return NULL;}
    memcpy(m->blob,p,size);
    uint64_t data=56ull+16ull*count,prev_end=0;
    for(unsigned i=0;i<count;++i){
        const uint8_t* e=m->blob+56+16u*i;
        DevModPatch* q=&m->patches[i];
        q->offset=rd64(e);q->length=rd32(e+8);q->kind=rd32(e+12);
        if(!q->length || data+q->length>size-8 || q->offset+q->length>virtual_size || q->offset+q->length<q->offset){
            dev_mods_free(m);fail(err,en,"mod plan patch out of range");return NULL;}
        if(i && q->offset<prev_end){dev_mods_free(m);fail(err,en,"mod plan patches overlap or are unsorted");return NULL;}
        for(unsigned k=0;k<refused_count;++k)
            if(q->offset<refused[k][1] && refused[k][0]<q->offset+q->length){
                dev_mods_free(m);fail(err,en,"mod plan touches code, the header or the file name table");return NULL;}
        q->data=m->blob+data;data+=q->length;prev_end=q->offset+q->length;
    }
    if(data!=size-8){dev_mods_free(m);fail(err,en,"mod plan has trailing bytes");return NULL;}
    m->base=base;m->count=count;m->virtual_size=virtual_size;m->modset_id=rd64(p+48);m->plan_hash=rd64(p+size-8);
    return m;
}
DevMods* dev_mods_load_file(const char* path,DevCardSource base,char* err,size_t en){
    FILE* f=path?fopen(path,"rb"):NULL;
    if(!f){fail(err,en,"cannot open the mod plan file");return NULL;}
    uint8_t* buf=NULL;size_t size=0,cap=0;
    for(;;){
        if(size==cap){cap=cap?cap*2:1<<16;if(cap>(1u<<30)){free(buf);fclose(f);fail(err,en,"mod plan too large");return NULL;}
            uint8_t* nb=(uint8_t*)realloc(buf,cap);if(!nb){free(buf);fclose(f);fail(err,en,"out of memory");return NULL;}buf=nb;}
        size_t got=fread(buf+size,1,cap-size,f);size+=got;
        if(got==0)break;
    }
    int bad=ferror(f);fclose(f);
    if(bad){free(buf);fail(err,en,"cannot read the mod plan file");return NULL;}
    DevMods* m=dev_mods_load_memory(buf,size,base,err,en);
    free(buf);return m;
}
int dev_mods_read(void* context,uint64_t offset,uint8_t* out,size_t size){
    DevMods* m=(DevMods*)context;
    if(!m || !out || offset>m->virtual_size || size>m->virtual_size-offset)return 0;
    const uint64_t end=offset+size;
    /* Original bytes below the original image end, erased flash above it. */
    size_t from_base=offset<m->base.size?(size_t)((m->base.size-offset)<size?m->base.size-offset:size):0;
    if(from_base && !m->base.read(m->base.context,offset,out,from_base))return 0;
    if(from_base<size)memset(out+from_base,0xFF,size-from_base);
    /* First patch that might overlap: binary search on offset+length. */
    unsigned lo=0,hi=m->count;
    while(lo<hi){unsigned mid=(lo+hi)/2;if(m->patches[mid].offset+m->patches[mid].length<=offset)lo=mid+1;else hi=mid;}
    for(unsigned i=lo;i<m->count && m->patches[i].offset<end;++i){
        const DevModPatch* q=&m->patches[i];
        uint64_t a=q->offset>offset?q->offset:offset,b=q->offset+q->length<end?q->offset+q->length:end;
        if(a<b)memcpy(out+(a-offset),q->data+(a-q->offset),(size_t)(b-a));
    }
    return 1;
}
DevCardSource dev_mods_source(DevMods* m){
    DevCardSource s={dev_mods_read,m,m->virtual_size,m->base.capacity};
    return s;
}
unsigned dev_mods_patch_count(const DevMods* m){return m?m->count:0;}
uint64_t dev_mods_modset_id(const DevMods* m){return m?m->modset_id:0;}
uint64_t dev_mods_plan_hash(const DevMods* m){return m?m->plan_hash:0;}
void dev_mods_free(DevMods* m){if(!m)return;free(m->patches);free(m->blob);free(m);}

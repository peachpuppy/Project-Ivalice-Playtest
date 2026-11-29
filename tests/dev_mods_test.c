/* Unit test for runtime/dev_mods.c on synthetic data only (no ROM).
 * Without arguments: self-contained checks on a hand-made image and plans.
 * With FIXTURE_DIR: also loads image.nds + mods/ivalice-mods.plan written by
 * tests/check_dev_mods.py (the Python planner) and compares every byte of
 * the virtual cartridge with expected.bin (the Python reference model), and
 * checks that each bad-*.plan there is refused. */
#include "dev_mods.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned failures,checks;
#define CHECK(c) do{++checks;if(!(c)){++failures;fprintf(stderr,"FAIL %s:%d %s\n",__FILE__,__LINE__,#c);}}while(0)

typedef struct {const uint8_t* data;size_t size;} Mem;
static int mem_read(void* ctx,uint64_t off,uint8_t* out,size_t n){
    Mem* m=(Mem*)ctx;if(off>m->size || n>m->size-off)return 0;memcpy(out,m->data+off,n);return 1;
}
static void w32(uint8_t* p,uint32_t v){for(int i=0;i<4;++i)p[i]=(uint8_t)(v>>(8*i));}
static void w64(uint8_t* p,uint64_t v){w32(p,(uint32_t)v);w32(p+4,(uint32_t)(v>>32));}

/* 64 KiB image: header 0x200 (header_size 0x400), ARM9 at 0x400 (0x100),
 * ARM7 0x600 (0x80), FNT 0x800 (0x10), FAT 0x900 (2 entries), overlay table
 * 0xA00 (1 entry -> file 0 at 0x1000..0x1100), file 1 at 0x2000..0x2400. */
static uint8_t image[0x10000];
static void make_image(void){
    memset(image,0,sizeof(image));
    w32(image+0x20,0x400);w32(image+0x2C,0x100);w32(image+0x30,0x600);w32(image+0x3C,0x80);
    w32(image+0x40,0x800);w32(image+0x44,0x10);w32(image+0x48,0x900);w32(image+0x4C,16);
    w32(image+0x50,0xA00);w32(image+0x54,32);w32(image+0x84,0x400);
    w32(image+0x900,0x1000);w32(image+0x904,0x1100);w32(image+0x908,0x2000);w32(image+0x90C,0x2400);
    w32(image+0xA00+24,0);
    for(unsigned i=0x2000;i<0x2400;++i)image[i]=(uint8_t)(i*7);
}
/* Encode a plan the same way tools/ivalice_mods.py encode_plan does. */
static size_t encode(uint8_t* out,const DevCardSource* s,uint64_t vsize,unsigned n,const uint64_t* off,const uint32_t* len,const uint8_t* const* data){
    size_t p=0;memcpy(out,"IVMODPL1",8);w32(out+8,1);w32(out+12,n);
    w64(out+16,s->size);w64(out+24,vsize);
    w64(out+32,dev_mods_fnv64(DEV_MODS_FNV_SEED,image,0x200));
    w64(out+40,dev_mods_fnv64(DEV_MODS_FNV_SEED,image+0x900,16));
    w64(out+48,0x1234);p=56;
    for(unsigned i=0;i<n;++i){w64(out+p,off[i]);w32(out+p+8,len[i]);w32(out+p+12,0);p+=16;}
    for(unsigned i=0;i<n;++i){memcpy(out+p,data[i],len[i]);p+=len[i];}
    w64(out+p,dev_mods_fnv64(DEV_MODS_FNV_SEED,out,p));return p+8;
}

static void self_tests(void){
    make_image();
    Mem mem={image,sizeof(image)};
    DevCardSource base={mem_read,&mem,sizeof(image),0x20000};
    static uint8_t plan[1<<16];char err[200];
    const uint8_t a[4]={1,2,3,4},b[8]={9,9,9,9,9,9,9,9},fat[8]={0,0,1,0,8,0,1,0};
    /* 1. empty plan: loads, no patches, reads identical */
    size_t n=encode(plan,&base,sizeof(image),0,NULL,NULL,NULL);
    DevMods* m=dev_mods_load_memory(plan,n,base,err,sizeof(err));
    CHECK(m!=NULL);CHECK(dev_mods_patch_count(m)==0);
    {static uint8_t buf[sizeof(image)];DevCardSource s=dev_mods_source(m);
     CHECK(s.read(s.context,0,buf,sizeof(buf)));CHECK(!memcmp(buf,image,sizeof(image)));}
    dev_mods_free(m);
    /* 2. in-place patch + FAT patch + relocated data beyond the image end */
    {uint64_t off[3]={0x908,0x2010,0x10000};uint32_t len[3]={8,4,8};const uint8_t* d[3]={fat,a,b};
     n=encode(plan,&base,0x10008,3,off,len,d);
     m=dev_mods_load_memory(plan,n,base,err,sizeof(err));CHECK(m!=NULL);
     DevCardSource s=dev_mods_source(m);CHECK(s.size==0x10008 && s.capacity==0x20000);
     uint8_t buf[32];
     CHECK(s.read(s.context,0x200C,buf,12));
     CHECK(!memcmp(buf,image+0x200C,4) && !memcmp(buf+4,a,4) && !memcmp(buf+8,image+0x2014,4));
     CHECK(s.read(s.context,0xFFF8,buf,16));
     CHECK(!memcmp(buf,image+0xFFF8,8) && !memcmp(buf+8,b,8));
     CHECK(s.read(s.context,0x908,buf,8) && !memcmp(buf,fat,8));
     CHECK(!s.read(s.context,0x10000,buf,9));   /* past the virtual end */
     dev_mods_free(m);}
    /* 3. erased flash between the image end and a relocated patch */
    {uint64_t off[1]={0x10010};uint32_t len[1]={4};const uint8_t* d[1]={a};
     n=encode(plan,&base,0x10014,1,off,len,d);m=dev_mods_load_memory(plan,n,base,err,sizeof(err));CHECK(m!=NULL);
     uint8_t buf[8];DevCardSource s=dev_mods_source(m);
     CHECK(s.read(s.context,0x1000C,buf,8));CHECK(buf[0]==0xFF && buf[3]==0xFF && !memcmp(buf+4,a,4));
     dev_mods_free(m);}
    /* 4. refusals: header, ARM9, FNT, overlay file, overlap, checksum, other cartridge */
    {const uint64_t bad_off[]={0x10,0x420,0x804,0x1080};
     for(unsigned i=0;i<4;++i){uint64_t off[1]={bad_off[i]};uint32_t len[1]={4};const uint8_t* d[1]={a};
        n=encode(plan,&base,sizeof(image),1,off,len,d);
        CHECK(dev_mods_load_memory(plan,n,base,err,sizeof(err))==NULL);
        CHECK(strstr(err,"code")!=NULL);}}
    {uint64_t off[2]={0x2000,0x2002};uint32_t len[2]={4,4};const uint8_t* d[2]={a,a};
     n=encode(plan,&base,sizeof(image),2,off,len,d);CHECK(dev_mods_load_memory(plan,n,base,err,sizeof(err))==NULL);}
    {uint64_t off[1]={0x2000};uint32_t len[1]={4};const uint8_t* d[1]={a};
     n=encode(plan,&base,sizeof(image),1,off,len,d);
     plan[n-20]^=1;CHECK(dev_mods_load_memory(plan,n,base,err,sizeof(err))==NULL);CHECK(strstr(err,"checksum")!=NULL);
     plan[n-20]^=1;
     {DevMods* good=dev_mods_load_memory(plan,n,base,err,sizeof(err));CHECK(good!=NULL);dev_mods_free(good);}
     image[0x100]^=1;CHECK(dev_mods_load_memory(plan,n,base,err,sizeof(err))==NULL);CHECK(strstr(err,"different cartridge")!=NULL);
     image[0x100]^=1;}
    {uint64_t off[1]={0x1FFFC};uint32_t len[1]={8};const uint8_t* d[1]={b};
     n=encode(plan,&base,0x20004,1,off,len,d);CHECK(dev_mods_load_memory(plan,n,base,err,sizeof(err))==NULL);}
    CHECK(dev_mods_load_memory((const uint8_t*)"nope",4,base,err,sizeof(err))==NULL);
}

static uint8_t* slurp(const char* path,size_t* size){
    FILE* f=fopen(path,"rb");if(!f)return NULL;
    fseek(f,0,SEEK_END);long n=ftell(f);fseek(f,0,SEEK_SET);
    uint8_t* b=(uint8_t*)malloc(n>0?(size_t)n:1);
    if(b && fread(b,1,(size_t)n,f)!=(size_t)n){free(b);b=NULL;}
    fclose(f);*size=(size_t)n;return b;
}
static void fixture_tests(const char* dir){
    char path[1024];size_t isize=0,esize=0;char err[200];
    snprintf(path,sizeof(path),"%s/image.nds",dir);uint8_t* img=slurp(path,&isize);
    snprintf(path,sizeof(path),"%s/expected.bin",dir);uint8_t* exp=slurp(path,&esize);
    CHECK(img && exp);if(!img || !exp)return;
    Mem mem={img,isize};DevCardSource base={mem_read,&mem,isize,0x20000};
    snprintf(path,sizeof(path),"%s/mods/%s",dir,DEV_MODS_PLAN_NAME);
    DevMods* m=dev_mods_load_file(path,base,err,sizeof(err));
    if(!m)fprintf(stderr,"plan refused: %s\n",err);
    CHECK(m!=NULL);
    if(m){DevCardSource s=dev_mods_source(m);uint8_t* buf=(uint8_t*)malloc(esize);
        CHECK(s.size==esize);
        /* Read in odd-sized pieces, as the card model does. */
        int ok=1;for(size_t p=0;p<esize;){size_t k=esize-p<777?esize-p:777;ok&=s.read(s.context,p,buf+p,k);p+=k;}
        CHECK(ok);CHECK(!memcmp(buf,exp,esize));
        printf("fixture: %u patches, virtual size %zu, mod set %016llx\n",dev_mods_patch_count(m),esize,
               (unsigned long long)dev_mods_modset_id(m));
        free(buf);dev_mods_free(m);}
    for(int i=1;i<=3;++i){
        snprintf(path,sizeof(path),"%s/bad-%d.plan",dir,i);
        DevMods* b=dev_mods_load_file(path,base,err,sizeof(err));CHECK(b==NULL);dev_mods_free(b);
    }
    free(img);free(exp);
}
int main(int argc,char** argv){
    self_tests();
    if(argc>1)fixture_tests(argv[1]);
    printf("dev_mods_test: %u checks, %u failures\n",checks,failures);
    return failures?1:0;
}

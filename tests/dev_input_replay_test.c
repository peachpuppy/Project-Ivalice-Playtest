#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "dev_input_replay.h"
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"replay check failed line %d\n",__LINE__);exit(1);}}while(0)
static int parse(DevInputReplay* replay,const char* text){
    FILE* f=tmpfile();CHECK(f);CHECK(fwrite(text,1,strlen(text),f)==strlen(text));rewind(f);
    int result=dev_input_replay_read(replay,f);fclose(f);return result;
}
int main(void){
    DevInputReplay r={0};
    CHECK(parse(&r,"10 1\n14 0\n48 1\n51 0\n"));CHECK(r.count==4);
    for(uint64_t f=0;f<60;++f){
        CHECK(dev_input_replay_step(&r,f)==(f==10 || f==14 || f==48 || f==51));
        CHECK(r.buttons==((f>=10 && f<14) || (f>=48 && f<51)?1u:0u));
    }
    const char* bad[]={"","1 1\n","1 0\n1 0\n","2 0\n1 0\n","-1 0\n","1 -1\n","1 4096\n","1 0 extra\n","1\n","18446744073709551616 0\n","1 18446744073709551616\n"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);++i){DevInputReplay before=r;CHECK(!parse(&r,bad[i]));CHECK(!memcmp(&r,&before,sizeof(r)));}
    CHECK(parse(&r,"0 4095\n1 0"));CHECK(dev_input_replay_step(&r,0));CHECK(r.buttons==4095);
    CHECK(dev_input_replay_step(&r,100));CHECK(!r.buttons && r.next==2);
    CHECK(!dev_input_replay_observed(&r,100,0));CHECK(dev_input_replay_observed(&r,100,99));
    CHECK(!dev_input_replay_observed(&r,100,100));CHECK(!dev_input_replay_observed(&r,0,1));
    CHECK(parse(&r,"0 1 0 0\r\n4 0 255 191\n7 2\n9 0"));
    CHECK(dev_input_replay_step(&r,0) && r.buttons==1 && r.touch.down && !r.touch.x && !r.touch.y);
    CHECK(!dev_input_replay_step(&r,3) && r.touch.down);
    CHECK(dev_input_replay_step(&r,4) && !r.buttons && r.touch.down && r.touch.x==255 && r.touch.y==191);
    CHECK(dev_input_replay_step(&r,7) && r.buttons==2 && !r.touch.down);
    CHECK(dev_input_replay_step(&r,9) && !r.buttons && !r.touch.down);
    const char* bad_touch[]={"0 0 256 0\n1 0","0 0 0 192\n1 0","0 0 0\n1 0","0 0 1 1 1\n1 0","0 0 -1 0\n1 0","0 0 0 0"};
    for(unsigned i=0;i<sizeof(bad_touch)/sizeof(*bad_touch);++i){
        DevInputReplay before=r;CHECK(!parse(&r,bad_touch[i]));CHECK(!memcmp(&r,&before,sizeof(r)));
    }
    CHECK(parse(&r,"10 1\n14 0\n"));CHECK(!dev_input_replay_observed(&r,100,2));
    CHECK(dev_input_replay_step(&r,10));CHECK(!dev_input_replay_observed(&r,100,2));
    CHECK(dev_input_replay_step(&r,14));CHECK(!dev_input_replay_observed(&r,15,2));
    CHECK(dev_input_replay_observed(&r,16,2));
    CHECK(parse(&r,"18446744073709551615 0\n"));CHECK(dev_input_replay_step(&r,UINT64_MAX));
    CHECK(!dev_input_replay_observed(&r,UINT64_MAX,1));
    FILE* f=tmpfile();CHECK(f);
    for(unsigned i=0;i<8192;++i)fprintf(f,"%u %u\n",i,(i+1)%2);
    rewind(f);CHECK(dev_input_replay_read(&r,f));CHECK(r.count==8192);
    CHECK(dev_input_replay_step(&r,8190));CHECK(r.buttons==1 && r.next==8191);
    CHECK(dev_input_replay_step(&r,UINT64_MAX));CHECK(r.next==8192 && !r.buttons);
    CHECK(!fseek(f,0,SEEK_END));fputs("8192 0\n",f);rewind(f);
    DevInputReplay before=r;CHECK(!dev_input_replay_read(&r,f));CHECK(!memcmp(&r,&before,sizeof(r)));fclose(f);
    puts("input replay authored checks PASS");return 0;
}

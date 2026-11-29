#include "dev_input_replay.h"
#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
static int decimal_field(char** cursor,unsigned long long maximum,unsigned long long* value){
    char* start=*cursor;
    while(isspace((unsigned char)*start))++start;
    if(!isdigit((unsigned char)*start))return 0;
    errno=0;
    *value=strtoull(start,cursor,10);
    return !errno && *value<=maximum && (!**cursor || isspace((unsigned char)**cursor));
}
int dev_input_replay_read(DevInputReplay* replay,FILE* file){
    DevInputReplay result={0};char line[96];
    if(!replay || !file)return 0;
    while(fgets(line,sizeof(line),file)){
        char* p=line;
        unsigned long long frame,buttons;
        DevTouch touch={0};
        if(!strchr(line,'\n') && !feof(file))return 0;
        if(!decimal_field(&p,UINT64_MAX,&frame) || !decimal_field(&p,4095,&buttons))return 0;
        while(isspace((unsigned char)*p))++p;
        if(*p){
            unsigned long long x,y;
            if(!decimal_field(&p,255,&x) || !decimal_field(&p,191,&y))return 0;
            while(isspace((unsigned char)*p))++p;
            if(*p)return 0;
            touch.down=1;touch.x=(uint8_t)x;touch.y=(uint8_t)y;
        }
        if(result.count==DEV_INPUT_REPLAY_MAX_EVENTS || (result.count && frame<=result.events[result.count-1].frame))return 0;
        result.events[result.count].frame=(uint64_t)frame;
        result.events[result.count].touch=touch;
        result.events[result.count++].buttons=(uint32_t)buttons;
    }
    if(ferror(file) || !result.count || result.events[result.count-1].buttons || result.events[result.count-1].touch.down)return 0;
    *replay=result;return 1;
}
int dev_input_replay_step(DevInputReplay* replay,uint64_t frame){
    int changed=0;
    while(replay->next<replay->count && replay->events[replay->next].frame<=frame){
        replay->buttons=replay->events[replay->next].buttons;
        replay->touch=replay->events[replay->next].touch;
        ++replay->next;changed=1;
    }
    return changed;
}
int dev_input_replay_observed(const DevInputReplay* replay,uint64_t frame,unsigned tail){
    if(!tail || !replay->count || replay->next!=replay->count)return 0;
    uint64_t last=replay->events[replay->count-1].frame;
    return frame>=last && frame-last>=tail;
}

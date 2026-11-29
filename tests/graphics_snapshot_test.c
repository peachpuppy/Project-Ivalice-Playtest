#include "graphics_snapshot.h"
#include "bitmap_background.h"
#include "frame_bmp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SOURCE_CAPACITY 131582u
typedef struct Fixture {
    IvnWorld world;
    IvnEventJournal journal;
    IvnRgb555SnapshotRequest request;
    IvnRegion regions[2];
    IvnMap maps[4];
    IvnTarget targets[2];
    IvnEvent events[8];
    uint8_t bytes[SOURCE_CAPACITY], state[SOURCE_CAPACITY], permissions[SOURCE_CAPACITY];
    uint8_t extra_bytes[16], extra_state[16], extra_permissions[16];
} Fixture;
static Fixture fixture, saved_fixture;
static IvnRgb555Snapshot snapshot, saved_snapshot, expected_snapshot;
static unsigned checks, scenarios;
#define CHECK(condition) do { ++checks; if (!(condition)) { \
    fprintf(stderr,"FAIL line %u: %s\n", (unsigned)__LINE__, #condition); exit(1); } } while (0)

static void put_word(size_t x, size_t y, uint16_t word)
{
    size_t offset = y*fixture.request.stride+x*2u;
    fixture.bytes[offset] = (uint8_t)word;
    fixture.bytes[offset+1] = (uint8_t)(word>>8);
}

static void reset_fixture(size_t stride)
{
    memset(&fixture,0,sizeof(fixture));
    memset(&snapshot,0xa5,sizeof(snapshot));
    fixture.request = (IvnRgb555SnapshotRequest){0,0x2000u,255u*stride+512u,stride,0x4210u};
    fixture.world.regions=fixture.regions; fixture.world.region_count=2;
    fixture.world.maps=fixture.maps; fixture.world.map_count=1;
    fixture.world.targets=fixture.targets; fixture.world.target_count=2;
    fixture.regions[0]=(IvnRegion){0x10000u,(uint32_t)fixture.request.length,
        fixture.bytes,fixture.state,fixture.permissions};
    fixture.regions[1]=(IvnRegion){0x80000u,16,fixture.extra_bytes,
        fixture.extra_state,fixture.extra_permissions};
    fixture.maps[0]=(IvnMap){0,0x2000u,0x10000u,(uint32_t)fixture.request.length,IVN_R};
    memset(fixture.state,IVN_KNOWN,sizeof(fixture.state));
    memset(fixture.permissions,IVN_R,sizeof(fixture.permissions));
    /* Deliberately full journal, exhausted limits, invalid execution admission.
     * Capture must not depend on CPU banks, devices, scheduling or event room. */
    fixture.journal=(IvnEventJournal){fixture.events,8,8};
    fixture.world.cpu[0].steps=9; fixture.world.cpu[0].step_limit=9;
    fixture.world.cpu[0].memory_ops=7; fixture.world.cpu[0].memory_limit=7;
    fixture.world.event_count=IVN_MAX_EVENTS; fixture.world.event_limit=IVN_MAX_EVENTS;
    fixture.world.now=5; fixture.world.time_limit=5;
    fixture.world.turns=3; fixture.world.turn_limit=3;
    fixture.world.port_pending.active=1; fixture.world.cpu[1].blocked=1;
    put_word(0,0,0x801f); put_word(255,0,0x83e0);
    put_word(1,191,0xfc00); put_word(255,191,0xffff);
    put_word(2,1,0x001f); put_word(7,255,0xffff);
}

static void expect_result(IvnRgb555SnapshotStatus status)
{
    ++scenarios;
    memcpy(&saved_fixture,&fixture,sizeof(fixture));
    memcpy(&saved_snapshot,&snapshot,sizeof(snapshot));
    memcpy(&expected_snapshot,&snapshot,sizeof(snapshot));
    if (status==IVN_RGB555_OK) {
        for (size_t row=0; row<256; ++row)
            memcpy(expected_snapshot.pixels+row*512,
                fixture.bytes+row*fixture.request.stride,512);
        expected_snapshot.backdrop=fixture.request.backdrop;
    }
    CHECK(ivn_rgb555_snapshot_copy(&fixture.world,&fixture.journal,
        &fixture.request,&snapshot)==status);
    CHECK(memcmp(&saved_fixture,&fixture,sizeof(fixture))==0);
    CHECK(memcmp(&snapshot,status==IVN_RGB555_OK?&expected_snapshot:&saved_snapshot,
        sizeof(snapshot))==0);
}

static uint32_t fnv(const uint8_t *bytes,size_t length)
{
    uint32_t hash=UINT32_C(2166136261);
    for(size_t i=0;i<length;++i) hash=(hash^bytes[i])*UINT32_C(16777619);
    return hash;
}

static void render_independent_snapshot(void)
{
    uint8_t *rgba=malloc(196608), *bmp=malloc(196730);
    CHECK(rgba && bmp);
    memset(&fixture,0xcc,sizeof(fixture)); /* Producer no longer available. */
    BitmapBackgroundInput input={snapshot.pixels,sizeof(snapshot.pixels),512,snapshot.backdrop};
    BitmapBackgroundOutput output={rgba,196608,1024};
    CHECK(bitmap_background_render(&input,&output)==BITMAP_BACKGROUND_OK);
    for(size_t y=0;y<192;++y) for(size_t x=0;x<256;++x) {
        uint8_t expected[4]={130,130,130,255};
        if(x==0 && y==0) { expected[0]=251; expected[1]=0; expected[2]=0; }
        if(x==255 && y==0) { expected[0]=0; expected[1]=251; expected[2]=0; }
        if(x==1 && y==191) { expected[0]=0; expected[1]=0; expected[2]=251; }
        if(x==255 && y==191) { expected[0]=251; expected[1]=251; expected[2]=251; }
        CHECK(memcmp(rgba+(y*256+x)*4,expected,4)==0);
    }
    /* Literal constants frozen by independent pixel_oracle.py before build. */
    CHECK(fnv(rgba,196608)==UINT32_C(0x3ecfe265));
    FrameRgba8 frame={rgba,196608,256,192,1024};
    FrameBmpResult result=frame_bmp_encode(&frame,bmp,196730);
    CHECK(result.status==FRAME_BMP_OK && result.size==196730);
    CHECK(fnv(bmp,196730)==UINT32_C(0x679d5059));
    free(bmp); free(rgba);
}

/* Every protected category is moved into valid aligned storage overlapping the
 * destination. All bytes in that arena and the fixture are preservation witnesses. */
static void alias_cases(void)
{
    enum { ARENA_SIZE=600000 };
    uint8_t *arena=malloc(ARENA_SIZE), *before=malloc(ARENA_SIZE);
    CHECK(arena && before);
    for(unsigned kind=0;kind<16;++kind) {
        reset_fixture(512); memset(arena,0x5a,ARENA_SIZE);
        const IvnWorld *world=&fixture.world;
        const IvnEventJournal *journal=&fixture.journal;
        const IvnRgb555SnapshotRequest *request=&fixture.request;
        void *inside=arena+16;
        switch(kind) {
        case 0: memcpy(inside,world,sizeof(*world)); world=inside; break;
        case 1: memcpy(inside,journal,sizeof(*journal)); journal=inside; break;
        case 2: memcpy(inside,request,sizeof(*request)); request=inside; break;
        case 3: memcpy(inside,fixture.regions,sizeof(fixture.regions)); fixture.world.regions=inside; break;
        case 4: memcpy(inside,fixture.maps,sizeof(fixture.maps)); fixture.world.maps=inside; break;
        case 5: memcpy(inside,fixture.targets,sizeof(fixture.targets)); fixture.world.targets=inside; break;
        case 6: memcpy(inside,fixture.events,sizeof(fixture.events)); fixture.journal.events=inside; break;
        case 7: fixture.regions[0].bytes=inside; break;
        case 8: fixture.regions[0].state=inside; break;
        case 9: fixture.regions[0].permissions=inside; break;
        case 10: fixture.regions[1].bytes=inside; break;
        case 11: fixture.regions[1].state=inside; break;
        case 12: fixture.regions[1].permissions=inside; break;
        case 13: /* Only unused event capacity intersects output. */
            fixture.journal.events=(IvnEvent*)arena;
            fixture.journal.capacity=5000;fixture.journal.count=0;
            break;
        case 14: /* Last target, not the first, intersects output's first byte. */
            fixture.world.targets=(IvnTarget*)arena; break;
        case 15: /* Unrelated map for peer CPU still protected. */
            fixture.maps[1]=fixture.maps[0];fixture.maps[1].cpu=1;fixture.world.map_count=2;
            fixture.world.maps=(IvnMap*)inside;
            memcpy(inside,fixture.maps,sizeof(fixture.maps)); break;
        }
        IvnRgb555Snapshot *destination=(IvnRgb555Snapshot*)arena;
        if(kind==13) destination=(IvnRgb555Snapshot*)(arena+sizeof(IvnEvent));
        if(kind==14) destination=(IvnRgb555Snapshot*)(arena+sizeof(IvnTarget));
        memcpy(before,arena,ARENA_SIZE); memcpy(&saved_fixture,&fixture,sizeof(fixture));
        ++scenarios;
        CHECK(ivn_rgb555_snapshot_copy(world,journal,request,destination)==IVN_RGB555_OVERLAP);
        CHECK(memcmp(before,arena,ARENA_SIZE)==0);
        CHECK(memcmp(&fixture,&saved_fixture,sizeof(fixture))==0);
    }
    free(before);free(arena);
}

static void adjacent_and_empty(void)
{
    reset_fixture(512);
    size_t extent=sizeof(IvnRgb555Snapshot)+131072;
    uint8_t *arena=malloc(extent), *before=malloc(extent);
    CHECK(arena && before);
    IvnRgb555Snapshot *destination=(IvnRgb555Snapshot*)arena;
    memcpy(arena+sizeof(*destination),fixture.bytes,131072);
    memset(arena,0xa5,sizeof(*destination));
    fixture.regions[0].bytes=arena+sizeof(*destination);
    fixture.world.targets=(IvnTarget*)destination; fixture.world.target_count=0;
    fixture.journal.events=(IvnEvent*)destination;
    fixture.journal.capacity=0;fixture.journal.count=0;
    memcpy(before,arena,extent);memcpy(&saved_fixture,&fixture,sizeof(fixture));
    ++scenarios;
    CHECK(ivn_rgb555_snapshot_copy(&fixture.world,&fixture.journal,&fixture.request,destination)==IVN_RGB555_OK);
    CHECK(memcmp(destination->pixels,fixture.bytes,131072)==0);
    CHECK(memcmp(arena+sizeof(*destination),before+sizeof(*destination),131072)==0);
    CHECK(memcmp(&fixture,&saved_fixture,sizeof(fixture))==0);
    free(before);free(arena);
}

int main(void)
{
    reset_fixture(512);expect_result(IVN_RGB555_OK);render_independent_snapshot();
    reset_fixture(514);
    for(size_t row=0;row<255;++row) {
        fixture.state[row*514+512]=IVN_UNKNOWN;fixture.state[row*514+513]=255;
        fixture.permissions[row*514+512]=0;fixture.permissions[row*514+513]=255;
    }
    expect_result(IVN_RGB555_OK);render_independent_snapshot();
    reset_fixture(512);fixture.request.cpu=1;fixture.maps[0].cpu=1;expect_result(IVN_RGB555_OK);
    reset_fixture(512);fixture.request.length+=100;expect_result(IVN_RGB555_OK);
    reset_fixture(512);fixture.maps[1]=fixture.maps[0];fixture.maps[1].guest=0x100000;fixture.world.map_count=2;expect_result(IVN_RGB555_OK);
    reset_fixture(512);fixture.maps[1]=fixture.maps[0];fixture.maps[1].cpu=1;fixture.world.map_count=2;expect_result(IVN_RGB555_OK);
    reset_fixture(512);fixture.request.guest=UINT32_C(0xfffe0000);fixture.maps[0].guest=fixture.request.guest;expect_result(IVN_RGB555_OK);
    for(unsigned permission=1;permission<8;permission+=2) {
        reset_fixture(512);fixture.maps[0].permissions=permission;
        memset(fixture.permissions,(int)permission,sizeof(fixture.permissions));expect_result(IVN_RGB555_OK);
    }
    reset_fixture(512);fixture.request.cpu=2;expect_result(IVN_RGB555_INVALID);
    reset_fixture(512);fixture.request.backdrop=0x8000;expect_result(IVN_RGB555_INVALID);
    reset_fixture(512);fixture.request.guest++;expect_result(IVN_RGB555_INVALID);
    reset_fixture(512);fixture.request.stride=513;expect_result(IVN_RGB555_INVALID);
    reset_fixture(512);fixture.request.stride=510;expect_result(IVN_RGB555_INVALID);
    reset_fixture(512);fixture.request.stride=SIZE_MAX-1;expect_result(IVN_RGB555_OVERFLOW);
    reset_fixture(512);fixture.request.length--;expect_result(IVN_RGB555_SHORT_SOURCE);
    reset_fixture(512);fixture.request.guest=UINT32_C(0xfffe0002);expect_result(IVN_RGB555_OVERFLOW);
    reset_fixture(512);fixture.request.length=SIZE_MAX;expect_result(IVN_RGB555_OVERFLOW);
    reset_fixture(512);fixture.world.map_count=0;fixture.world.maps=NULL;expect_result(IVN_RGB555_MAPPING);
    reset_fixture(512);fixture.maps[0].size--;expect_result(IVN_RGB555_MAPPING);
    reset_fixture(512);fixture.maps[1]=fixture.maps[0];fixture.world.map_count=2;expect_result(IVN_RGB555_MAPPING);
    reset_fixture(512);fixture.maps[1]=fixture.maps[0];fixture.maps[1].guest+=131070;fixture.maps[1].size=2;fixture.world.map_count=2;expect_result(IVN_RGB555_MAPPING);
    reset_fixture(512);fixture.maps[0].size=65536;fixture.maps[1]=fixture.maps[0];fixture.maps[1].guest+=65536;fixture.maps[1].physical+=65536;fixture.world.map_count=2;expect_result(IVN_RGB555_MAPPING);
    reset_fixture(512);fixture.regions[0].size--;expect_result(IVN_RGB555_MAPPING);
    reset_fixture(512);fixture.regions[1]=fixture.regions[0];expect_result(IVN_RGB555_MAPPING);
    reset_fixture(512);fixture.regions[1].physical=0x2fffe;fixture.regions[1].size=2;expect_result(IVN_RGB555_MAPPING);
    reset_fixture(512);fixture.maps[0].permissions=IVN_W;expect_result(IVN_RGB555_UNREADABLE);
    for(unsigned state=0;state<5;++state) if(state!=IVN_KNOWN) {
        reset_fixture(512);fixture.state[131071]=(uint8_t)state;
        expect_result(state>IVN_SCRATCH?IVN_RGB555_INVALID:IVN_RGB555_UNKNOWN);
    }
    reset_fixture(512);fixture.permissions[131071]=IVN_W;expect_result(IVN_RGB555_UNREADABLE);
    reset_fixture(512);fixture.permissions[131071]=8|IVN_R;expect_result(IVN_RGB555_INVALID);
    reset_fixture(512);fixture.maps[0].cpu=2;expect_result(IVN_RGB555_INVALID);
    reset_fixture(512);fixture.maps[0].permissions=9;expect_result(IVN_RGB555_INVALID);
    reset_fixture(512);fixture.maps[0].size=0;expect_result(IVN_RGB555_INVALID);
    reset_fixture(512);fixture.maps[0].guest=UINT32_MAX;expect_result(IVN_RGB555_INVALID);
    reset_fixture(512);fixture.regions[0].physical=UINT32_MAX;expect_result(IVN_RGB555_INVALID);
    reset_fixture(512);fixture.journal.count=9;expect_result(IVN_RGB555_INVALID);
    reset_fixture(512);fixture.world.region_count=SIZE_MAX;expect_result(IVN_RGB555_OVERFLOW);
    reset_fixture(512);fixture.world.map_count=SIZE_MAX;expect_result(IVN_RGB555_OVERFLOW);
    reset_fixture(512);fixture.world.target_count=SIZE_MAX;expect_result(IVN_RGB555_OVERFLOW);
    reset_fixture(512);fixture.journal.capacity=SIZE_MAX;expect_result(IVN_RGB555_OVERFLOW);
    reset_fixture(512);fixture.regions[1].state=NULL;expect_result(IVN_RGB555_OVERFLOW);
    reset_fixture(512);fixture.world.maps=NULL;expect_result(IVN_RGB555_OVERFLOW);
    reset_fixture(512);fixture.regions[1].bytes=(uint8_t*)(uintptr_t)(UINTPTR_MAX-8);expect_result(IVN_RGB555_OVERFLOW);
    reset_fixture(512);memcpy(&saved_snapshot,&snapshot,sizeof(snapshot));
    CHECK(ivn_rgb555_snapshot_copy(NULL,&fixture.journal,&fixture.request,&snapshot)==IVN_RGB555_INVALID);
    CHECK(ivn_rgb555_snapshot_copy(&fixture.world,NULL,&fixture.request,&snapshot)==IVN_RGB555_INVALID);
    CHECK(ivn_rgb555_snapshot_copy(&fixture.world,&fixture.journal,NULL,&snapshot)==IVN_RGB555_INVALID);
    CHECK(ivn_rgb555_snapshot_copy(&fixture.world,&fixture.journal,&fixture.request,NULL)==IVN_RGB555_INVALID);
    CHECK(memcmp(&snapshot,&saved_snapshot,sizeof(snapshot))==0);scenarios+=4;
    alias_cases();adjacent_and_empty();
    printf("PASS: %u scenarios; %u checks\n",scenarios,checks);
    return 0;
}

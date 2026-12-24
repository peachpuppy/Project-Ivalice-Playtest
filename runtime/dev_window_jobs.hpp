#pragma once
/* Change Jobs (main menu > Unit Info > unit > Change Jobs) for the 16:9 window.
 *
 * Presentation only; nothing here writes guest memory.
 *
 * On the DS, Change Jobs keeps the unit's Unit Info page on the upper screen and puts
 * the JOBS list on the lower screen. While a job is highlighted the page stays the
 * unit's own page (same job name, equipment and abilities) and adds a change column
 * beside Move, Jump, Evasion and Speed: what the highlighted job would change
 * ("+1" cyan, "-1" salmon, as in the fitting room). Picking a different job asks
 * "Changing jobs will remove some abilities and equipment from the unit. Proceed?"
 * (Yes / Cancel) on the lower screen; the page keeps the change column meanwhile.
 * Y (Help) lays the job's description over the list.
 *
 * In the 16:9 window this page is drawn by the Jobs card (dev_jobs_cards.hpp); the drawn Unit Info page of
 * dev_window_fitting.hpp beside the game's lower screen is the non-widescreen layout only (v0.4.3).
 *
 * Where the values come from (read-only; found on the campaign replay's Moorabella
 * save, Luso the Soldier, twelve highlighted jobs, build 966-49, 2026-12-01):
 *   - 0x021326D4 u32 (the Unit Info step, viewer_fitting_room::fitting_room_step_addr):
 *     3 on Change Jobs (the list, the Yes / Cancel question and Help), next to
 *     0 = unit, 2 = slot, 1 = trying an item;
 *   - 0x021326E0 4 x s16: the change column the game draws, in the page's order Move,
 *     Jump, Evasion, Speed. Soldier 0 0 0 0, Thief 0 +1 +5 0, White Mage and Black
 *     Mage -1 0 0 0, Archer 0 0 +5 0, Ninja 0 +1 +15 0, Illusionist -1 0 0 0, Hunter
 *     0 0 +5 0, the locked "???" rows 0 0 0 0: every one as on the game's page. It reads
 *     0 0 0 0 outside Change Jobs. A non-zero Speed change was not seen on this save.
 * The other stats, the job name, equipment and abilities on the game's page are the
 * unit's own (unchanged while a job is highlighted), which the Unit Info page already
 * reads from the unit's record. Every read is bounds-checked; an implausible change
 * column (beyond +/-99) leaves it out (no column), never a guessed number. */
#include <array>
#include <cstdint>
#include "dev_window_shop.hpp"

namespace viewer_jobs {

constexpr uint32_t change_jobs_step=3u;            // fitting_room_step_addr on Change Jobs
constexpr uint32_t job_change_addr=0x021326E0u;    // 4 x s16: Move, Jump, Evasion, Speed
constexpr int job_change_count=4;
constexpr viewer_shop::Stat job_change_stat[job_change_count]={viewer_shop::move,viewer_shop::jump,
                                                               viewer_shop::evasion,viewer_shop::speed};
constexpr int job_change_limit=99;

enum class UnitMenuPage {unknown,ability_slots,ability_choices,jobs,job_confirmation,ability_transition};
struct UnitMenuState {
    UnitMenuPage page=UnitMenuPage::unknown;
    int row=-1;       // Absolute highlighted row in the list, including its scroll offset.
    int choice=-1;    // The game's active Yes/Cancel choice during a job confirmation.
    int first=0,length=0; // Visible Jobs rows begin at first; the stylus uses display rows.
    int waiting_slot=-1;  // ability_transition: the slot list is up with this row marked, but takes no button yet.
    bool shows_abilities() const{return page==UnitMenuPage::ability_slots || page==UnitMenuPage::ability_choices ||
                                        page==UnitMenuPage::ability_transition;}
};

// Where a message window keeps how many answers it offers, and the places of the first two in the game's list of open
// lines. The places depend on what else is open: the same question has other ones from another way into the menu.
constexpr uint32_t answer_count_offset = 0x318;
constexpr uint32_t first_answer_offset = 0x320;
constexpr uint32_t second_answer_offset = 0x322;
constexpr unsigned no_line = 0xffff;

inline bool is_question_with_two_answers(const viewer_shop::Ram& memory, uint32_t window) {
    const unsigned first = memory.u16(window + first_answer_offset);
    const unsigned second = memory.u16(window + second_answer_offset);
    return memory.u8(window + answer_count_offset) == 2 && first != no_line && second != no_line && first != second;
}

inline int job_confirmation(const viewer_shop::Ram& r){
    const uint32_t modal=r.u32(0x021299f0),manager=r.u32(0x021299ec);
    if(modal%4 || !r.ok(modal,0x324) || manager%4 || !r.ok(manager,4) ||
       r.u32(modal+0x274)!=modal || r.u32(modal+0x288)!=7 || r.u32(modal+0x270)!=0x76 ||
       !is_question_with_two_answers(r,modal))return -1;
    const int choice=r.u16(modal+0x31c);
    if(choice>1)return -1;
    bool found=false;
    uint32_t node=r.u32(manager),previous=0;
    for(unsigned i=0;node;++i){
        if(i>=128 || node%4 || !r.ok(node,8) || r.u32(node)!=previous)return -1;
        found|=node==modal;previous=node;node=r.u32(node+4);
    }
    return found?choice:-1;
}

// The caller has verified the selected unit and nonmerchant context. Allocated
// widgets can outlive a menu; current step, focus and list bounds matter.
inline UnitMenuState read_unit_menu(const viewer_shop::Ram& r,uint32_t step,bool following_abilities=false){
    if(step!=0 && step!=change_jobs_step)return {};
    bool inactive_slots=false,slot_present=false,ability_footer=false,choices_up=false;
    int waiting_slot=-1;
    UnitMenuState result;
    for(const auto& [widget,type]:viewer_parts::open_parts(r)){
        // Both selectors can be unfocused while they exchange control. The
        // game's 200x16 footer keeps ID 0x20 through that slide, including
        // Back out of the ability page, and changes to 0x23 on the Unit Menu.
        if(following_abilities && step==0 && type==0x020deb14 && r.ok(widget,0x80))
            ability_footer|=r.u32(widget+0x20)==0x001000c8 && r.u32(widget+0x7c)==0x20;
        const bool slots=step==0 && type==0x021367e4;
        const bool choices=step==0 && type==0x0213b864;
        const bool jobs=step==change_jobs_step && type==0x0213c79c;
        if(!slots && !choices && !jobs)continue;
        if(!r.ok(widget,0x7c))return {};
        // Every page of the menu leaves its lists behind, idle (flags 3, no cursor), and Change Equipment's six slots are
        // the same kind of list as the four here. Each is judged by its own flags and cursor: one that is not in use says
        // nothing about this page, whatever its length. Refusing it hid Set Abilities on every visit after one to Change
        // Equipment (Dec 22). In use, six slots are the Equipment page, not this one.
        const auto flags=r.u32(widget+0x78),list=r.u32(widget+8);
        const bool idle=!(flags&4) && !(r.u32(list+0xc4)&0x10);
        if(idle && (choices || (slots && r.u16(list+0x9c)!=4)))continue;
        if(list%4 || !r.ok(list,0xc8) || r.u32(list)!=0x020b31e8)return {};
        const int length=r.u16(list+0x9c),row=r.u16(list+0xa4),scroll=r.u16(list+0xa6);
        if(length<1 || length>128 || row+scroll>=length || (slots && (length!=4 || scroll!=0)))return {};
        const bool focus=(r.u32(list+0xc4)&0x10)!=0;
        if(slots && (flags==3 || flags==7 || flags==0x107 || flags==0x11f))slot_present=true;
        if(slots && !focus && flags==3)inactive_slots=true;
        // After L or R the game shows the next unit's slots at once and gives them their cursor when the camera has
        // arrived: 3 pictures between neighbours, 16 between the last and the first unit (spare, 2026-12-22).
        if(slots && !focus && flags==7)waiting_slot=row;
        choices_up|=choices && flags==7;
        UnitMenuState match;
        if(flags==7 && focus){
            match={slots?UnitMenuPage::ability_slots:choices?UnitMenuPage::ability_choices:UnitMenuPage::jobs,row+scroll};
        }else if(jobs && flags==3 && !focus){
            const int selected=job_confirmation(r);
            if(selected>=0)match={UnitMenuPage::job_confirmation,row+scroll,selected};
        }
        if(match.page!=UnitMenuPage::unknown){
            if(result.page!=UnitMenuPage::unknown)return {};
            match.first=scroll;match.length=length;
            result=match;
        }
    }
    if(result.page==UnitMenuPage::ability_choices && !inactive_slots)return {};
    if(result.page==UnitMenuPage::unknown && slot_present && ability_footer)
        return {UnitMenuPage::ability_transition,-1,-1,0,0,choices_up?-1:waiting_slot}; // Original upper stays live; neither list has a valid cursor.
    return result;
}

// The change column of the highlighted job.
struct JobChange {
    bool ok=false;
    std::array<int,job_change_count> d{};
    // The change of stat `s` (0 for the stats the column never shows, or when not read).
    int of(viewer_shop::Stat s) const{
        if(!ok)return 0;
        for(int k=0;k<job_change_count;++k)if(job_change_stat[k]==s)return d[static_cast<size_t>(k)];
        return 0;
    }
    bool operator==(const JobChange& o) const{return ok==o.ok && d==o.d;}
};
inline JobChange read_job_change(const viewer_shop::Ram& r){
    JobChange c;
    if(!r.p || !r.ok(job_change_addr,2u*job_change_count))return c;
    for(int k=0;k<job_change_count;++k){
        const int v=static_cast<int16_t>(r.u16(job_change_addr+2u*static_cast<uint32_t>(k)));
        if(v<-job_change_limit || v>job_change_limit)return JobChange{};
        c.d[static_cast<size_t>(k)]=v;
    }
    c.ok=true;
    return c;
}

} // namespace viewer_jobs

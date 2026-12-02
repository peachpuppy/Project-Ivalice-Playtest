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
 * In the 16:9 window this page is the drawn Unit Info page of dev_window_fitting.hpp
 * beside the game's lower screen (the merchant layout), the change column included.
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

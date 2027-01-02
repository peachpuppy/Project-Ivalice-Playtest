#pragma once
// The jobs in the game's list (Change Jobs), read from game memory: their names as the list writes them, how much of
// each one is mastered, and how the list shows them. dev_jobs_list.hpp draws them, also those that Help covers on the
// DS screen.
//
// The game keeps a table with 16 bytes for each job of the unit's race, in the order of the list:
//   +0x00  the address of its name; "???" while the unit does not know how to get the job
//   +0x04  the job's number
//   +0x08  what it would change, one signed byte each: Move, Jump, Evasion
//   +0x0C  the percentage of its abilities that is mastered (8 bits), and flags
// The function that fills a row (0x0213C674) reads it like this.
#include "dev_jobs_list_place.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace viewer_jobs_list {

constexpr uint32_t table_offset = 0x218; // in the list's part: where the table is
constexpr uint32_t bytes_per_job = 16;
constexpr uint32_t about_offset = 0x0c;
constexpr uint32_t has_no_meter_bit = 0x100;
constexpr uint32_t can_be_chosen_bit = 0x200;
constexpr uint32_t is_own_job_bit = 0x400;
constexpr uint32_t has_meter_bit = 0x800;

struct Job {
    std::string name;
    bool is_own = false;        // the unit has this job now: golden letters
    bool can_be_chosen = false; // if not, the letters are dimmed
    int percent_mastered = 0;
};

inline std::string read_name(const viewer_shop::Ram& memory, uint32_t address, uint32_t charset) {
    constexpr uint32_t longest_name = 40;
    constexpr uint8_t first_command = 0xc0; // two bytes that are no letter
    std::string name;
    for (uint32_t at = address; at < address + longest_name && memory.ok(at, 1); ++at) {
        const uint8_t letter = memory.u8(at);
        if (!letter) {
            break;
        }
        if (letter >= first_command) {
            ++at;
        } else {
            name += viewer_shop::charset_char(memory, charset, letter);
        }
    }
    return name;
}

// The jobs in the rows on the screen. Empty if there is no such list.
inline std::vector<Job> read_jobs(const viewer_shop::Ram& memory, uint32_t charset, int first, int count) {
    std::vector<Job> jobs;
    if (!memory.p || first < 0 || count <= 0) {
        return jobs;
    }
    const viewer_parts::Part list = viewer_parts::find(memory, list_kind);
    if (!list.object || !memory.ok(list.object, table_offset + 4)) {
        return jobs;
    }
    const uint32_t begin = memory.u32(list.object + table_offset) + static_cast<uint32_t>(first) * bytes_per_job;
    if (begin % 4 || !memory.ok(begin, static_cast<uint32_t>(count) * bytes_per_job)) {
        return jobs;
    }
    for (int row = 0; row < count; ++row) {
        const uint32_t entry = begin + static_cast<uint32_t>(row) * bytes_per_job;
        const uint32_t about = memory.u32(entry + about_offset);
        Job job;
        job.name = read_name(memory, memory.u32(entry), charset);
        job.is_own = about & is_own_job_bit;
        job.can_be_chosen = about & can_be_chosen_bit;
        const bool has_meter = (about & has_meter_bit) && !(about & has_no_meter_bit);
        job.percent_mastered = has_meter ? std::min(static_cast<int>(about & 0xff), 100) : 0;
        jobs.push_back(job);
    }
    return jobs;
}

} // namespace viewer_jobs_list

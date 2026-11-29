/* Project-owned bounded observer storage. Never a guest operation/service. */
#ifndef IVALICE_NATIVE_JOURNAL_H
#define IVALICE_NATIVE_JOURNAL_H
#include "ivalice_native_context.h"
typedef struct IvnEventJournal {
    IvnEvent* events;size_t capacity,count;
} IvnEventJournal;
/* Explicit opt-in. Caller supplies storage and drains between native steps.
 * On success only observer storage/count and world.event_count change. The
 * complete lifetime budget is journal.capacity, not a rolling/dropping log.
 * Leave room in the world buffer for an entire next operation/completion. */
IvnResult ivn_journal_drain(IvnEventJournal*,IvnWorld*);
/* Read-only preflight for an immediately following cooperative batch. Does not
 * reserve persistently: caller must append at most additional events and permit
 * no unrelated observer/guest work before that batch. Checks lifetime + buffer
 * capacity and existing history. Not a rollback of earlier guest instructions. */
IvnResult ivn_journal_reserve(const IvnEventJournal*,const IvnWorld*,size_t additional);
#endif

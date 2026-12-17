#include <modrelay/native.h>
#include <3ds/result.h>
#include <3ds/svc.h>

enum { LinkPeriod = 10000000, ExitPolls = 50 };

/* Every socket call blocks its thread for a few milliseconds on the console.
 * This thread owns the transport so the game thread never waits. */
static void link_thread(void* argument) {
    mr_link* link = argument;
    while (mr_link_poll(link)) svcSleepThread(LinkPeriod);
    // The title ends its process next.
    for (;;) svcSleepThread(LinkPeriod);
}

bool mr_3ds_link_start(mr_link* link, void* stack_top, int priority) {
    Handle thread = 0;
    if (link->thread || R_FAILED(svcCreateThread(&thread, link_thread, (u32)(uintptr_t)link,
                                                 (u32*)stack_top, priority, -2))) return false;
    link->thread = thread;
    return true;
}

void mr_3ds_link_close(mr_link* link) {
    if (!link->thread) return;
    mr_link_request_exit(link);
    for (unsigned i = 0; i < ExitPolls && !mr_link_exited(link); ++i) svcSleepThread(LinkPeriod);
}

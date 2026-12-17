#include <modrelay/options.h>

/* Each entry is free, being written, waiting, or being read; the thread that
 * moves it out of free or waiting owns it until it stores the next state. */
enum { Free, Writing, Waiting, Reading };

static struct {
    mr_config_slot* slot;
    mr_config_value value;
    uint32_t state;
} pending[MR_OPTION_PENDING];
/* Settings changed from the game's Hub; only the taking thread uses it. */
static const mr_config_slot* changed[MR_CONFIG_CAPACITY];
static unsigned changed_count;

static void mark_changed(const mr_config_slot* slot) {
    if (mr_option_changed(slot) || changed_count == MR_CONFIG_CAPACITY) return;
    changed[changed_count++] = slot;
}

bool mr_option_changed(const mr_config_slot* slot) {
    for (unsigned i = 0; i < changed_count; ++i)
        if (changed[i] == slot) return true;
    return false;
}

static bool claim(uint32_t* state, uint32_t from, uint32_t to) {
#if defined(_MSC_VER)
    return (uint32_t)_InterlockedCompareExchange((volatile long*)state, (long)to, (long)from) == from;
#else
    return __atomic_compare_exchange_n(state, &from, to, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
#endif
}

bool mr_option_set(mr_config_slot* slot, mr_config_value value) {
    if (!slot || !mr_config_valid(slot->type, &value)) return false;
    for (unsigned i = 0; i < MR_OPTION_PENDING; ++i)
        if (pending[i].slot == slot && claim(&pending[i].state, Waiting, Writing)) {
            if (pending[i].slot == slot) {
                pending[i].value = value;
                mr_config_store(&pending[i].state, Waiting);
                return true;
            }
            mr_config_store(&pending[i].state, Waiting);
        }
    for (unsigned i = 0; i < MR_OPTION_PENDING; ++i)
        if (claim(&pending[i].state, Free, Writing)) {
            pending[i].slot = slot;
            pending[i].value = value;
            mr_config_store(&pending[i].state, Waiting);
            return true;
        }
    return false;
}

bool mr_option_take(mr_config_slot* slot, mr_config_value* value) {
    for (unsigned i = 0; i < MR_OPTION_PENDING; ++i)
        if (pending[i].slot == slot && claim(&pending[i].state, Waiting, Reading)) {
            if (pending[i].slot != slot) {
                mr_config_store(&pending[i].state, Waiting);
                continue;
            }
            *value = pending[i].value;
            pending[i].slot = 0;
            mr_config_store(&pending[i].state, Free);
            mark_changed(slot);
            /* The Hub's request, if any, waits for the next take. */
            return true;
        }
    return mr_config_take(slot, value);
}

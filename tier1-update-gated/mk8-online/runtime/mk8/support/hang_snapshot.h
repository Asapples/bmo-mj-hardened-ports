// Included by the scheduler. This worker never runs guest code or reads guest memory.
static void mk8_report_guest_threads(const char *token) {
    enum { MAX_THREADS = 96 };
    struct {
        uint64_t id, svc;
        int core, priority, wait;
        bool sync, wants_core;
    } threads[MAX_THREADS];
    uint64_t owners[4];
    unsigned count = 0;
    bool truncated = false;
    if (pthread_mutex_trylock(&g_klock) != 0) {
        LOG("[hang] %s scheduler busy\n", token);
        return;
    }
    for (unsigned i = 0; i < 4; i++)
        owners[i] = g_cores[i].owner ? g_cores[i].owner->id : 0;
    for (KThread *t = g_threads; t; t = t->anext) {
        if (!atomic_load_explicit(&t->started, memory_order_relaxed) || t->finished) continue;
        if (count == MAX_THREADS) {
            truncated = true;
            break;
        }
        threads[count++] = (typeof(threads[0])){
            t->id, atomic_load_explicit(&t->report_svc, memory_order_relaxed),
            t->core, t->prio, t->wait_kind, t->in_sync_wait, t->want_core,
        };
    }
    pthread_mutex_unlock(&g_klock);
    LOG("[hang] %s guest threads=%u truncated=%d core_owners=%llu,%llu,%llu,%llu (0=none)\n",
        token, count, (int)truncated, (unsigned long long)owners[0], (unsigned long long)owners[1],
        (unsigned long long)owners[2], (unsigned long long)owners[3]);
    for (unsigned i = 0; i < count; i++) {
        uint64_t svc = threads[i].svc;
        LOG("[hang] thread=%llu core=%d priority=%d svc=%02x state=%s svc_guest_offset=%llx wait=%d sync=%d wants_core=%d\n",
            (unsigned long long)threads[i].id, threads[i].core, threads[i].priority, (unsigned)svc & 0xff,
            !svc ? "unknown" : (svc & 0x100) ? "inside" : "after", (unsigned long long)(svc >> 9),
            threads[i].wait, (int)threads[i].sync, (int)threads[i].wants_core);
    }
    LOG("[hang] %s complete\n", token);
}

static void *mk8_hang_report_worker(void *path) {
    char last[33] = "";
    for (;;) {
        plat_sleep_until_ns(plat_now_ns() + 200000000);
#ifdef _WIN32
        FILE *file = _wfopen(path, L"rb");
#else
        FILE *file = fopen(path, "rb");
#endif
        if (!file) continue;
        char token[33];
        size_t n = fread(token, 1, sizeof token, file);
        fclose(file);
        if (n != sizeof token - 1) continue;
        token[n] = 0;
        if (strspn(token, "0123456789abcdef") != n || strcmp(last, token) == 0) continue;
        memcpy(last, token, sizeof last);
        mk8_report_guest_threads(token);
    }
    return NULL;
}

void mk8_start_hang_report_worker(void) {
#ifdef _WIN32
    const wchar_t *path = _wgetenv(L"MK8_HANG_REPORT_SIGNAL");
    void *copy = path && *path ? _wcsdup(path) : NULL;
#else
    const char *path = getenv("MK8_HANG_REPORT_SIGNAL");
    void *copy = path && *path ? strdup(path) : NULL;
#endif
    if (!copy) return;
    pthread_t worker;
    if (pthread_create(&worker, NULL, mk8_hang_report_worker, copy) == 0)
        pthread_detach(worker);
    else
        free(copy);
}

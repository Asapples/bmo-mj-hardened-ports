// Included by the Vulkan executor. Only the submitter touches the pending draw data.
#define MK8_GPU_HISTORY 64
typedef struct {
    uint64_t sequence, draws, passes, dispatches, first_fs, last_fs;
    int command_buffers;
} Mk8GpuSubmission;

static pthread_mutex_t mk8_gpu_history_lock = PTHREAD_MUTEX_INITIALIZER;
static Mk8GpuSubmission mk8_gpu_history[MK8_GPU_HISTORY];
static uint64_t mk8_gpu_submissions;
static Mk8GpuSubmission mk8_gpu_pending;

static void mk8_gpu_record_draw(uint64_t fs) {
    if (fs) {
        if (!mk8_gpu_pending.first_fs) mk8_gpu_pending.first_fs = fs;
        mk8_gpu_pending.last_fs = fs;
    }
    mk8_gpu_pending.draws++;
}

static void mk8_gpu_record_submit(uint64_t sequence, int command_buffers) {
    mk8_gpu_pending.sequence = sequence;
    mk8_gpu_pending.command_buffers = command_buffers;
    pthread_mutex_lock(&mk8_gpu_history_lock);
    mk8_gpu_history[mk8_gpu_submissions++ % MK8_GPU_HISTORY] = mk8_gpu_pending;
    pthread_mutex_unlock(&mk8_gpu_history_lock);
    mk8_gpu_pending = (Mk8GpuSubmission){0};
}

static void mk8_gpu_dump_history(void) {
    Mk8GpuSubmission entries[MK8_GPU_HISTORY];
    pthread_mutex_lock(&mk8_gpu_history_lock);
    uint64_t end = mk8_gpu_submissions;
    memcpy(entries, mk8_gpu_history, sizeof entries);
    pthread_mutex_unlock(&mk8_gpu_history_lock);
    uint64_t start = end > MK8_GPU_HISTORY ? end - MK8_GPU_HISTORY : 0;
    LOG("[vk-history] recent submission attempts: %llu\n", (unsigned long long)(end - start));
    for (uint64_t i = start; i < end; i++) {
        Mk8GpuSubmission entry = entries[i % MK8_GPU_HISTORY];
        LOG("[vk-history] seq=%llu buffers=%d draws=%llu passes=%llu dispatches=%llu first_fs=%016llx last_fs=%016llx\n",
            (unsigned long long)entry.sequence, entry.command_buffers, (unsigned long long)entry.draws,
            (unsigned long long)entry.passes, (unsigned long long)entry.dispatches,
            (unsigned long long)entry.first_fs, (unsigned long long)entry.last_fs);
    }
}

void mk8_gpu_report_loss(void) {
    // Let a concurrent failure finish the compact dump before it can exit the process.
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, mk8_gpu_dump_history);
}

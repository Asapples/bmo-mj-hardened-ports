"""Add bounded report diagnostics to the prepared host without editing pinned sources."""

from pathlib import Path
import shutil

RUNTIME = Path(__file__).resolve().parents[1] / 'runtime/mk8'


def patch(path, replacements):
    text = path.read_text(encoding='utf-8')
    for old, new in replacements:
        if text.count(old) != 1:
            raise ValueError(f'{path.name}: diagnostic boundary changed: {old!r}')
        text = text.replace(old, new)
    path.write_text(text, encoding='utf-8')


def prepare(runtime):
    vulkan = runtime / 'nvn/vulkan'
    shutil.copyfile(RUNTIME / 'graphics/device_loss_history.h', vulkan / 'mk8_device_loss_history.h')
    patch(vulkan / 'exec.c', (
        ('static int dl_on = -1;', '#include "mk8_device_loss_history.h"\n\nstatic int dl_on = -1;'),
        ('        dl_note("submit %llu", (unsigned long long)submit_seq + 1);',
         '        mk8_gpu_record_submit(submit_seq + 1, n);\n'
         '        dl_note("submit %llu", (unsigned long long)submit_seq + 1);'),
        ('    stat_draws++;', '    mk8_gpu_record_draw(st.program->stages[1].code_addr ? g_cur_fs_hash : 0);\n'
                              '    stat_draws++;'),
        ('    stat_passes++;', '    mk8_gpu_pending.passes++;\n    stat_passes++;'),
        ('    stat_dispatches++;', '    mk8_gpu_pending.dispatches++;\n    stat_dispatches++;'),
    ))
    patch(vulkan / 'device.c', (
        ('void vk_device_fault_report(void) {\n    static int once;\n    if (once++ || !g_fault_ext) return;',
         'void vk_device_fault_report(void) {\n'
         '    extern void mk8_gpu_report_loss(void);\n'
         '    mk8_gpu_report_loss();\n'
         '    static _Atomic int once;\n'
         '    if (atomic_exchange_explicit(&once, 1, memory_order_relaxed) || !g_fault_ext) return;'),
    ))
    shutil.copyfile(RUNTIME / 'support/hang_snapshot.h', runtime / 'mk8_hang_snapshot.h')
    patch(runtime / 'kernel.h', (
        ('    bool started, finished;', '    _Atomic bool started;\n    bool finished;'),
        ('    uint32_t last_svc;', '    _Atomic uint64_t report_svc;  // guest offset, SVC number and in-progress bit\n'
                                 '    _Atomic uint32_t last_svc;'),
    ))
    patch(runtime / 'kernel.c', (
        ('    pthread_cond_init(&t->cond, NULL);',
         '    atomic_init(&t->started, false);\n'
         '    atomic_init(&t->last_svc, 0);\n'
         '    atomic_init(&t->report_svc, 0);\n'
         '    pthread_cond_init(&t->cond, NULL);'),
        ('        t_cur->last_svc = imm | 0x100;',
         '        uint64_t offset = pc >= GUEST_LO && pc < GUEST_HI ? pc - GUEST_LO : 0;\n'
         '        atomic_store_explicit(&t_cur->report_svc, (offset << 9) | (imm & 0xff) | 0x100, memory_order_relaxed);\n'
         '        t_cur->last_svc = imm | 0x100;'),
        ('    if (t_cur) t_cur->last_svc &= 0xFF;',
         '    if (t_cur) {\n'
         '        uint64_t svc = atomic_load_explicit(&t_cur->report_svc, memory_order_relaxed);\n'
         '        atomic_store_explicit(&t_cur->report_svc, svc & ~0x100ull, memory_order_relaxed);\n'
         '        t_cur->last_svc &= 0xFF;\n'
         '    }'),
        ('// Every guest thread: where it is and what it waits for',
         '#include "mk8_hang_snapshot.h"\n\n// Every guest thread: where it is and what it waits for'),
    ))
    patch(runtime / 'main.c', (
        ('    rt_paths_init();  // the data root becomes the working directory (runtime/paths.h)',
         '    rt_paths_init();  // the data root becomes the working directory (runtime/paths.h)\n'
         '    { extern void mk8_start_hang_report_worker(void); mk8_start_hang_report_worker(); }'),
    ))

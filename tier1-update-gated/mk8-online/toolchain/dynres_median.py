"""Decide dynamic resolution on the median frame time, not the mean (runtime only; nvn/output_scale.c).

Dynamic resolution lowers the render scale when a half-second window of 30 frames runs long. On Vulkan it has no GPU
time, so it decided on the window's mean frame time, and one course-load or shader-compile frame lifted the mean
over 17.4 ms: on an RX 580 with ample headroom it changed scale 8 times in 50 s of Time Trial. At a 1080p display the
factor steps between 1.0 and 0.8 of the render size, and each change reallocates the render targets, a hitch of its
own. The median ignores single long frames and still follows a GPU that is slow on every frame.
"""

DECLARE = 'static void dyn_update(double now, double gpu_ms) {\n'
DECLARE_NEW = '''// MK8 (toolchain/dynres_median.py): the window's frame times, for their median
static double g_dyn_dts[30];
static double mk8_dyn_median(const double *dts, int n) {
    double s[30];
    if (n > 30) n = 30;
    for (int i = 0; i < n; ++i) {  // (insertion sort of at most 30 values)
        int j = i;
        for (; j > 0 && s[j - 1] > dts[i]; --j) s[j] = s[j - 1];
        s[j] = dts[i];
    }
    return n ? (n & 1 ? s[n / 2] : (s[n / 2 - 1] + s[n / 2]) / 2) : 16.7;
}
''' + DECLARE
RECORD = '    g_dyn_dt_sum += dt;\n'
RECORD_NEW = RECORD + '    if (g_dyn_n < 30) g_dyn_dts[g_dyn_n] = dt;  // MK8 (toolchain/dynres_median.py)\n'
DECIDE = '    double avg_dt = g_dyn_dt_sum / g_dyn_n, avg_gpu'
DECIDE_NEW = '    double avg_dt = mk8_dyn_median(g_dyn_dts, g_dyn_n), avg_gpu'


def replace(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f'Dynamic resolution boundary changed: {old[:80]}')
    return text.replace(old, new)


def prepare(runtime):
    path = runtime/'nvn/output_scale.c'
    text = path.read_text(encoding='utf-8')
    for old, new in ((DECLARE, DECLARE_NEW), (RECORD, RECORD_NEW), (DECIDE, DECIDE_NEW)):
        text = replace(text, old, new)
    path.write_text(text, encoding='utf-8')

"""Reuse the previous Vulkan pipeline key while all of its inputs remain unchanged."""


def replace(text, old, new, count=1):
    if text.count(old) != count:
        raise ValueError(f'Pipeline-key cache boundary changed: {old[:100]}')
    return text.replace(old, new)


def prepare(runtime):
    path = runtime/'nvn/vulkan/exec.c'
    text = path.read_text(encoding='utf-8')
    text = replace(text,
                   '    uint64_t copy_row_stride, copy_image_stride;\n} ExecState;',
                   '    uint64_t copy_row_stride, copy_image_stride;\n    uint64_t pipe_revision;\n} ExecState;')
    text = replace(text, '    memset(&st, 0, sizeof st);',
                   '    uint64_t pipe_revision = st.pipe_revision + 1;\n'
                   '    memset(&st, 0, sizeof st);\n'
                   '    st.pipe_revision = pipe_revision;')
    for op, statement in (
        ('CMD_BIND_BLEND', '{ uint8_t *b = x; memcpy(s->blend[b[0] & 7], b, 8);'),
        ('CMD_BIND_CHANNEL_MASK', 'memcpy(&s->channel_mask, x, 4);'),
        ('CMD_BIND_COLOR', 'memcpy(s->color_state, x, 4);'),
        ('CMD_BIND_MULTISAMPLE', 'memcpy(s->ms, x, 0x18);'),
        ('CMD_BIND_POLYGON', 'memcpy(s->poly, x, 4);'),
        ('CMD_SET_DEPTH_CLAMP', "s->depth_clamp = (r->x[0] & 1) != 0;"),
        ('CMD_SET_POINT_SIZE', 's->fixed_point_size = r->f[0];'),
    ):
        text = replace(text, f'case {op}: {statement} return true;',
                       f'case {op}: {statement} s->pipe_revision++; return true;')
    for boundary in ('            memcpy(s->attrib, x, s->nattrib * 4);\n            return true;',
                     '            memcpy(s->stream, x, s->nstream * 8);\n            return true;',
                     '            if (always || memcmp(&prev, &s->rt, sizeof prev)) s->rt_dirty = true;\n            return true;'):
        text = replace(text, boundary, boundary.replace('            return true;',
                       '            s->pipe_revision++;\n            return true;'))
    helper = '''
// pipe_revision covers every ExecState input read by pipe_key; unrelated bindings deliberately retain the cache.
typedef struct {
    const ExecState *state;
    uint64_t revision, hash;
    Prog *prog;
    PassLayout layout;
    int topo_class;
    PipeKey key;
    bool valid;
} PipeKeyCache;
static _Thread_local PipeKeyCache pipe_key_cache;

static uint64_t pipe_key_cached(const ExecState *s, const PassLayout *pl, Prog *pr, int topo_class, PipeKey *out) {
    PipeKeyCache *c = &pipe_key_cache;
    if (c->valid && c->state == s && c->revision == s->pipe_revision && c->prog == pr &&
        c->topo_class == topo_class && !memcmp(&c->layout, pl, sizeof *pl)) {
        *out = c->key;
        return c->hash;
    }
    pipe_key(s, pl, pr, topo_class, out);
    uint64_t hash = hash_words(0xcbf29ce484222325ull, out, sizeof *out);
    if (!hash) hash = 1;
    c->state = s;
    c->revision = s->pipe_revision;
    c->prog = pr;
    c->layout = *pl;
    c->topo_class = topo_class;
    c->key = *out;
    c->hash = hash;
    c->valid = true;
    return hash;
}

'''
    text = replace(text, '\nstatic void draw(CmdRec *r, bool indexed) {', '\n'+helper+'static void draw(CmdRec *r, bool indexed) {')
    text = replace(text, '    pipe_key(&st, &pl, pr, cls, &k);',
                   '    uint64_t ph = pipe_key_cached(&st, &pl, pr, cls, &k);')
    text = replace(text, '    pipe_key(s, &pl, pr, cls, &k);',
                   '    uint64_t ph = pipe_key_cached(s, &pl, pr, cls, &k);')
    text = replace(text, '''    uint64_t ph = hash_words(0xcbf29ce484222325ull, &k, sizeof k);
    if (!ph) ph = 1;
''', '', 2)
    path.write_text(text, encoding='utf-8')

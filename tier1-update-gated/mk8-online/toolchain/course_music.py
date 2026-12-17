"""(#236) Course music setting: mk8d.ini `course_music`, served silent by runtime/mk8/support/course_music.c.

Runs after settings_menu.py and romfs_paths.py (toolchain/host.py), whose patched text it anchors on.
"""


def replace(text, old, new, where):
    if text.count(old) != 1:
        raise ValueError(f'Course music boundary changed in {where}: {old[:80]}')
    return text.replace(old, new)


def prepare(runtime):
    header = runtime / 'settings.h'
    text = header.read_text(encoding='utf-8')
    text = replace(text, '    bool bloom;\n', '    bool bloom;\n    bool course_music;\n', 'settings.h')
    text = replace(text, 'bool mk8_bloom_enabled(void);',
                   'bool mk8_bloom_enabled(void);\nbool mk8_course_music_enabled(void);', 'settings.h')
    header.write_text(text, encoding='utf-8')

    settings = runtime / 'settings.c'
    text = settings.read_text(encoding='utf-8')
    text = replace(text, '    .bloom = true,\n', '    .bloom = true,\n    .course_music = true,\n', 'settings.c')
    text = replace(text, 'bool mk8_bloom_enabled(void) {', '''bool mk8_course_music_enabled(void) {
    return __atomic_load_n(&g_settings.course_music, __ATOMIC_RELAXED);
}
bool mk8_bloom_enabled(void) {''', 'settings.c')
    text = replace(text, '        else if (!strcmp(key, "bloom"))', '''        else if (!strcmp(key, "course_music"))
            __atomic_store_n(&g_settings.course_music, *val != '0' || val[1 + strspn(val + 1, " \\t\\r")],
                             __ATOMIC_RELAXED);
        else if (!strcmp(key, "bloom"))''', 'settings.c')
    text = replace(text, '    fprintf(f, "bloom = %d\\n", mk8_bloom_enabled());',
                   '    fprintf(f, "bloom = %d\\n", mk8_bloom_enabled());\n'
                   '    fprintf(f, "course_music = %d\\n", mk8_course_music_enabled());', 'settings.c')
    settings.write_text(text, encoding='utf-8')

    fs = runtime / 'services/fs.c'
    text = fs.read_text(encoding='utf-8')
    read = 'if (r != (ssize_t)(b - a)) { LOG("[fs] incomplete read of %s\\n", f->host); return -1; }'
    text = replace(text, read, read + '''
        extern void mk8_course_music_filter(const char *, int, uint64_t, uint8_t *, uint64_t, uint64_t);
        mk8_course_music_filter(f->path, f->fd, f->size, dst + (a - off), a - f->off, b - a);''', 'services/fs.c')
    fs.write_text(text, encoding='utf-8')

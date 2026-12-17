extern bool mk8_course_music_enabled(void);

static unsigned char *mk8_music_keys;
static size_t mk8_music_key_count;

static void mk8_load_music_keys(void) {
    const char *base = SDL_GetBasePath();
    char path[4096];
    if (!base || SDL_snprintf(path, sizeof path, "%smk8-star-music.bin", base) >= (int)sizeof path) return;
    size_t bytes = 0;
    unsigned char *keys = SDL_LoadFile(path, &bytes);
    if (!keys || bytes < 8 || (bytes - 8) % 32 || memcmp(keys, "MK8STAR1", 8)) {
        SDL_free(keys);
        return;
    }
    mk8_music_keys = keys;
    mk8_music_key_count = (bytes - 8) / 32;
}
// Called on the synchronized renderer update path. Keys are derived from this installation.
static int mk8_compare_audio_key(const void *left, const void *right) {
    return memcmp(left, right, 32);
}

static bool mk8_star_music_voice(uint64_t address) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, mk8_load_music_keys);
    return address >= GUEST_LO && address <= GUEST_HI - 32 && mk8_music_key_count &&
        bsearch((const void *)(uintptr_t)address, mk8_music_keys + 8, mk8_music_key_count, 32,
                mk8_compare_audio_key) != NULL;
}

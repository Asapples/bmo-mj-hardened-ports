#include <modrelay/settings.h>
#include <modrelay/options.h>
#include <modrelay/nickname.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } } while (0)

typedef struct {
    bool mounted;
    unsigned writes;
    int size;
    uint8_t file[MR_SETTINGS_BYTES];
} Storage;

static int read_file(void* context, const char* name, void* data, unsigned capacity) {
    Storage* storage = context;
    (void)name;
    if (!storage->mounted) return MR_STORAGE_UNAVAILABLE;
    if (storage->size < 0) return MR_STORAGE_MISSING;
    const unsigned size = (unsigned)storage->size < capacity ? (unsigned)storage->size : capacity;
    memcpy(data, storage->file, size);
    return (int)size;
}

static bool write_file(void* context, const char* name, const void* data, unsigned size) {
    Storage* storage = context;
    (void)name;
    memcpy(storage->file, data, size);
    storage->size = (int)size;
    ++storage->writes;
    return true;
}

static mr_config_slot *names, *scale, *nickname, *session, *diagnostic;

/* The mod's command handling: accepts every valid setting, never takes a
 * command for its diagnostic. */
static void apply(mr_config_bus* bus) {
    for (uint32_t i = 0; i < bus->count; ++i) {
        mr_config_value value;
        if (&bus->slots[i] != diagnostic && mr_option_take(&bus->slots[i], &value))
            mr_config_publish(&bus->slots[i], value);
    }
}

/* A Hub command. */
static void send(mr_config_slot* slot, mr_config_value value) {
    mr_config_command* command = (mr_config_command*)((uintptr_t)slot + slot->command_delta);
    command->value = value;
    command->sequence += 2;
}

static void frames(mr_settings* settings, mr_config_bus* bus, unsigned count) {
    while (count--) {
        apply(bus);
        mr_settings_update(settings);
    }
}

static void define(mr_config_bus* bus) {
    memset(bus, 0, sizeof(*bus));
    mr_config_init(bus, "test");
    names = mr_config_define(bus, "names.enabled", MR_CONFIG_BOOL, mr_config_bool(true));
    scale = mr_config_define(bus, "names.scale", MR_CONFIG_FLOAT, mr_config_float(1));
    nickname = mr_config_define(bus, MR_NICKNAME_KEY, MR_CONFIG_STRING, (mr_config_value){0});
    session = mr_config_define(bus, MR_SESSION_KEY, MR_CONFIG_INT, mr_config_int(0));
    diagnostic = mr_config_define(bus, "diagnostic.scene", MR_CONFIG_INT, mr_config_int(-1));
    mr_config_seal(bus);
}

static void start(mr_settings* settings, Storage* storage, mr_config_bus* bus) {
    memset(settings, 0, sizeof(*settings));
    settings->storage = (mr_storage_driver){storage, read_file, write_file};
    settings->name = "modrelay.bin";
    settings->config = bus;
}

/* Files from other versions of a mod, written by hand. */
typedef struct { uint8_t bytes[MR_SETTINGS_BYTES]; unsigned size; } File;

static void put(File* file, const void* data, unsigned size) {
    memcpy(file->bytes + file->size, data, size);
    file->size += size;
}

static void word(File* file, uint32_t value) { put(file, &value, 4); }

static void header(File* file) {
    file->size = 0;
    word(file, 0x5453524du);
    word(file, 0);
    word(file, 0);
}

static void entry(File* file, const char* key, uint16_t type, const void* value, uint16_t bytes) {
    word(file, mr_config_hash(key));
    put(file, &type, 2);
    put(file, &bytes, 2);
    put(file, value, bytes);
    while (file->size % 4) file->bytes[file->size++] = 0;
}

static void seal(File* file, Storage* storage) {
    uint32_t hash = 2166136261u;
    memcpy(file->bytes + 4, &file->size, 4);
    for (unsigned i = 12; i < file->size; ++i) hash = (hash ^ file->bytes[i]) * 16777619u;
    memcpy(file->bytes + 8, &hash, 4);
    memcpy(storage->file, file->bytes, file->size);
    storage->size = (int)file->size;
}

/* The name the player types: blank gives the system's back (empty), the rest
 * is cleaned of control characters. */
static int choice(void) {
    mr_config_value typed = {0};
    strcpy(typed.text, "   ");
    CHECK(!mr_profile_choice(typed).text[0]);
    strcpy(typed.text, "Saria");
    CHECK(!strcmp(mr_profile_choice(typed).text, "Saria"));
    memset(typed.text, 'a', sizeof(typed.text));
    CHECK(strlen(mr_profile_choice(typed).text) == 24);
    return 0;
}

int main(void) {
    if (choice()) return 1;
    static mr_config_bus bus;
    static mr_settings settings;
    static Storage storage;
    static mr_link link;
    static mr_transport transport;

    // First run: nothing is written until a value changes.
    define(&bus);
    storage.size = MR_STORAGE_MISSING;
    start(&settings, &storage, &bus);
    mr_link_init(&link, &transport, session, NULL);
    mr_settings_bind_link(&settings, &link);
    frames(&settings, &bus, 30);
    CHECK(!settings.loaded && !storage.writes);   // save data not mounted yet
    storage.mounted = true;
    frames(&settings, &bus, 200);
    CHECK(settings.loaded && !storage.writes);

    // Changes settle before one write.
    send(names, mr_config_bool(false));
    mr_config_value name = {0};
    strcpy(name.text, "Robin");
    send(nickname, name);
    send(session, mr_config_int(7));
    frames(&settings, &bus, MR_SETTINGS_QUIET_FRAMES - 1);
    link.endpoint = (mr_endpoint){{192, 168, 1, 20}, 9000};
    frames(&settings, &bus, MR_SETTINGS_QUIET_FRAMES - 1);
    CHECK(!storage.writes);
    frames(&settings, &bus, 2);
    CHECK(storage.writes == 1);
    frames(&settings, &bus, 300);
    CHECK(storage.writes == 1);

    // Next run: values come back as commands, the endpoint into the link.
    define(&bus);
    start(&settings, &storage, &bus);
    frames(&settings, &bus, 1);
    mr_link_init(&link, &transport, session, NULL);
    mr_settings_bind_link(&settings, &link);
    frames(&settings, &bus, 300);
    CHECK(names->applied.boolean == 0);
    CHECK(!strcmp(nickname->applied.text, "Robin"));
    CHECK(scale->applied.number == 1.0f);
    CHECK(session->applied.integer == 0);         // the session is not kept
    CHECK(diagnostic->applied.integer == -1);
    CHECK(link.endpoint.address[0] == 192 && link.endpoint.address[3] == 20 && link.endpoint.port == 9000);
    CHECK(storage.writes == 1);                    // restoring rewrites nothing

    // A damaged file is ignored, then replaced on the next change.
    storage.file[30] ^= 1;
    define(&bus);
    start(&settings, &storage, &bus);
    mr_link_init(&link, &transport, session, NULL);
    mr_settings_bind_link(&settings, &link);
    frames(&settings, &bus, 300);
    CHECK(names->applied.boolean == 1 && link.endpoint.address[0] == 127);
    CHECK(storage.writes == 1);
    send(scale, mr_config_float(2));
    frames(&settings, &bus, 300);
    CHECK(storage.writes == 2);

    // A file from another version: what this mod can use is restored, the
    // rest keeps its default.
    static File file;
    const uint32_t off = 0, on = 1, fourteen = 14, wide[2] = {1, 2};
    const float big = 2.5f;
    const char future[7] = "abcdef";
    const uint8_t endpoint[6] = {10, 0, 0, 7, 0x41, 0x1f};      // 10.0.0.7:8001
    header(&file);
    entry(&file, "link.endpoint", 0x100, endpoint, sizeof(endpoint));
    entry(&file, "link.endpoint", 0x100, endpoint, 4);           // wrong size
    entry(&file, "names.removed", MR_CONFIG_BOOL, &on, 4);       // no longer defined
    entry(&file, "names.enabled", MR_CONFIG_BOOL, &off, 4);
    entry(&file, "names.scale", MR_CONFIG_BOOL, &on, 4);         // now a float
    entry(&file, "names.future", 9, future, sizeof(future));     // unknown type, odd size
    entry(&file, "diagnostic.scene", MR_CONFIG_INT, &fourteen, 4);
    entry(&file, MR_SESSION_KEY, MR_CONFIG_INT, &fourteen, 4);
    entry(&file, MR_NICKNAME_KEY, MR_CONFIG_STRING, "Player", 7);
    entry(&file, "names.enabled", MR_CONFIG_BOOL, wide, 8);      // wrong size
    seal(&file, &storage);
    define(&bus);
    start(&settings, &storage, &bus);
    mr_link_init(&link, &transport, session, NULL);
    mr_settings_bind_link(&settings, &link);
    frames(&settings, &bus, 300);
    CHECK(names->applied.boolean == 0);
    CHECK(scale->applied.number == 1.0f);
    CHECK(!strcmp(nickname->applied.text, "Player"));
    CHECK(session->applied.integer == 0 && diagnostic->applied.integer == -1);
    CHECK(link.endpoint.address[0] == 10 && link.endpoint.address[3] == 7 && link.endpoint.port == 8001);
    // The diagnostic never takes its restored command; changes are saved anyway.
    const unsigned before = storage.writes;
    send(scale, mr_config_float(1.5f));
    frames(&settings, &bus, 700);
    CHECK(storage.writes == before + 1);

    // An entry cut short ends the list; the entries before it still apply.
    header(&file);
    entry(&file, MR_NICKNAME_KEY, MR_CONFIG_STRING, "Navi", 5);
    entry(&file, "names.scale", MR_CONFIG_FLOAT, &big, 4);
    file.bytes[file.size - 6] = 200;                             // value bytes past the end
    seal(&file, &storage);
    define(&bus);
    start(&settings, &storage, &bus);
    frames(&settings, &bus, 300);
    CHECK(!strcmp(nickname->applied.text, "Navi") && scale->applied.number == 1.0f);

    // A string without its terminator is refused.
    char unterminated[MR_CONFIG_TEXT_SIZE];
    memset(unterminated, 'x', sizeof(unterminated));
    header(&file);
    entry(&file, MR_NICKNAME_KEY, MR_CONFIG_STRING, unterminated, sizeof(unterminated));
    seal(&file, &storage);
    define(&bus);
    start(&settings, &storage, &bus);
    frames(&settings, &bus, 300);
    CHECK(nickname->applied.text[0] == 0);

    // Damaged files and random bytes leave every default.
    for (unsigned i = 0; i < 3; ++i) {
        header(&file);
        entry(&file, "link.endpoint", 0x100, endpoint, sizeof(endpoint));
        entry(&file, "names.enabled", MR_CONFIG_BOOL, &off, 4);
        seal(&file, &storage);
        if (i == 0) storage.file[0] ^= 1;                        // magic
        if (i == 1) storage.file[20] ^= 1;                       // checksum
        if (i == 2) storage.size -= 4;                           // size
        define(&bus);
        start(&settings, &storage, &bus);
        mr_link_init(&link, &transport, session, NULL);
        mr_settings_bind_link(&settings, &link);
        frames(&settings, &bus, 300);
        CHECK(names->applied.boolean == 1 && link.endpoint.address[0] == 127);
    }
    uint32_t seed = 1;
    for (unsigned run = 0; run < 2000; ++run) {
        storage.size = (int)(seed % MR_SETTINGS_BYTES);
        for (int i = 0; i < storage.size; ++i) storage.file[i] = (uint8_t)((seed = seed * 1103515245u + 12345u) >> 16);
        if (run & 1) {   // valid frame around random entries
            memcpy(storage.file, "MRST", 4);
            if (storage.size >= 12) {
                const uint32_t size = (uint32_t)storage.size;
                memcpy(storage.file + 4, &size, 4);
                uint32_t hash = 2166136261u;
                for (int i = 12; i < storage.size; ++i) hash = (hash ^ storage.file[i]) * 16777619u;
                memcpy(storage.file + 8, &hash, 4);
            }
        }
        define(&bus);
        start(&settings, &storage, &bus);
        frames(&settings, &bus, 2);
        CHECK(settings.loaded);
        CHECK(mr_config_valid(MR_CONFIG_STRING, &nickname->applied));
    }

    // The game's Hub: its changes are kept as the Hub's are, with the room.
    // Last, since options.c remembers the slots it changed.
    storage.size = MR_STORAGE_MISSING;
    storage.writes = 0;
    define(&bus);
    start(&settings, &storage, &bus);
    mr_link_init(&link, &transport, session, NULL);
    mr_settings_bind_link(&settings, &link);
    frames(&settings, &bus, 300);
    CHECK(!storage.writes);
    CHECK(mr_option_set(scale, mr_config_float(3)));
    link.room = 12;
    frames(&settings, &bus, 300);
    CHECK(storage.writes == 1);
    define(&bus);
    start(&settings, &storage, &bus);
    mr_link_init(&link, &transport, session, NULL);
    mr_settings_bind_link(&settings, &link);
    frames(&settings, &bus, 300);
    CHECK(scale->applied.number == 3.0f && link.room == 12);
    CHECK(names->applied.boolean == 1);
    CHECK(storage.writes == 1);

    // A room from another file: 0 or the wrong size keeps room 1.
    const uint32_t zero = 0, seven = 7;
    for (unsigned i = 0; i < 3; ++i) {
        header(&file);
        entry(&file, "link.room", 0x101, i == 0 ? &zero : &seven, i == 1 ? 2 : 4);
        seal(&file, &storage);
        define(&bus);
        start(&settings, &storage, &bus);
        mr_link_init(&link, &transport, session, NULL);
        mr_settings_bind_link(&settings, &link);
        frames(&settings, &bus, 2);
        CHECK(link.room == (i == 2 ? 7u : 1u));
    }

    puts("settings: ok");
    return 0;
}

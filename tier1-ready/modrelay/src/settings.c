#include <modrelay/settings.h>
#include <modrelay/options.h>

/* The file is a list of key/value entries, little-endian on every target,
 * after a 12-byte header: magic "MRST", file bytes, FNV-1a of the bytes after
 * the header. Each entry: key (hash of the setting's name, u32), type (u16),
 * value bytes (u16), the value, zeros up to a multiple of 4. The server
 * address is the entry "link.endpoint": address[4] then port (u16); the
 * room, "link.room" (u32).
 *
 * One reader for every version: each entry whose key the mod defines, with
 * the same type and a valid value, is applied; any other entry is skipped.
 * A setting without an entry keeps its default. */
enum {
    Magic = 0x5453524du, HeaderBytes = 12, EntryHeader = 8, WordBytes = 4,
    EndpointType = 0x100, EndpointBytes = 6, RoomType = 0x101, RetryFrames = 60,
    /* A command waits this long at most: the mod may never take one restored
     * for a setting that has since become a diagnostic. */
    PendingFrames = 600
};
#define ENDPOINT_KEY "link.endpoint"
#define ROOM_KEY "link.room"

static uint32_t get32(const uint8_t* p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static unsigned get16(const uint8_t* p) {
    return p[0] | (unsigned)p[1] << 8;
}

static void put32(uint8_t* p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (i * 8));
}

static void put16(uint8_t* p, unsigned value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static uint32_t fnv(uint32_t hash, const uint8_t* data, unsigned size) {
    for (unsigned i = 0; i < size; ++i) hash = (hash ^ data[i]) * 16777619u;
    return hash;
}

static unsigned padded(unsigned bytes) {
    return (bytes + WordBytes - 1) & ~(unsigned)(WordBytes - 1);
}

/* Bytes a value takes in the file: a string up to its terminator. */
static unsigned value_bytes(const mr_config_slot* slot) {
    if (slot->type != MR_CONFIG_STRING) return WordBytes;
    unsigned length = 0;
    while (length + 1 < MR_CONFIG_TEXT_SIZE && slot->applied.text[length]) ++length;
    return length + 1;
}

static mr_config_command* command_of(mr_config_slot* slot) {
    return (mr_config_command*)((uintptr_t)slot + slot->command_delta);
}

/* Settings the mod accepted from a command, without the session and actions. */
static bool saved_slot(const mr_config_slot* slot) {
    return slot->command_delta && slot->type != MR_CONFIG_ACTION &&
           slot->key != mr_config_hash(MR_SESSION_KEY);
}

static const mr_endpoint* current_endpoint(const mr_settings* settings) {
    return settings->link ? &settings->link->endpoint : settings->has_endpoint ? &settings->endpoint : 0;
}

/* The room, or 0 for none to save. */
static uint32_t current_room(const mr_settings* settings) {
    return settings->link ? mr_config_load(&settings->link->room) : settings->has_room ? settings->room : 0;
}

/* Builds without the game's Hub (3DS) leave options.c out. */
#if defined(__GNUC__)
#pragma weak mr_option_changed
#endif
static bool option_changed(const mr_config_slot* slot) {
#if defined(__GNUC__)
    if (!mr_option_changed) return false;
#endif
    return mr_option_changed(slot);
}

/* Changed by the Hub DLL, a restored file, or the game's Hub. */
static bool changed_slot(mr_config_slot* slot) {
    return mr_config_load(&slot->consumed_revision) || option_changed(slot);
}

/* The saved address and room go to the link, once there is one. */
static void give_link(mr_settings* settings) {
    if (!settings->link) return;
    if (settings->has_endpoint) settings->link->endpoint = settings->endpoint;
    if (settings->has_room) mr_config_store(&settings->link->room, settings->room);
}

/* Appends an entry; returns the new size, or the old one when it does not fit. */
static unsigned put_entry(uint8_t* out, unsigned size, uint32_t key, unsigned type,
                          const uint8_t* value, unsigned bytes) {
    const unsigned stored = padded(bytes);
    if (size + EntryHeader + stored > MR_SETTINGS_BYTES) return size;
    put32(out + size, key);
    put16(out + size + 4, type);
    put16(out + size + 6, bytes);
    for (unsigned j = 0; j < stored; ++j) out[size + EntryHeader + j] = j < bytes ? value[j] : 0;
    return size + EntryHeader + stored;
}

/* Builds the file from the current values; returns its size. */
static unsigned build(mr_settings* settings) {
    uint8_t* out = settings->record;
    unsigned size = HeaderBytes;
    const mr_endpoint* endpoint = current_endpoint(settings);
    if (endpoint) {
        uint8_t value[EndpointBytes];
        for (unsigned i = 0; i < 4; ++i) value[i] = endpoint->address[i];
        put16(value + 4, endpoint->port);
        size = put_entry(out, size, mr_config_hash(ENDPOINT_KEY), EndpointType, value, EndpointBytes);
    }
    const uint32_t room = current_room(settings);
    if (room) {
        uint8_t value[WordBytes];
        put32(value, room);
        size = put_entry(out, size, mr_config_hash(ROOM_KEY), RoomType, value, WordBytes);
    }
    mr_config_bus* bus = settings->config;
    for (uint32_t i = 0; bus && i < bus->count && i < MR_CONFIG_CAPACITY; ++i) {
        mr_config_slot* slot = &bus->slots[i];
        if (!saved_slot(slot) || !changed_slot(slot)) continue;
        // A value the mod is publishing reads again on the next frame.
        if (mr_config_load(&slot->applied_sequence) & 1u) continue;
        size = put_entry(out, size, slot->key, slot->type, (const uint8_t*)&slot->applied, value_bytes(slot));
    }
    put32(out, Magic);
    put32(out + 4, size);
    put32(out + 8, fnv(2166136261u, out + HeaderBytes, size - HeaderBytes));
    return size;
}

/* Queues the value as a command, as the Hub would send it. */
static void restore_value(mr_config_bus* bus, uint32_t key, unsigned type, const uint8_t* data,
                          unsigned bytes) {
    for (uint32_t i = 0; i < bus->count && i < MR_CONFIG_CAPACITY; ++i) {
        mr_config_slot* slot = &bus->slots[i];
        if (slot->key != key) continue;
        // A setting that changed type since the file keeps its default.
        if (slot->type != type || !saved_slot(slot)) return;
        if (type == MR_CONFIG_STRING ? !bytes || bytes > MR_CONFIG_TEXT_SIZE : bytes != WordBytes) return;
        mr_config_value value = {0};
        uint8_t* out = (uint8_t*)&value;
        for (unsigned j = 0; j < bytes; ++j) out[j] = data[j];
        // The mod checks its own ranges when it takes the command.
        if (!mr_config_valid(type, &value)) return;
        mr_config_command* command = command_of(slot);
        const uint32_t writing = mr_config_load(&command->sequence) | 1u;
        mr_config_store(&command->sequence, writing);
        mr_config_fence();
        command->value = value;
        mr_config_store(&command->sequence, writing + 1);
        return;
    }
}

static void restore(mr_settings* settings, uint32_t key, unsigned type, const uint8_t* value, unsigned bytes) {
    if (key == mr_config_hash(ENDPOINT_KEY)) {
        if (type != EndpointType || bytes != EndpointBytes) return;
        settings->has_endpoint = 1;
        for (unsigned i = 0; i < 4; ++i) settings->endpoint.address[i] = value[i];
        settings->endpoint.port = (uint16_t)get16(value + 4);
    } else if (key == mr_config_hash(ROOM_KEY)) {
        // Room 0 joins nothing: a file that says so keeps the default.
        if (type != RoomType || bytes != WordBytes || !get32(value)) return;
        settings->has_room = 1;
        settings->room = get32(value);
    } else if (settings->config) {
        restore_value(settings->config, key, type, value, bytes);
    }
}

/* A damaged file leaves every default. */
static bool parse(mr_settings* settings, unsigned size) {
    const uint8_t* in = settings->record;
    if (size < HeaderBytes || size > MR_SETTINGS_BYTES || get32(in) != Magic || get32(in + 4) != size ||
        get32(in + 8) != fnv(2166136261u, in + HeaderBytes, size - HeaderBytes)) return false;
    for (unsigned at = HeaderBytes; at + EntryHeader <= size;) {
        const unsigned type = get16(in + at + 4), bytes = get16(in + at + 6);
        if (padded(bytes) > size - at - EntryHeader) break;
        restore(settings, get32(in + at), type, in + at + EntryHeader, bytes);
        at += EntryHeader + padded(bytes);
    }
    return true;
}

/* Changes whenever a saved value or the endpoint may have changed, and while
 * a command waits for the mod. */
static uint32_t generation(const mr_settings* settings, bool* pending) {
    uint32_t hash = 2166136261u;
    const mr_endpoint* endpoint = current_endpoint(settings);
    if (endpoint) hash = fnv(hash, (const uint8_t*)endpoint, sizeof(*endpoint));
    const uint32_t room = current_room(settings);
    hash = fnv(hash, (const uint8_t*)&room, sizeof(room));
    mr_config_bus* bus = settings->config;
    for (uint32_t i = 0; bus && i < bus->count && i < MR_CONFIG_CAPACITY; ++i) {
        mr_config_slot* slot = &bus->slots[i];
        if (!saved_slot(slot)) continue;
        const uint32_t words[3] = {mr_config_load(&slot->consumed_revision),
                                   mr_config_load(&slot->applied_sequence), option_changed(slot)};
        const uint32_t sequence = mr_config_load(&command_of(slot)->sequence);
        if (sequence && sequence != words[0]) *pending = true;
        hash = fnv(hash, (const uint8_t*)words, sizeof(words));
    }
    return hash;
}

void mr_settings_bind_link(mr_settings* settings, mr_link* link) {
    settings->link = link;
    give_link(settings);
}

void mr_settings_update(mr_settings* settings) {
    if (!settings->storage.read || !settings->name) return;
    if (!settings->loaded) {
        if (settings->retry_frames) {
            --settings->retry_frames;
            return;
        }
        const int size = settings->storage.read(settings->storage.context, settings->name,
                                                settings->record, MR_SETTINGS_BYTES);
        if (size == MR_STORAGE_UNAVAILABLE) {
            settings->retry_frames = RetryFrames;
            return;
        }
        settings->loaded = 1;
        if (size > 0 && parse(settings, (unsigned)size)) {
            settings->written_hash = get32(settings->record + 8);
            give_link(settings);
        } else {
            // A missing or damaged file is written once a value changes.
            build(settings);
            settings->written_hash = get32(settings->record + 8);
        }
        bool pending = false;
        settings->generation = generation(settings, &pending);
        return;
    }
    bool pending = false;
    const uint32_t now = generation(settings, &pending);
    settings->pending_frames = pending ? settings->pending_frames + (settings->pending_frames < PendingFrames) : 0;
    if (now != settings->generation || (pending && settings->pending_frames < PendingFrames)) {
        settings->generation = now;
        settings->quiet_frames = 0;
        return;
    }
    if (settings->quiet_frames == MR_SETTINGS_QUIET_FRAMES) return;
    if (++settings->quiet_frames < MR_SETTINGS_QUIET_FRAMES) return;
    const unsigned size = build(settings);
    const uint32_t hash = get32(settings->record + 8);
    if (hash == settings->written_hash) return;
    if (settings->storage.write && settings->storage.write(settings->storage.context, settings->name,
                                                           settings->record, size))
        settings->written_hash = hash;
}

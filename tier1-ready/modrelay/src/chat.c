#include <modrelay/chat.h>
#include <modrelay/nickname.h>

/* Copies the shown characters of UTF-8 text into out (capacity bytes,
 * terminator included), whole characters only. Malformed bytes are dropped
 * and characters that are not shown become spaces. Returns false when
 * nothing but spaces is left. */
static bool clean(const char* text, unsigned size, char* out, unsigned capacity) {
    unsigned used = 0;
    bool shown = false;
    for (unsigned i = 0; i < size && text[i];) {
        const uint8_t first = (uint8_t)text[i];
        const unsigned bytes = first < 0x80 ? 1 : first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
        if ((first >= 0x80 && first < 0xc2) || first > 0xf4 || bytes > size - i) {
            ++i;
            continue;
        }
        uint32_t code = first & (0xffu >> (bytes == 1 ? 1 : bytes + 1));
        for (unsigned j = 1; j < bytes; ++j) {
            const uint8_t next = (uint8_t)text[i + j];
            if ((next & 0xc0) != 0x80) {
                code = 0x110000;
                break;
            }
            code = (code << 6) | (next & 0x3f);
        }
        if (code > 0x10ffff || (bytes == 3 && code < 0x800) || (bytes == 4 && code < 0x10000) ||
            (code >= 0xd800 && code <= 0xdfff)) {
            ++i;
            continue;
        }
        if (!mr_profile_visible(code)) {
            if (used + 1 >= capacity) break;
            out[used++] = ' ';
        } else {
            if (used + bytes >= capacity) break;
            for (unsigned j = 0; j < bytes; ++j) out[used++] = text[i + j];
            shown |= code != ' ' && code != 0xa0 && code != 0x3000;
        }
        i += bytes;
    }
    out[used] = 0;
    return shown;
}

static unsigned length(const char* text, unsigned limit) {
    unsigned size = 0;
    while (size < limit && text[size]) ++size;
    return size;
}

bool mr_chat_init(mr_chat* chat, mr_config_bus* config) {
    if (!chat || !config || !mr_config_define(config, MR_CHAT_KEY, MR_CONFIG_BOOL, mr_config_bool(true)))
        return false;
    mr_config_store(&chat->magic[0], 0);
    chat->magic[1] = MR_CHAT_MAGIC_1;
    chat->abi = MR_CHAT_ABI;
    chat->bytes = sizeof(*chat);
    chat->mod_id = config->mod_id;
    // Found by the Hub once complete.
    mr_config_fence();
    mr_config_store(&chat->magic[0], MR_CONFIG_MAGIC_0);
    return true;
}

bool mr_chat_queue(mr_chat* chat, const char* text) {
    if (!chat || !text) return false;
    const uint32_t queued = mr_config_load(&chat->queued);
    if (queued - mr_config_load(&chat->sent) >= MR_CHAT_OUTBOX) return false;
    char* out = chat->outbox[queued % MR_CHAT_OUTBOX];
    if (!clean(text, length(text, MR_CHAT_TEXT * 4), out, MR_CHAT_TEXT)) return false;
    mr_config_fence();
    mr_config_store(&chat->queued, queued + 1);
    return true;
}

const char* mr_chat_next(const mr_chat* chat) {
    if (!chat) return 0;
    const uint32_t sent = mr_config_load(&chat->sent);
    if (sent == mr_config_load(&chat->queued)) return 0;
    mr_config_fence();
    return chat->outbox[sent % MR_CHAT_OUTBOX];
}

void mr_chat_sent(mr_chat* chat) {
    if (chat && mr_chat_next(chat)) mr_config_store(&chat->sent, mr_config_load(&chat->sent) + 1);
}

void mr_chat_add(mr_chat* chat, uint32_t peer, const char* name, const char* text, unsigned size) {
    char shown[MR_CHAT_TEXT], who[MR_CHAT_NAME];
    if (!chat || !text || !clean(text, size, shown, sizeof(shown))) return;
    if (!name || !clean(name, length(name, MR_CHAT_NAME * 4), who, sizeof(who))) who[0] = 0;
    const uint32_t number = mr_config_load(&chat->written) + 1;
    mr_chat_line* line = &chat->lines[(number - 1) % MR_CHAT_LINES];
    // Readers drop the line until its number is back.
    mr_config_store(&line->number, 0);
    mr_config_fence();
    line->peer = peer;
    for (unsigned i = 0; i < sizeof(who); ++i) line->name[i] = who[i];
    for (unsigned i = 0; i < sizeof(shown); ++i) line->text[i] = shown[i];
    mr_config_fence();
    mr_config_store(&line->number, number);
    mr_config_store(&chat->written, number);
}

void mr_chat_set_name(mr_chat* chat, uint32_t peer, const char* name, unsigned size) {
    if (!chat || !peer) return;
    mr_chat_name* entry = 0;
    for (unsigned i = 0; i < MR_BUS_PEERS && !entry; ++i)
        if (chat->names[i].peer == peer) entry = &chat->names[i];
    if (!name) {
        if (entry) entry->peer = 0;
        return;
    }
    for (unsigned i = 0; i < MR_BUS_PEERS && !entry; ++i)
        if (!chat->names[i].peer) entry = &chat->names[i];
    if (!entry) return;
    if (!clean(name, size, entry->name, MR_CHAT_NAME)) entry->name[0] = 0;
    entry->peer = peer;
}

const char* mr_chat_name_of(const mr_chat* chat, uint32_t peer) {
    for (unsigned i = 0; chat && peer && i < MR_BUS_PEERS; ++i)
        if (chat->names[i].peer == peer) return chat->names[i].name;
    return 0;
}

bool mr_chat_read(const mr_chat* chat, uint32_t number, mr_chat_line* out) {
    if (!chat || !number || !out) return false;
    const mr_chat_line* line = &chat->lines[(number - 1) % MR_CHAT_LINES];
    if (mr_config_load(&line->number) != number) return false;
    mr_config_fence();
    *out = *line;
    mr_config_fence();
    return mr_config_load(&line->number) == number;
}

#include <modrelay/remote.h>

bool mr_remote_init(mr_remote* remote, mr_config_bus* config) {
    if (!remote || !config || !mr_config_define(config, MR_REMOTE_KEY, MR_CONFIG_BOOL, mr_config_bool(true)))
        return false;
    mr_config_store(&remote->magic[0], 0);
    remote->magic[1] = MR_REMOTE_MAGIC_1;
    remote->abi = MR_REMOTE_ABI;
    remote->bytes = sizeof(*remote);
    remote->mod_id = config->mod_id;
    // Found by the Hub once complete.
    mr_config_fence();
    mr_config_store(&remote->magic[0], MR_CONFIG_MAGIC_0);
    return true;
}

bool mr_remote_alive(const mr_remote* remote, mr_remote_watch* watch) {
    if (!remote || !watch) return false;
    const uint32_t beat = mr_config_load(&remote->beat);
    if (beat != watch->beat) {
        watch->beat = beat;
        watch->frames = 0;
    } else if (watch->frames < MR_REMOTE_STALE_FRAMES) {
        ++watch->frames;
    }
    return beat && watch->frames < MR_REMOTE_STALE_FRAMES;
}

bool mr_remote_read(const mr_remote* remote, mr_remote_state* out) {
    if (!remote || !out) return false;
    const uint32_t before = mr_config_load(&remote->sequence);
    if (!before || (before & 1u)) return false;
    mr_config_fence();
    const unsigned char* from = (const unsigned char*)&remote->state;
    unsigned char* to = (unsigned char*)out;
    for (unsigned i = 0; i < sizeof(*out); ++i) to[i] = from[i];
    mr_config_fence();
    if (mr_config_load(&remote->sequence) != before) return false;
    // Texts end inside their fields, whatever the Hub wrote.
    out->address[MR_REMOTE_TEXT - 1] = out->lobby[MR_REMOTE_TEXT - 1] = 0;
    if (out->rooms > MR_REMOTE_ROOMS) out->rooms = MR_REMOTE_ROOMS;
    for (unsigned i = 0; i < MR_REMOTE_ROOMS; ++i) out->list[i].name[MR_REMOTE_NAME - 1] = 0;
    return true;
}

static uint32_t queue(mr_remote* remote, const mr_remote_command* command) {
    const uint32_t queued = mr_config_load(&remote->queued);
    if (queued - mr_config_load(&remote->taken) >= MR_REMOTE_COMMANDS) return 0;
    remote->commands[queued % MR_REMOTE_COMMANDS] = *command;
    mr_config_fence();
    mr_config_store(&remote->queued, queued + 1);
    return queued + 1;
}

uint32_t mr_remote_send(mr_remote* remote, uint32_t kind, uint32_t value, const char* text) {
    if (!remote || kind == MR_REMOTE_NONE || kind >= MR_REMOTE_COMMAND_LIMIT) return 0;
    mr_remote_command command = {kind, value, {0, 0}, {0}};
    for (unsigned i = 0; text && i < MR_REMOTE_TEXT - 1 && text[i]; ++i) command.text[i] = text[i];
    return queue(remote, &command);
}

uint32_t mr_remote_join(mr_remote* remote, const uint32_t lobby[2]) {
    if (!remote || !lobby || !(lobby[0] | lobby[1])) return 0;
    mr_remote_command command = {MR_REMOTE_JOIN, 0, {lobby[0], lobby[1]}, {0}};
    return queue(remote, &command);
}

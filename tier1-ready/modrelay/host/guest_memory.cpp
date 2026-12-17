#include "guest_memory.hpp"
#include <modrelay/profile.h>
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#else
#include "process_linux.hpp"
#include <fcntl.h>
#include <unistd.h>
#endif
#include <algorithm>
#include <array>
#include <cstring>
#include <unordered_map>

namespace modrelay::host {
namespace {
struct ConfigHeader {
    uint32_t magic[2], abi, bytes, count, mod_id, reserved[2];
};
static_assert(sizeof(ConfigHeader) == offsetof(mr_config_bus, slots));

#ifdef _WIN32
bool read_bytes(uintptr_t address, void* bytes, size_t size) {
    SIZE_T count = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
                             bytes, size, &count) && count == size;
}
bool write_bytes(uintptr_t address, const void* bytes, size_t size) {
    SIZE_T count = 0;
    return WriteProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(address),
                              bytes, size, &count) && count == size;
}
#else
bool read_bytes(uintptr_t address,void* bytes,size_t size) {
    return linux_read(address,bytes,size);
}
bool write_bytes(uintptr_t address,const void* bytes,size_t size) {
    return linux_write(address,bytes,size);
}
#endif

// The leading fields of mr_chat, up to its counters.
struct ChatHeader {
    uint32_t magic[2], abi, bytes, mod_id;
};

bool valid(const ChatHeader& header) {
    return header.magic[0] == MR_CONFIG_MAGIC_0 && header.magic[1] == MR_CHAT_MAGIC_1 &&
        header.abi == MR_CHAT_ABI && header.bytes == sizeof(mr_chat) && header.mod_id;
}
// Same leading fields in mr_remote.
bool valid_remote(const ChatHeader& header) {
    return header.magic[0] == MR_CONFIG_MAGIC_0 && header.magic[1] == MR_REMOTE_MAGIC_1 &&
        header.abi == MR_REMOTE_ABI && header.bytes == sizeof(mr_remote) && header.mod_id;
}

// At most size bytes of UTF-8 text, cut before a partial character.
std::string_view fit(std::string_view text, size_t size) {
    if (text.size() <= size) return text;
    while (size && (static_cast<uint8_t>(text[size]) & 0xc0) == 0x80) --size;
    return text.substr(0, size);
}

bool valid(const ConfigHeader& header) {
    return header.magic[0] == MR_CONFIG_MAGIC_0 && header.magic[1] == MR_CONFIG_MAGIC_1 &&
        header.abi == MR_CONFIG_ABI && header.bytes == sizeof(mr_config_bus) &&
        header.count <= MR_CONFIG_CAPACITY && header.mod_id &&
        !header.reserved[0] && !header.reserved[1];
}
#ifdef _WIN32
bool writable(DWORD protection) {
    if (protection & PAGE_GUARD) return false;
    const auto access = protection & 0xff;
    return access == PAGE_READWRITE || access == PAGE_WRITECOPY ||
        access == PAGE_EXECUTE_READWRITE || access == PAGE_EXECUTE_WRITECOPY;
}
#endif
uint64_t slot_id(uint32_t key, uint32_t type) {
    return (static_cast<uint64_t>(key) << 32) | type;
}
Locations::ConfigSlot* config_slot(const Locations& location, uint32_t key, mr_config_type type) {
    if (!location.config_slots) return nullptr;
    const auto found = location.config_slots->find(slot_id(key, type));
    return found == location.config_slots->end() ? nullptr : &found->second;
}
bool cache_config(Locations& location) {
    ConfigHeader header{};
    if (!read_bytes(location.configuration, &header, sizeof(header)) || !valid(header) ||
        header.mod_id != location.layout.mod_id) return false;
    std::array<mr_config_slot, MR_CONFIG_CAPACITY> slots{};
    const auto start = location.configuration + sizeof(header);
    if (!read_bytes(start, slots.data(), header.count * sizeof(mr_config_slot))) return false;
    auto index = std::make_shared<std::unordered_map<uint64_t, Locations::ConfigSlot>>();
    for (uint32_t i = 0; i < header.count; ++i) {
        const auto slot = start + i * sizeof(mr_config_slot);
        const auto command = location.configuration + offsetof(mr_config_bus, commands) +
            i * sizeof(mr_config_command);
        if (slots[i].command_delta && slots[i].command_delta != command - slot) return false;
        index->emplace(slot_id(slots[i].key, slots[i].type),
            Locations::ConfigSlot{slot, slots[i].command_delta ? command : 0, 0});
    }
    location.config_slots = std::move(index);
    return true;
}
}

std::optional<Locations> GuestMemory::find(uint32_t mod_id, const std::atomic<bool>& cancel,
                                           bool include_rejected) const {
    // Exclude this scan's own buffer by allocating it before enumerating.
    constexpr size_t chunk_size = 1024 * 1024;
    std::vector<uint8_t> buffer(chunk_size);
    const auto buffer_address = reinterpret_cast<uintptr_t>(buffer.data());
    const auto scanner_stack = reinterpret_cast<uintptr_t>(&buffer_address);
    std::unordered_map<uint32_t, std::unordered_map<uint32_t, Locations>> messages;
    std::unordered_map<uint32_t, uintptr_t> configurations;
    std::unordered_map<uint32_t, std::shared_ptr<const std::string>> profiles;
    std::unordered_map<uint32_t, uintptr_t> chats, remotes;
    std::optional<Locations> rejected;
    auto complete = [&](Locations& found, uint32_t id) -> std::optional<Locations> {
        if (!found.messages || !configurations.contains(id) || !profiles.contains(id)) return std::nullopt;
        if ((found.found_mask & mr_bus_aux_mask(&found.layout)) != mr_bus_aux_mask(&found.layout))
            return std::nullopt;
        found.configuration = configurations.at(id);
        found.profile = profiles.at(id);
        if (!cache_config(found)) return std::nullopt;
        // A mod with a chat says so in its bus; wait for the block too.
        if (config_slot(found, mr_config_hash(MR_CHAT_KEY), MR_CONFIG_BOOL)) {
            if (!chats.contains(id)) return std::nullopt;
            found.chat = chats.at(id);
        }
        if (config_slot(found, mr_config_hash(MR_REMOTE_KEY), MR_CONFIG_BOOL)) {
            if (!remotes.contains(id)) return std::nullopt;
            found.remote = remotes.at(id);
        }
        return found;
    };
#ifdef _WIN32
    SYSTEM_INFO system{};
    GetSystemInfo(&system);
    const size_t page = system.dwPageSize;
    std::vector<PSAPI_WORKING_SET_EX_INFORMATION> working_set(chunk_size / page + 1);
    struct ScanPriority {
        int previous = GetThreadPriority(GetCurrentThread());
        ScanPriority() { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); }
        ~ScanPriority() {
            if (previous != THREAD_PRIORITY_ERROR_RETURN) SetThreadPriority(GetCurrentThread(), previous);
        }
    } priority;

#else
    const size_t page=static_cast<size_t>(sysconf(_SC_PAGESIZE));
#endif
    auto search_range = [&](uintptr_t start, uintptr_t end, uintptr_t region_end, bool can_write)
            -> std::optional<Locations> {
        while (start < end && !cancel) {
            const auto bytes = std::min<size_t>(buffer.size(), end - start);
            if (bytes < 8) break;
            if (read_bytes(start, buffer.data(), bytes)) {
                const auto* stop = buffer.data() + bytes - 7;
                const auto* next = buffer.data();
                while (next < stop) {
                    const auto* hit = static_cast<const uint8_t*>(
                        std::memchr(next, MR_BUS_MAGIC_0 & 0xff, stop - next));
                    if (!hit) break;
                    next = hit + 1;
                    const auto address = start + (hit - buffer.data());
                    if (address & 3) continue;
                    uint32_t magic[2];
                    std::memcpy(magic, hit, sizeof(magic));
                    if (magic[0] != MR_BUS_MAGIC_0) continue;
                    if (can_write && magic[1] == MR_BUS_MAGIC_1) {
                        mr_memory_bus bus{};
                        if (!read_bytes(address, &bus, sizeof(bus)) || !mr_bus_valid(&bus) ||
                            (mod_id && bus.mod_id != mod_id) || bus.bytes > region_end - address) continue;
                        auto& found = messages[bus.mod_id][bus.protocol];
                        const auto lane = mr_bus_lane(&bus);
                        found.channels[lane] = {address, bus.capacity,
                            bus.bytes == MR_BUS_BUFFERED_BYTES(bus.capacity)};
                        found.found_mask |= 1u << lane;
                        if (!lane) {
                            found.messages = address;
                            found.layout = bus;
                            found.layout.magic[0] = found.layout.magic[1] = 0;
                        }
                        if (auto result = complete(found, bus.mod_id)) return result;
                    } else if (magic[1] == MR_PROFILE_MAGIC_1) {
                        mr_profile_header header{};
                        if (!read_bytes(address, &header, sizeof(header)) || header.abi != MR_PROFILE_ABI ||
                            !header.mod_id || (mod_id && mod_id != header.mod_id) || header.json_bytes < 3 ||
                            header.json_bytes > MR_PROFILE_LIMIT || profiles.contains(header.mod_id)) continue;
                        auto json = std::make_shared<std::string>(header.json_bytes, '\0');
                        if (!read_bytes(address + sizeof(header), json->data(), json->size()) ||
                            json->back() != '\0' || json->find('\0') != json->size() - 1 ||
                            json->front() != '{' || (*json)[json->size() - 2] != '}') continue;
                        json->pop_back();
                        profiles.emplace(header.mod_id, std::move(json));
                        if (auto found = messages.find(header.mod_id); found != messages.end())
                            for (auto& entry : found->second)
                                if (auto result = complete(entry.second, header.mod_id)) return result;
                    } else if (can_write && magic[1] == MR_CHAT_MAGIC_1) {
                        ChatHeader chat{};
                        if (!read_bytes(address, &chat, sizeof(chat)) || !valid(chat) ||
                            (mod_id && chat.mod_id != mod_id) || chat.bytes > region_end - address) continue;
                        chats[chat.mod_id] = address;
                        if (auto found = messages.find(chat.mod_id); found != messages.end())
                            for (auto& entry : found->second)
                                if (auto result = complete(entry.second, chat.mod_id)) return result;
                    } else if (can_write && magic[1] == MR_REMOTE_MAGIC_1) {
                        ChatHeader remote{};
                        if (!read_bytes(address, &remote, sizeof(remote)) || !valid_remote(remote) ||
                            (mod_id && remote.mod_id != mod_id) || remote.bytes > region_end - address) continue;
                        remotes[remote.mod_id] = address;
                        if (auto found = messages.find(remote.mod_id); found != messages.end())
                            for (auto& entry : found->second)
                                if (auto result = complete(entry.second, remote.mod_id)) return result;
                    } else if (can_write && magic[1] == MR_CONFIG_MAGIC_1) {
                        ConfigHeader config{};
                        if (!read_bytes(address, &config, sizeof(config)) || !valid(config) ||
                            (mod_id && config.mod_id != mod_id) || config.bytes > region_end - address) continue;
                        configurations[config.mod_id] = address;
                        if (include_rejected) {
                            Locations candidate{};
                            candidate.configuration = address;
                            candidate.layout.mod_id = config.mod_id;
                            mr_config_value compatible{};
                            if (cache_config(candidate) && applied(candidate, mr_config_hash(MR_GAME_COMPATIBLE_KEY),
                                    MR_CONFIG_BOOL, compatible) && !compatible.boolean)
                                rejected = std::move(candidate);
                        }
                        if (auto found = messages.find(config.mod_id); found != messages.end())
                            for (auto& entry : found->second)
                                if (auto result = complete(entry.second, config.mod_id)) return result;
                    }
                }
            }
            if (start + bytes == end) break;
            start += bytes - 4;
        }
        return std::nullopt;
    };
    bool residency_available = true;
    auto pass = [&](bool resident_only) -> std::optional<Locations> {
#ifdef _WIN32
        uintptr_t cursor = 0;
        MEMORY_BASIC_INFORMATION region{};
        while (!cancel && VirtualQuery(reinterpret_cast<void*>(cursor), &region, sizeof(region))) {
            const auto base = reinterpret_cast<uintptr_t>(region.BaseAddress);
            const auto end = base + region.RegionSize;
            if (end <= cursor) break;
            cursor = end;
            const bool can_write = writable(region.Protect);
            const bool read_only = !(region.Protect & PAGE_GUARD) &&
                ((region.Protect & 0xff) == PAGE_READONLY || (region.Protect & 0xff) == PAGE_EXECUTE_READ);
            if (region.State != MEM_COMMIT || region.Type == MEM_IMAGE ||
                (!can_write && !read_only) || (base <= buffer_address && buffer_address < end) ||
                (base <= scanner_stack && scanner_stack < end)) continue;
            if (!resident_only) {
                if (auto found = search_range(base, end, end, can_write)) return found;
                continue;
            }
            for (auto at = base; at < end && !cancel; at += chunk_size) {
                const auto pages = (std::min<size_t>(chunk_size, end - at) + page - 1) / page;
                for (size_t i = 0; i < pages; ++i) {
                    working_set[i] = {};
                    working_set[i].VirtualAddress = reinterpret_cast<void*>(at + i * page);
                }
                if (!K32QueryWorkingSetEx(GetCurrentProcess(), working_set.data(),
                        static_cast<DWORD>(pages * sizeof(working_set[0])))) {
                    residency_available = false;
                    return std::nullopt;
                }
                for (size_t i = 0; i < pages && !cancel;) {
                    if (!working_set[i].VirtualAttributes.Valid) { ++i; continue; }
                    const auto first = i++;
                    while (i < pages && working_set[i].VirtualAttributes.Valid) ++i;
                    const auto from = at + first * page;
                    const auto to = std::min(end, at + i * page + 4);
                    if (auto found = search_range(from, to, end, can_write)) return found;
                }
            }
        }
#else
        const bool self=guest_process()==static_cast<uint32_t>(getpid());
        const int map=resident_only?open(("/proc/"+std::to_string(guest_process())+"/pagemap").c_str(),O_RDONLY|O_CLOEXEC):-1;
        if(resident_only && map<0){residency_available=false;return std::nullopt;}
        struct File{int fd;~File(){if(fd>=0)close(fd);}} file{map};
        std::vector<uint64_t> entries(chunk_size/page+1);
        for(const auto& region:linux_regions()){
            const auto base=region.start,end=region.end;
            if(cancel)break;
            if(self && ((base<=buffer_address && buffer_address<end) ||
                        (base<=scanner_stack && scanner_stack<end)))continue;
            if(!resident_only){
                if(auto found=search_range(base,end,end,region.writable))return found;
                continue;
            }
            for(auto at=base;at<end && !cancel;at+=chunk_size){
                const auto pages=(std::min<size_t>(chunk_size,end-at)+page-1)/page;
                const auto bytes=pages*sizeof(uint64_t);
                if(pread(map,entries.data(),bytes,static_cast<off_t>((at/page)*8))!=static_cast<ssize_t>(bytes)){
                    residency_available=false;return std::nullopt;
                }
                for(size_t i=0;i<pages && !cancel;){
                    if(!(entries[i]&(uint64_t(1)<<63))){++i;continue;}
                    const auto first=i++;
                    while(i<pages && (entries[i]&(uint64_t(1)<<63)))++i;
                    if(auto found=search_range(at+first*page,std::min(end,at+i*page+4),end,region.writable))return found;
                }
            }
        }
#endif
        return std::nullopt;
    };
    if (auto found = pass(true); found && !cancel) return found;
    // A cold immutable profile may require the fallback once a live header
    // is known. During boot, avoid paging in the emulator's whole allocation.
    bool incomplete = rejected && !profiles.contains(rejected->layout.mod_id);
    for (const auto& [id, candidates] : messages)
        if (configurations.contains(id)) incomplete = true;
    if (!cancel && (!residency_available || incomplete))
        if (auto found = pass(false); found && !cancel) return found;
    if (cancel) return std::nullopt;
    if (rejected && profiles.contains(rejected->layout.mod_id))
        rejected->profile = profiles.at(rejected->layout.mod_id);
    return rejected;
}

bool GuestMemory::attached(const Locations& locations) const {
    mr_memory_bus bus{};
    ConfigHeader config{};
    if (!locations.messages)
        return read_bytes(locations.configuration, &config, sizeof(config)) && valid(config) &&
            config.mod_id == locations.layout.mod_id;
    return read_bytes(locations.messages, &bus, sizeof(bus)) && mr_bus_valid(&bus) &&
        bus.abi == locations.layout.abi && bus.bytes == locations.layout.bytes &&
        bus.mod_id == locations.layout.mod_id && bus.protocol == locations.layout.protocol &&
        bus.capacity == locations.layout.capacity && bus.reserved == locations.layout.reserved &&
        read_bytes(locations.configuration, &config, sizeof(config)) && valid(config) &&
        config.mod_id == bus.mod_id;
}

uint32_t GuestMemory::sequence(const Locations& locations) const {
    mr_mailbox slot{};
    if (!locations.messages || !read_bytes(locations.messages + sizeof(mr_memory_bus), &slot, sizeof(slot)) ||
        (slot.sequence & 1u) || slot.peer || !slot.size || slot.size > locations.layout.capacity ||
        !slot.kind || slot.kind > MR_BUS_KIND_LIMIT) return 0;
    return slot.sequence;
}

bool GuestMemory::read(const Locations& locations, uint32_t after, Frame& result, unsigned lane) const {
    if (lane >= MR_BUS_LANES || !locations.channels[lane].address) return false;
    const auto channel = locations.channels[lane];
    const auto address = channel.address + sizeof(mr_memory_bus);
    mr_mailbox slot{};
    if (!read_bytes(address, &slot, sizeof(slot)) || !slot.sequence || (slot.sequence & 1u) ||
        slot.sequence == after || !slot.kind || slot.peer || !slot.size ||
        slot.kind > MR_BUS_KIND_LIMIT || slot.size > channel.capacity) return false;
    result.bytes.resize(slot.size);
    uint32_t end = 0;
    if (!read_bytes(address + sizeof(slot), result.bytes.data(), result.bytes.size()) ||
        !read_bytes(address, &end, sizeof(end)) || end != slot.sequence) return false;
    result.message = {slot.sequence, slot.size, slot.peer, slot.kind};
    return true;
}

bool GuestMemory::write(const Locations& locations, unsigned peer_slot, uint32_t peer,
                        uint32_t kind, std::span<const uint8_t> payload, unsigned lane) const {
    if (lane >= MR_BUS_LANES || peer_slot >= MR_BUS_PEERS) return false;
    const auto channel = locations.channels[lane];
    if (!channel.address || payload.size() > channel.capacity ||
        (!payload.empty() && (!peer || !kind || kind > MR_BUS_KIND_LIMIT))) return false;
    const auto address = channel.address + mr_bus_offset(channel.capacity, peer_slot + 1);
    uint32_t previous = 0;
    if (!read_bytes(address, &previous, sizeof(previous))) return false;
    const uint32_t next = mr_bus_next(previous);
    const mr_mailbox slot{next - 1, static_cast<uint32_t>(payload.size()), peer, kind};
    const auto publish = [&](uintptr_t target) {
        return write_bytes(target, &slot.sequence, sizeof(slot.sequence)) &&
            write_bytes(target + sizeof(slot.sequence), &slot.size, sizeof(slot) - sizeof(slot.sequence)) &&
            (payload.empty() || write_bytes(target + sizeof(slot), payload.data(), payload.size())) &&
            write_bytes(target, &next, sizeof(next));
    };
    if (channel.buffered && !publish(channel.address + mr_bus_history_offset(channel.capacity, peer_slot, next)))
        return false;
    return publish(address);
}

bool GuestMemory::request(const Locations& locations, uint32_t key, mr_config_type type,
                          const mr_config_value& value) const {
    if (!mr_config_valid(type, &value)) return false;
    auto* target = config_slot(locations, key, type);
    mr_config_slot slot{};
    if (!target || !target->command || !read_bytes(target->readback, &slot, sizeof(slot)) ||
        slot.key != key || slot.type != static_cast<uint32_t>(type) ||
        slot.command_delta != target->command - target->readback ||
        (target->pending && target->pending != slot.consumed_revision)) return false;
    const auto sequence = mr_bus_next(slot.consumed_revision);
    const auto writing = sequence - 1;
    if (!write_bytes(target->command, &writing, sizeof(writing)) ||
        !write_bytes(target->command + offsetof(mr_config_command, value), &value, sizeof(value)) ||
        !write_bytes(target->command, &sequence, sizeof(sequence))) return false;
    target->pending = sequence;
    return true;
}

bool GuestMemory::chat_take(const Locations& locations, std::string& text) const {
    uint32_t counters[2]{};   // queued, sent
    const auto base = locations.chat;
    if (!base || !read_bytes(base + offsetof(mr_chat, queued), counters, sizeof(counters)) ||
        counters[0] == counters[1] || counters[0] - counters[1] > MR_CHAT_OUTBOX) return false;
    std::array<char, MR_CHAT_TEXT> message{};
    if (!read_bytes(base + offsetof(mr_chat, outbox) + (counters[1] % MR_CHAT_OUTBOX) * MR_CHAT_TEXT,
                    message.data(), message.size())) return false;
    // Read before it is given back to the game.
    const uint32_t sent = counters[1] + 1;
    if (!write_bytes(base + offsetof(mr_chat, sent), &sent, sizeof(sent))) return false;
    message.back() = 0;
    text = message.data();
    return true;
}

bool GuestMemory::chat_add(const Locations& locations, uint32_t peer, std::string_view name,
                           std::string_view text) const {
    const auto base = locations.chat;
    uint32_t written = 0;
    if (!base || text.empty() || !read_bytes(base + offsetof(mr_chat, written), &written, sizeof(written)))
        return false;
    mr_chat_line line{};
    line.peer = peer;
    const auto shown_name = fit(name, MR_CHAT_NAME - 1), shown_text = fit(text, MR_CHAT_TEXT - 1);
    std::memcpy(line.name, shown_name.data(), shown_name.size());
    std::memcpy(line.text, shown_text.data(), shown_text.size());
    const uint32_t number = written + 1;
    const auto at = base + offsetof(mr_chat, lines) + ((number - 1) % MR_CHAT_LINES) * sizeof(mr_chat_line);
    const uint32_t writing = 0;
    // The game drops the line while its number is 0.
    return write_bytes(at, &writing, sizeof(writing)) &&
        write_bytes(at + sizeof(uint32_t), reinterpret_cast<const uint8_t*>(&line) + sizeof(uint32_t),
                    sizeof(line) - sizeof(uint32_t)) &&
        write_bytes(at, &number, sizeof(number)) &&
        write_bytes(base + offsetof(mr_chat, written), &number, sizeof(number));
}

bool GuestMemory::remote_take(const Locations& locations, mr_remote_command& command, uint32_t& number) const {
    uint32_t counters[2]{};   // queued, taken
    const auto base = locations.remote;
    if (!base || !read_bytes(base + offsetof(mr_remote, queued), counters, sizeof(counters)) ||
        counters[0] == counters[1] || counters[0] - counters[1] > MR_REMOTE_COMMANDS) return false;
    if (!read_bytes(base + offsetof(mr_remote, commands) + (counters[1] % MR_REMOTE_COMMANDS) * sizeof(command),
                    &command, sizeof(command))) return false;
    // Read before it is given back to the game.
    const uint32_t taken = counters[1] + 1;
    if (!write_bytes(base + offsetof(mr_remote, taken), &taken, sizeof(taken))) return false;
    command.text[MR_REMOTE_TEXT - 1] = 0;
    number = taken;
    return true;
}

bool GuestMemory::remote_publish(const Locations& locations, const mr_remote_state& state) const {
    const auto base = locations.remote;
    uint32_t counters[2]{};   // beat, sequence
    if (!base || !read_bytes(base + offsetof(mr_remote, beat), counters, sizeof(counters))) return false;
    // Readers drop the state while its sequence is odd; 0 is never published.
    const uint32_t writing = counters[1] | 1u, written = writing + 1 ? writing + 1 : 2;
    const uint32_t beat = counters[0] + 1 ? counters[0] + 1 : 1;
    return write_bytes(base + offsetof(mr_remote, sequence), &writing, sizeof(writing)) &&
        write_bytes(base + offsetof(mr_remote, state), &state, sizeof(state)) &&
        write_bytes(base + offsetof(mr_remote, sequence), &written, sizeof(written)) &&
        write_bytes(base + offsetof(mr_remote, beat), &beat, sizeof(beat));
}

bool GuestMemory::applied(const Locations& locations, uint32_t key, mr_config_type type,
                          mr_config_value& result) const {
    const auto* target = config_slot(locations, key, type);
    const auto address = target ? target->readback : 0;
    mr_config_slot slot{};
    uint32_t sequence = 0;
    if (!address || !read_bytes(address, &slot, sizeof(slot)) || (slot.applied_sequence & 1u) ||
        slot.key != key || slot.type != static_cast<uint32_t>(type) ||
        !read_bytes(address + offsetof(mr_config_slot, applied_sequence), &sequence, sizeof(sequence)) ||
        slot.applied_sequence != sequence || !mr_config_valid(type, &slot.applied)) return false;
    result = slot.applied;
    return true;
}
}

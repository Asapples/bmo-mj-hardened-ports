#include "guest_memory.hpp"
#include <modrelay/profile.h>
#include <cstring>
#include <chrono>
#include "platform_memory.hpp"
#include <algorithm>
#include <array>
#include <cstdio>

int main() {
    constexpr uint32_t capacity = 128;
    constexpr size_t bytes = sizeof(mr_config_bus) + MR_BUS_BUFFERED_BYTES(capacity) + MR_BUS_BYTES(capacity);
    constexpr size_t cold_bytes = 512u * 1024 * 1024;
    void* cold = VirtualAlloc(nullptr, cold_bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!cold) return 1;
    using Clock = std::chrono::steady_clock;
    const auto started = Clock::now();
    const auto expected_id = mr_config_hash("modrelay-test");
    modrelay::host::GuestMemory guest;
    std::atomic<bool> cancelled{false};
    if (guest.find(expected_id, cancelled)) return 13;
    const auto empty_ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-started).count();
    cancelled = true;
    if (guest.find(expected_id, cancelled)) return 14;
    cancelled = false;
    const auto published = Clock::now();
    auto* storage = static_cast<uint8_t*>(VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    auto* profile_memory = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!storage || !profile_memory) return 1;
    const int result = [&] {
        const auto id = "modrelay-test";
        constexpr char json[] = R"({"schema":1,"id":"modrelay-test"})";
        auto* profile = reinterpret_cast<mr_profile_header*>(profile_memory);
        *profile = {{MR_PROFILE_MAGIC_0, MR_PROFILE_MAGIC_1}, MR_PROFILE_ABI,
                    mr_config_hash(id), sizeof(json)};
        std::memcpy(profile + 1, json, sizeof(json));
        DWORD protection{};
        if (!VirtualProtect(profile_memory, 4096, PAGE_READONLY, &protection)) return 11;
        auto* bus = reinterpret_cast<mr_memory_bus*>(storage);
        auto* aux = reinterpret_cast<mr_memory_bus*>(storage + MR_BUS_BUFFERED_BYTES(capacity));
        auto* config = reinterpret_cast<mr_config_bus*>(storage + MR_BUS_BUFFERED_BYTES(capacity) + MR_BUS_BYTES(capacity));
        mr_config_init(config, id);
        auto* slot = mr_config_define(config, "test.toggle", MR_CONFIG_BOOL, mr_config_bool(false));
        auto* compatible = mr_config_define(config, MR_GAME_COMPATIBLE_KEY, MR_CONFIG_BOOL, mr_config_bool(false));
        if (!slot || !compatible) return 2;
        mr_config_seal(config);
        modrelay::host::GuestMemory guest;
        const std::atomic<bool> cancel{false};
        const auto rejected = guest.find(mr_config_hash(id), cancel, true);
        mr_config_value rejected_value{};
        if (!rejected || rejected->messages || !guest.attached(*rejected) ||
            !guest.applied(*rejected, mr_config_hash(MR_GAME_COMPATIBLE_KEY), MR_CONFIG_BOOL, rejected_value) ||
            rejected_value.boolean || guest.find(mr_config_hash(id), cancel)) return 9;
        mr_config_publish(compatible, mr_config_bool(true));
        if (!mr_bus_init_channel(bus, MR_BUS_BUFFERED_BYTES(capacity), id, 1, capacity, 0, 1 << 3) ||
            guest.find(mr_config_hash(id), cancel) ||
            !mr_bus_init_channel(aux, MR_BUS_BYTES(capacity), id, 1, capacity, 3, 0)) return 2;
        const auto location = guest.find(mr_config_hash(id), cancel);
        if (!location || !guest.attached(*location) || !location->profile || *location->profile != json) return 3;

        const std::array<uint8_t, 5> payload{0, 255, 17, 0, 128};
        modrelay::host::Frame frame;
        if (!mr_bus_write(bus, 0, 0, 3, payload.data(), payload.size()) ||
            !guest.read(*location, 0, frame) || frame.message.kind != 3 ||
            !std::ranges::equal(frame.bytes, payload) || guest.read(*location, frame.message.sequence, frame))
            return 4;
        mr_message received{};
        std::array<uint8_t, capacity> input{};
        if (!guest.write(*location, 1, 22, 9, payload) ||
            !mr_bus_read(bus, 2, 0, &received, input.data(), input.size()) ||
            received.peer != 22 || received.kind != 9 || received.size != payload.size() ||
            !std::ranges::equal(std::span(input).first(received.size), payload)) return 5;
        const uint32_t previous = received.sequence;
        if (!guest.write(*location, 1, 22, 10, payload)) return 18;
        const auto* history = reinterpret_cast<const mr_mailbox*>(
            storage + mr_bus_history_offset(capacity, 1, previous));
        if (history->sequence != previous || history->kind != 9 ||
            std::memcmp(history + 1, payload.data(), payload.size())) return 19;
        if (!guest.write(*location, 1, 33, 2, payload, 3) ||
            !mr_bus_read(aux, 2, 0, &received, input.data(), input.size()) ||
            received.peer != 33 || received.kind != 2) return 10;
        if (!guest.write(*location, 1, 0, 0, {}) ||
            !mr_bus_read(bus, 2, previous, &received, input.data(), input.size()) || received.size) return 6;

        const auto key = mr_config_hash("test.toggle");
        mr_config_value value{};
        if (!guest.request(*location, key, MR_CONFIG_BOOL, mr_config_bool(true)) ||
            guest.request(*location, key, MR_CONFIG_BOOL, mr_config_bool(false)) ||
            !mr_config_take(slot, &value) || value.boolean != 1) return 7;
        if (slot->applied.boolean || config->commands[0].sequence != slot->consumed_revision) return 12;
        mr_config_publish(slot, value);
        if (!guest.applied(*location, key, MR_CONFIG_BOOL, value) || value.boolean != 1) return 8;
        mr_config_store(&bus->magic[0], 0);
        if (guest.attached(*location)) return 15;
        if (!mr_bus_init_channel(bus, MR_BUS_BYTES(capacity), id, 1, capacity, 0, 1 << 3)) return 16;
        const auto restarted = guest.find(mr_config_hash(id), cancel);
        if (!restarted || !guest.attached(*restarted)) return 17;
        return 0;
    }();
    // A mod with a chat: found once its block is, then read and written.
    const int chat_result = result ? result : [&] {
        const auto id = "modrelay-chat-test";
        constexpr char json[] = R"({"schema":1,"id":"modrelay-chat-test"})";
        constexpr size_t chat_bytes = MR_BUS_BYTES(capacity) + sizeof(mr_config_bus) + sizeof(mr_chat) + 4096;
        auto* memory = static_cast<uint8_t*>(VirtualAlloc(nullptr, chat_bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        if (!memory) return 20;
        auto* profile = reinterpret_cast<mr_profile_header*>(memory);
        *profile = {{MR_PROFILE_MAGIC_0, MR_PROFILE_MAGIC_1}, MR_PROFILE_ABI, mr_config_hash(id), sizeof(json)};
        std::memcpy(profile + 1, json, sizeof(json));
        auto* bus = reinterpret_cast<mr_memory_bus*>(memory + 4096);
        auto* config = reinterpret_cast<mr_config_bus*>(memory + 4096 + MR_BUS_BYTES(capacity));
        auto* chat = reinterpret_cast<mr_chat*>(memory + 4096 + MR_BUS_BYTES(capacity) + sizeof(mr_config_bus));
        mr_config_init(config, id);
        auto* compatible = mr_config_define(config, MR_GAME_COMPATIBLE_KEY, MR_CONFIG_BOOL, mr_config_bool(true));
        if (!compatible || !mr_chat_init(chat, config) || !mr_bus_init_channel(bus, MR_BUS_BYTES(capacity), id, 1, capacity, 0, 0))
            return 21;
        mr_config_seal(config);
        // The block stays hidden for now: the Hub must wait for it.
        mr_config_store(&chat->magic[0], 0);
        modrelay::host::GuestMemory guest;
        const std::atomic<bool> cancel{false};
        if (guest.find(mr_config_hash(id), cancel)) return 22;
        mr_config_store(&chat->magic[0], MR_CONFIG_MAGIC_0);
        const auto location = guest.find(mr_config_hash(id), cancel);
        if (!location || location->chat != reinterpret_cast<uintptr_t>(chat)) return 23;
        std::string text;
        if (guest.chat_take(*location, text) || !mr_chat_queue(chat, "Bonjour") ||
            !guest.chat_take(*location, text) || text != "Bonjour" || mr_chat_next(chat)) return 24;
        mr_chat_line line{};
        const std::string long_text(MR_CHAT_TEXT + 10, 'x');
        if (!guest.chat_add(*location, 4, "Alice", "Salut") || !guest.chat_add(*location, 0, "Robin", long_text) ||
            mr_chat_written(chat) != 2 || !mr_chat_read(chat, 1, &line) || line.peer != 4 ||
            std::strcmp(line.name, "Alice") || std::strcmp(line.text, "Salut") ||
            !mr_chat_read(chat, 2, &line) || std::strlen(line.text) != MR_CHAT_TEXT - 1) return 25;
        VirtualFree(memory, 0, MEM_RELEASE);
        return 0;
    }();
    const auto active_ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-published).count();
    std::printf("Scan with 512 MiB cold: before launch %lld ms; fixture publish/read/cancel checks %lld ms\n",
                static_cast<long long>(empty_ms), static_cast<long long>(active_ms));
    VirtualFree(cold, 0, MEM_RELEASE);
    VirtualFree(storage, 0, MEM_RELEASE);
    VirtualFree(profile_memory, 0, MEM_RELEASE);
    if (chat_result) std::fprintf(stderr, "Guest memory test failed at check %d\n", chat_result);
    return chat_result;
}

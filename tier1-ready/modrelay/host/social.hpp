#pragma once
#include <modrelay/nickname.h>
#include <modrelay/relay_protocol.h>
#include <cstdint>
#include <chrono>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace modrelay::host {
constexpr uint32_t profile_packet = MR_RELAY_PROFILE_KIND;
constexpr uint32_t chat_packet = MR_RELAY_CHAT_KIND;
constexpr size_t nickname_limit = 47;
constexpr size_t chat_limit = 512;
std::string display_nickname(std::string_view);

struct ChatLine {
    uint64_t id{};
    uint32_t peer{};
    std::string name, text;
    std::chrono::system_clock::time_point at;
};
struct SocialView {
    std::map<uint32_t, std::string> members;
    std::deque<ChatLine> lines;
};
class Social {
public:
    bool set_name(std::string_view);
    void set_system_name(std::string_view);
    void set_steam_name(std::string_view);
    std::string name() const;
    bool enqueue(std::string_view);
    std::string next();
    void sent(const std::string&);
    void arrived(uint32_t peer);
    void left(uint32_t peer);
    void profile(uint32_t peer, std::string_view name);
    void receive(uint32_t peer, std::string_view text);
    void clear();
    SocialView view() const;
    // Lines added after the one numbered id.
    std::vector<ChatLine> lines_after(uint64_t id) const;
private:
    void append(uint32_t, const std::string&, std::string_view);
    mutable std::mutex mutex_;
    std::string custom_name_, system_name_ = MR_DEFAULT_NICKNAME, steam_name_;
    std::deque<std::string> outgoing_;
    SocialView state_;
    uint64_t revision_ = 0;
};
Social& hub_social();
}

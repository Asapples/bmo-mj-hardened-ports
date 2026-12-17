#include "social.hpp"
#include <utf8proc.h>
#include <cstdlib>

namespace modrelay::host {
namespace {
std::string normalized(std::string_view text, size_t bytes, size_t codepoints) {
    if (text.empty() || text.size() > bytes) return {};
    size_t count = 0;
    for (size_t offset = 0; offset < text.size();) {
        utf8proc_int32_t code;
        const auto length = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t*>(
            text.data() + offset), text.size() - offset, &code);
        if (length <= 0 || ++count > codepoints) return {};
        const auto category = utf8proc_category(code);
        if (category == UTF8PROC_CATEGORY_CC || category == UTF8PROC_CATEGORY_CF ||
            category == UTF8PROC_CATEGORY_CS || category == UTF8PROC_CATEGORY_ZL ||
            category == UTF8PROC_CATEGORY_ZP || category == UTF8PROC_CATEGORY_CN) return {};
        offset += length;
    }
    if (text.find_first_not_of(' ') == std::string_view::npos) return {};
    utf8proc_uint8_t* result = nullptr;
    const auto length = utf8proc_map(reinterpret_cast<const utf8proc_uint8_t*>(text.data()), text.size(),
        &result, static_cast<utf8proc_option_t>(UTF8PROC_STABLE | UTF8PROC_COMPOSE));
    std::string value;
    if (length > 0 && static_cast<size_t>(length) <= bytes)
        value.assign(reinterpret_cast<const char*>(result), static_cast<size_t>(length));
    std::free(result);
    return value;
}
}

std::string display_nickname(std::string_view text) {
    std::string safe;
    size_t codepoints = 0;
    for (size_t offset = 0; offset < text.size() && codepoints < 24;) {
        utf8proc_int32_t code;
        const auto n = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t*>(text.data() + offset),
                                       text.size() - offset, &code);
        if (n <= 0) break;
        const auto category = utf8proc_category(code);
        if (category != UTF8PROC_CATEGORY_CC && category != UTF8PROC_CATEGORY_CF &&
            category != UTF8PROC_CATEGORY_CS && category != UTF8PROC_CATEGORY_ZL &&
            category != UTF8PROC_CATEGORY_ZP && category != UTF8PROC_CATEGORY_CN) {
            if (safe.size() + n > nickname_limit) break;
            safe.append(text.substr(offset, n));
            ++codepoints;
        }
        offset += n;
    }
    return normalized(safe, nickname_limit, 24);
}

bool Social::set_name(std::string_view name) {
    auto value = normalized(name, nickname_limit, 24);
    if (value.empty() && !name.empty()) return false;
    std::lock_guard lock(mutex_);
    custom_name_ = std::move(value);
    return true;
}
void Social::set_system_name(std::string_view name) {
    auto value = display_nickname(name);
    std::lock_guard lock(mutex_);
    system_name_ = value.empty() ? MR_DEFAULT_NICKNAME : std::move(value);
}
void Social::set_steam_name(std::string_view name) {
    auto value = display_nickname(name);
    std::lock_guard lock(mutex_);
    steam_name_ = std::move(value);
}
std::string Social::name() const {
    std::lock_guard lock(mutex_);
    if (!steam_name_.empty()) return steam_name_;
    return custom_name_.empty() ? system_name_ : custom_name_;
}
bool Social::enqueue(std::string_view text) {
    auto value = normalized(text, chat_limit, chat_limit);
    if (value.empty()) return false;
    std::lock_guard lock(mutex_);
    if (outgoing_.size() >= 8) return false;
    outgoing_.push_back(std::move(value));
    return true;
}
std::string Social::next() {
    std::lock_guard lock(mutex_);
    return outgoing_.empty() ? std::string{} : outgoing_.front();
}
void Social::sent(const std::string& text) {
    std::lock_guard lock(mutex_);
    if (outgoing_.empty() || outgoing_.front() != text) return;
    const auto& name = !steam_name_.empty() ? steam_name_ :
        custom_name_.empty() ? system_name_ : custom_name_;
    append(0, name, text);
    outgoing_.pop_front();
}
void Social::arrived(uint32_t peer) {
    std::lock_guard lock(mutex_);
    state_.members.try_emplace(peer, "Player " + std::to_string(peer));
}
void Social::left(uint32_t peer) {
    std::lock_guard lock(mutex_);
    state_.members.erase(peer);
}
void Social::profile(uint32_t peer, std::string_view text) {
    auto value = normalized(text, nickname_limit, 24);
    if (value.empty()) return;
    std::lock_guard lock(mutex_);
    if (auto item = state_.members.find(peer); item != state_.members.end())
        item->second = std::move(value);
}
void Social::receive(uint32_t peer, std::string_view text) {
    auto value = normalized(text, chat_limit, chat_limit);
    if (value.empty()) return;
    std::lock_guard lock(mutex_);
    if (auto item = state_.members.find(peer); item != state_.members.end())
        append(peer, item->second, value);
}
void Social::append(uint32_t peer, const std::string& name, std::string_view text) {
    if (state_.lines.size() >= 128) state_.lines.pop_front();
    state_.lines.push_back({++revision_, peer, name, std::string(text), std::chrono::system_clock::now()});
}
void Social::clear() {
    std::lock_guard lock(mutex_);
    state_ = {};
    outgoing_.clear();
}
SocialView Social::view() const { std::lock_guard lock(mutex_); return state_; }
std::vector<ChatLine> Social::lines_after(uint64_t id) const {
    std::lock_guard lock(mutex_);
    std::vector<ChatLine> lines;
    if (state_.lines.empty() || state_.lines.back().id <= id) return lines;
    for (const auto& line : state_.lines)
        if (line.id > id) lines.push_back(line);
    return lines;
}
}

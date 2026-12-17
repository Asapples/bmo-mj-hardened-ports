#include "session.hpp"
#include <algorithm>

namespace modrelay::host {
bool Session::tick(Link& link) {
    if (!memory_.attached(location_) || !healthy_) return false;
    if (!link.tick([this](const Delivery& delivery) { deliver(delivery); }) || !healthy_)
        return false;
    if (social_ && location_.chat) chat(link);
    if (link.ready()) {
        if (social_) {
            const auto name = social_->name();
            if (name != announced_ && link.send(profile_packet,
                {reinterpret_cast<const uint8_t*>(name.data()), name.size()})) {
                announced_ = name;
                return true;
            }
            const auto text = social_->next();
            if (!text.empty() && link.send(chat_packet,
                {reinterpret_cast<const uint8_t*>(text.data()), text.size()})) {
                social_->sent(text);
                return true;
            }
        }
        for (unsigned i = 0; i < MR_BUS_LANES; ++i) {
            const unsigned lane = (next_lane_ + i) % MR_BUS_LANES;
            if (!memory_.read(location_, outgoing_sequence_[lane], frame_, lane)) continue;
            if (!link.send((lane << 24) | frame_.message.kind, frame_.bytes)) continue;
            if (sent_) sent_->fetch_add(1, std::memory_order_relaxed);
            outgoing_sequence_[lane] = frame_.message.sequence;
            next_lane_ = (lane + 1) % MR_BUS_LANES;
            break;
        }
    }
    return true;
}

// The game's chat during this session: what the player wrote in the game goes
// out as the Hub's own messages, and every line of the Hub's chat (sent from
// either side, or received) is added to the game's.
void Session::chat(Link& link) {
    const auto now = std::chrono::steady_clock::now();
    if (now < chat_at_) return;
    chat_at_ = now + std::chrono::milliseconds(50);
    std::string text;
    if (link.ready() && memory_.chat_take(location_, text)) social_->enqueue(text);
    for (const auto& line : social_->lines_after(chat_given_)) {
        if (!memory_.chat_add(location_, line.peer, line.name, line.text)) break;
        chat_given_ = line.id;
    }
}

void Session::deliver(const Delivery& delivery) {
    if (!healthy_ || !delivery.peer) return;
    const auto current = std::find(peers_.begin(), peers_.end(), delivery.peer);
    if (delivery.type == relay::Type::left) {
        if (current != peers_.end()) {
            for (unsigned lane = 0; lane < MR_BUS_LANES; ++lane)
                if (location_.channels[lane].address)
                    healthy_ &= memory_.write(location_, static_cast<unsigned>(current - peers_.begin()),
                                              0, 0, {}, lane);
            *current = 0;
            if (social_) social_->left(delivery.peer);
        }
    } else if (delivery.type == relay::Type::arrived && current == peers_.end()) {
        const auto slot = std::find(peers_.begin(), peers_.end(), 0u);
        if (slot != peers_.end()) {
            *slot = delivery.peer;
            outgoing_sequence_.fill(0); // A late peer needs the last published snapshots.
            announced_.clear();
            if (social_) social_->arrived(delivery.peer);
        }
    } else if (delivery.type == relay::Type::data && current != peers_.end()) {
        if (social_ && (delivery.kind == profile_packet || delivery.kind == chat_packet) &&
            !delivery.bytes.empty() && delivery.bytes.size() <= chat_limit) {
            const std::string_view value(reinterpret_cast<const char*>(delivery.bytes.data()),
                                         delivery.bytes.size());
            if (delivery.kind == profile_packet) social_->profile(delivery.peer, value);
            else social_->receive(delivery.peer, value);
            return;
        }
        const unsigned lane = delivery.kind >> 24;
        const auto kind = delivery.kind & MR_BUS_KIND_LIMIT;
        if (lane < MR_BUS_LANES && location_.channels[lane].address && kind &&
            !delivery.bytes.empty() && delivery.bytes.size() <= location_.channels[lane].capacity) {
            healthy_ = memory_.write(location_, static_cast<unsigned>(current - peers_.begin()),
                                     delivery.peer, kind, delivery.bytes, lane);
            if (healthy_ && received_) received_->fetch_add(1, std::memory_order_relaxed);
        }
    }
}

unsigned Session::peers() const {
    return static_cast<unsigned>(std::count_if(peers_.begin(), peers_.end(), [](auto peer) { return peer != 0; }));
}

void Session::clear() {
    if (memory_.attached(location_))
        for (unsigned slot = 0; slot < peers_.size(); ++slot)
            if (peers_[slot])
                for (unsigned lane = 0; lane < MR_BUS_LANES; ++lane)
                    if (location_.channels[lane].address)
                        memory_.write(location_, slot, 0, 0, {}, lane);
    peers_.fill(0);
    outgoing_sequence_.fill(0);
    if (social_) social_->clear();
}
}


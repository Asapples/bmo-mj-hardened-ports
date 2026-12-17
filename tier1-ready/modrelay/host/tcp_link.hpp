#pragma once
#include "session.hpp"
#include <memory>

namespace modrelay::host {
struct LoopbackSource {
    uint32_t peer{}, game{}, protocol{};
    std::string name, title;
};
class LoopbackLink : public Link {
public:
    virtual bool refresh() = 0;
    virtual bool choose(uint32_t peer) = 0;
    virtual const std::vector<LoopbackSource>& sources() const = 0;
    virtual uint32_t catalog_revision() const = 0;
};
std::unique_ptr<LoopbackLink> connect_loopback_tcp(const char* ipv4, uint16_t port, uint32_t room);

std::unique_ptr<Link> connect_tcp(const char* ipv4, uint16_t port, uint32_t game,
                                  uint32_t protocol, uint32_t room, std::string title = {});
}

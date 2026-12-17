#pragma once
#include <cstddef>
namespace modrelay::host {
struct Asset { const unsigned char* data; std::size_t size; };
Asset host_asset(int id);
}

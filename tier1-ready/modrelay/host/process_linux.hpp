#pragma once
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>
namespace modrelay::host {
struct ProcessRegion { uintptr_t start, end; bool writable; };
bool select_guest_process(uint32_t pid);
// The process chosen with select_guest_process; else this one (false).
bool guest_selected();
uint32_t guest_process();
bool guest_alive();
bool linux_read(uintptr_t address, void* out, size_t size);
bool linux_write(uintptr_t address, const void* data, size_t size);
std::vector<ProcessRegion> linux_regions();
}

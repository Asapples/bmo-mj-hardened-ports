#pragma once
// ImGui's memory, shared by the platform renderers (see modrelay/imgui.hpp).
#include <stddef.h>

namespace modrelay::imgui::memory {

// Settles where the memory comes from, once; false while the mod's zone is not
// ready yet or when there is no memory at all (unavailable() then says so).
bool acquire();
bool unavailable();
void* allocate(size_t size, size_t alignment);
void release(void* pointer);
// Bytes in use and available in the SDK's arena; zero with the mod's allocator.
void usage(size_t* used, size_t* capacity);

}

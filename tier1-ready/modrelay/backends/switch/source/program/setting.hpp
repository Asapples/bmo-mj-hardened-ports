#pragma once
#include "common.hpp"
#define EXL_MODULE_NAME MODRELAY_MODULE_NAME
#define EXL_DEBUG
#define EXL_USE_FAKEHEAP
namespace exl::setting {
    constexpr size_t HeapSize = 0x5000;
    constexpr size_t JitSize = 0x4000;
    constexpr size_t InlinePoolSize = 0x1000;
    constexpr size_t LogBufferSize = 512;
}

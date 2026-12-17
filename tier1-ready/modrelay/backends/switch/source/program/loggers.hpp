#pragma once
#include <lib/log/logger_mgr.hpp>
// Bootstrap emits its single message directly through svcOutputDebugString.
// Keep framework initialization quiet; exceptions still abort normally.
inline exl::log::LoggerMgr<> Logging;

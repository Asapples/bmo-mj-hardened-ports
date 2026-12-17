#pragma once
#include <filesystem>

namespace modrelay::host {
void run_hub_ui(const std::filesystem::path& directory, float width, float height);
void initialize_hub_ui(const std::filesystem::path& directory);
void close_hub_ui();
}

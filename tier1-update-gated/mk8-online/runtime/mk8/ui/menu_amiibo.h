#pragma once
#include "menu_language.h"
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <mutex>
#include <stdio.h>
#include <string>
#include <string.h>
#include <vector>

extern "C" {
bool mk8_nfp_validate_bin_file(const char *path);
bool mk8_nfp_tap_bin_file(const char *path, char *err, size_t err_size);
void mk8_nfp_remove_tag(void);
bool mk8_nfp_is_searching(void);
bool mk8_nfp_consume_prompt(void);
int mk8_nfp_ui_status(char *active_name, size_t name_size);
}

namespace fs = std::filesystem;

struct Mk8AmiiboEntry {
    std::string label;
    std::string path;
};

static std::atomic<bool> g_amiibo_popup_open{false};
static std::mutex g_amiibo_ui_lock;
static bool g_amiibo_pick_file_ready;
static bool g_amiibo_pick_dir_ready;
static char g_amiibo_picked_file[4096];
static char g_amiibo_picked_dir[4096];
static char g_amiibo_last_error[256];
static char g_amiibo_filter[128];
static std::string g_amiibo_folder;
static std::vector<Mk8AmiiboEntry> g_amiibo_entries;
static bool g_amiibo_folder_loaded;

static bool mk8_amiibo_popup_active(void) {
    return g_amiibo_popup_open.load();
}

static void mk8_amiibo_open_popup(void) {
    g_amiibo_popup_open.store(true);
    g_amiibo_last_error[0] = '\0';
}

static std::string mk8_amiibo_dir_config_path(void) {
    const char *root = getenv("LARECOMP_DATA_ROOT");
    if (!root || !*root) return "";
    return std::string(root) + "/amiibo-dir.txt";
}

static void mk8_amiibo_save_folder(const std::string &dir) {
    std::string cfg = mk8_amiibo_dir_config_path();
    if (cfg.empty()) return;
    FILE *f = fopen(cfg.c_str(), "wb");
    if (f) {
        fwrite(dir.data(), 1, dir.size(), f);
        fclose(f);
    }
}

static void mk8_amiibo_scan_folder(const std::string &dir) {
    g_amiibo_entries.clear();
    if (dir.empty()) return;
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
         it != end && g_amiibo_entries.size() < 512; it.increment(ec)) {
        if (ec) continue;
        if (it.depth() > 3) { it.disable_recursion_pending(); continue; }
        if (!it->is_regular_file(ec)) continue;
        std::string ext = it->path().extension().string();
        for (char &c : ext) c = (char)tolower((unsigned char)c);
        if (ext != ".bin") continue;
        std::string full = it->path().string();
        if (!mk8_nfp_validate_bin_file(full.c_str())) continue;
        g_amiibo_entries.push_back({it->path().stem().string(), full});
    }
    std::sort(g_amiibo_entries.begin(), g_amiibo_entries.end(),
              [](const Mk8AmiiboEntry &a, const Mk8AmiiboEntry &b) {
                  return a.label < b.label;
              });
}

static void mk8_amiibo_ensure_loaded(void) {
    if (g_amiibo_folder_loaded) return;
    g_amiibo_folder_loaded = true;
    std::string cfg = mk8_amiibo_dir_config_path();
    if (!cfg.empty()) {
        FILE *f = fopen(cfg.c_str(), "rb");
        if (f) {
            char buf[4096];
            size_t n = fread(buf, 1, sizeof buf - 1, f);
            fclose(f);
            buf[n] = '\0';
            while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = '\0';
            if (n) g_amiibo_folder = buf;
        }
    }
    if (g_amiibo_folder.empty()) {
        const char *env_dir = getenv("MK8_AMIIBO_DIR");
        if (env_dir && *env_dir) g_amiibo_folder = env_dir;
    }
    if (g_amiibo_folder.empty()) {
        const char *root = getenv("LARECOMP_DATA_ROOT");
        if (root && *root) {
            std::string fallback = std::string(root) + "/amiibo";
            std::error_code ec;
            if (fs::is_directory(fallback, ec)) g_amiibo_folder = fallback;
        }
    }
    mk8_amiibo_scan_folder(g_amiibo_folder);
}

static void SDLCALL mk8_amiibo_file_cb(void *userdata, const char *const *filelist, int filter) {
    (void)userdata; (void)filter;
    if (!filelist || !filelist[0] || !filelist[0][0]) return;
    std::lock_guard<std::mutex> lock(g_amiibo_ui_lock);
    snprintf(g_amiibo_picked_file, sizeof g_amiibo_picked_file, "%s", filelist[0]);
    g_amiibo_pick_file_ready = true;
}

static void SDLCALL mk8_amiibo_dir_cb(void *userdata, const char *const *filelist, int filter) {
    (void)userdata; (void)filter;
    if (!filelist || !filelist[0] || !filelist[0][0]) return;
    std::lock_guard<std::mutex> lock(g_amiibo_ui_lock);
    snprintf(g_amiibo_picked_dir, sizeof g_amiibo_picked_dir, "%s", filelist[0]);
    g_amiibo_pick_dir_ready = true;
}

static void mk8_amiibo_poll_dialogs(Mk8MenuLanguage language) {
    char file_path[4096] = {};
    char dir_path[4096] = {};
    {
        std::lock_guard<std::mutex> lock(g_amiibo_ui_lock);
        if (g_amiibo_pick_file_ready) {
            snprintf(file_path, sizeof file_path, "%s", g_amiibo_picked_file);
            g_amiibo_pick_file_ready = false;
        }
        if (g_amiibo_pick_dir_ready) {
            snprintf(dir_path, sizeof dir_path, "%s", g_amiibo_picked_dir);
            g_amiibo_pick_dir_ready = false;
        }
    }
    if (dir_path[0]) {
        g_amiibo_folder = dir_path;
        mk8_amiibo_save_folder(g_amiibo_folder);
        mk8_amiibo_scan_folder(g_amiibo_folder);
    }
    if (file_path[0]) {
        char err[256];
        if (mk8_nfp_tap_bin_file(file_path, err, sizeof err)) {
            g_amiibo_last_error[0] = '\0';
            char active[64];
            mk8_nfp_ui_status(active, sizeof active);
            char msg[160];
            snprintf(msg, sizeof msg, "%s: %s",
                     mk8_menu_text(language, "amiibo scanned", "amiibo lido", "amiibo escaneado"),
                     active[0] ? active : file_path);
            menu_notice(msg, 4);
            g_amiibo_popup_open.store(false);
            input_reset();
        } else {
            snprintf(g_amiibo_last_error, sizeof g_amiibo_last_error, "%s", err);
        }
    }
}

static void mk8_amiibo_popup_draw(const ImGuiIO &io, float scale) {
    const Mk8MenuLanguage language = mk8_menu_language();
    auto tr = [&](const char *en, const char *pt, const char *es) {
        return mk8_menu_text(language, en, pt, es);
    };

    const bool searching = mk8_nfp_is_searching();
    if (!searching && g_amiibo_popup_open.load()) {
        g_amiibo_popup_open.store(false);
        input_reset();
    }

    mk8_amiibo_poll_dialogs(language);

    if (!g_amiibo_popup_open.load()) {
        // Show a compact prompt pill while MK8's amiibo screen is active; press F2 (or click) to open picker.
        if (searching) {
            ImGui::SetNextWindowPos(ImVec2(24 * scale, 24 * scale), ImGuiCond_Always);
            ImGui::SetNextWindowBgAlpha(0.85f);
            ImGui::PushFont(menu_font());
            ImGui::Begin("##amiibo_pill", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                         ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoFocusOnAppearing);
            if (ImGui::Button(tr("Scan amiibo (F2)", "Ler amiibo (F2)", "Escanear amiibo (F2)")) ||
                ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
                g_amiibo_popup_open.store(true);
                input_reset();
            }
            ImGui::End();
            ImGui::PopFont();
        }
        return;
    }

    mk8_amiibo_ensure_loaded();

    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, 140));
    const float w = fminf(io.DisplaySize.x * 0.78f, 980 * scale);
    const float h = fminf(io.DisplaySize.y * 0.76f, 660 * scale);
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);

    ImGui::PushFont(menu_font());
    ImGui::Begin("##amiibo_picker", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

    ImGui::PushFont(menu_font_big());
    ImGui::TextColored(theme_palette().accent, "%s", tr("Scan amiibo", "Ler amiibo", "Escanear amiibo"));
    ImGui::PopFont();
    ImGui::SameLine(w - 130 * scale);
    if (ImGui::Button(tr("Cancel", "Cancelar", "Cancelar"), ImVec2(105 * scale, 0))) {
        g_amiibo_popup_open.store(false);
        input_reset();
    }

    ImGui::Separator();
    ImGui::Spacing();

    if (ImGui::Button(tr("Choose folder...", "Escolher pasta...", "Elegir carpeta..."))) {
        const char *start = g_amiibo_folder.empty() ? nullptr : g_amiibo_folder.c_str();
        SDL_ShowOpenFolderDialog(mk8_amiibo_dir_cb, nullptr, nullptr, start, false);
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Browse .bin...", "Procurar .bin...", "Buscar .bin..."))) {
        static const SDL_DialogFileFilter filters[] = {
            {"amiibo dumps (*.bin)", "bin"},
            {"All files", "*"},
        };
        const char *start = g_amiibo_folder.empty() ? nullptr : g_amiibo_folder.c_str();
        SDL_ShowOpenFileDialog(mk8_amiibo_file_cb, nullptr, nullptr, filters, 2, start, false);
    }
    if (!g_amiibo_folder.empty()) {
        ImGui::SameLine();
        if (ImGui::Button(tr("Refresh", "Atualizar", "Actualizar"))) {
            mk8_amiibo_scan_folder(g_amiibo_folder);
        }
    }

    if (!g_amiibo_folder.empty()) {
        ImGui::TextColored(theme_palette().muted, "%s: %s (%zu)",
                           tr("Folder", "Pasta", "Carpeta"),
                           g_amiibo_folder.c_str(), g_amiibo_entries.size());
    } else {
        ImGui::TextColored(theme_palette().muted, "%s",
                           tr("Pick a folder with your amiibo .bin dumps, or browse a single .bin file.",
                              "Escolha uma pasta com seus arquivos .bin de amiibo ou procure um arquivo.",
                              "Elige una carpeta con tus archivos .bin de amiibo o busca un archivo."));
    }

    if (g_amiibo_last_error[0]) {
        ImGui::TextColored(ImVec4(.95f, .42f, .42f, 1.f), "%s", g_amiibo_last_error);
    }

    if (!g_amiibo_entries.empty()) {
        ImGui::SetNextItemWidth(320 * scale);
        ImGui::InputTextWithHint("##amiibo_search", tr("Filter...", "Filtrar...", "Filtrar..."),
                                 g_amiibo_filter, sizeof g_amiibo_filter);
        ImGui::Spacing();

        std::string needle = g_amiibo_filter;
        for (char &c : needle) c = (char)tolower((unsigned char)c);

        if (ImGui::BeginTable("amiibo-bin-grid", 3,
                              ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchSame,
                              ImVec2(0, h - 220 * scale))) {
            int col = 0;
            for (size_t i = 0; i < g_amiibo_entries.size(); ++i) {
                const Mk8AmiiboEntry &e = g_amiibo_entries[i];
                if (!needle.empty()) {
                    std::string hay = e.label;
                    for (char &c : hay) c = (char)tolower((unsigned char)c);
                    if (hay.find(needle) == std::string::npos) continue;
                }
                if (col % 3 == 0) ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(col % 3);
                ImGui::PushID((int)i);
                if (ImGui::Button(e.label.c_str(), ImVec2(-1, 46 * scale))) {
                    char err[256];
                    if (mk8_nfp_tap_bin_file(e.path.c_str(), err, sizeof err)) {
                        g_amiibo_last_error[0] = '\0';
                        char msg[160];
                        snprintf(msg, sizeof msg, "%s: %s",
                                 tr("amiibo scanned", "amiibo lido", "amiibo escaneado"),
                                 e.label.c_str());
                        menu_notice(msg, 4);
                        g_amiibo_popup_open.store(false);
                        input_reset();
                    } else {
                        snprintf(g_amiibo_last_error, sizeof g_amiibo_last_error, "%s", err);
                    }
                }
                ImGui::PopID();
                ++col;
            }
            ImGui::EndTable();
        }
    }

    if (!ImGui::IsAnyItemActive() &&
        (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))) {
        g_amiibo_popup_open.store(false);
        input_reset();
    }

    ImGui::End();
    ImGui::PopFont();
}

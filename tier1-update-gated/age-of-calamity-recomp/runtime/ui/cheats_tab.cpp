// The Cheats tab of the in-game menu: the built-in cheats, then the player's cheat files and the mods' (cheats.c), a
// heading per file, then a row per cheat in file order and a line per group label of the file; a cheat that cannot be
// switched here is greyed out with the reason. While code cheats wait for a rebuild, a row on top restarts the game
// into it.
#include <stdio.h>
#include <strings.h>
#include <string.h>

#include "imgui.h"
#include "ui/option_rows.h"

extern "C" {
#include "cheats.h"
#include "platform/platform.h"
#include "ui_text.h"
}

// "Add a cheat file" asks a name, makes <game>/cheats/<name>.txt (empty, kept if there) and opens that folder: the
// player pastes cheats into it or drops more files beside it. They show here only, not in the Mods tab (cheats.c).
static char g_name[128];
static uint64_t g_failed;   // plat_now_ns until which the button says it failed
static bool g_modal;        // the name box was drawn this frame

extern "C" bool cheats_tab_modal(void) { return g_modal; }

static bool name_ok(const char *n) {
    if (!*n || !strcmp(n, ".") || !strcmp(n, "..") || n[strlen(n) - 1] == ' ' || n[strlen(n) - 1] == '.') return false;
    return !strpbrk(n, "\\/:*?\"<>|");
}

static void cheat_path(char *path, size_t n, const char *name) {
    size_t k = strlen(name);
    bool txt = k > 4 && !strcasecmp(name + k - 4, ".txt");   // typed with its extension
    snprintf(path, n, "%s/%s%s", cheats_folder(), name, txt ? "" : ".txt");
}

static void new_cheat_popup(void) {
    g_modal = false;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("##cheat_new", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize))
        return;
    g_modal = true;
    ImGui::TextUnformatted(menu_text(UI_MENU_CHEATS_NEW_NAME));
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 20);
    bool enter = ImGui::InputText("##cheat_name", g_name, sizeof g_name, ImGuiInputTextFlags_EnterReturnsTrue);
    bool ok = name_ok(g_name);
    if (!ok) ImGui::TextDisabled("%s", menu_text(UI_MENU_CHEATS_NEW_BAD));
    ImGui::Spacing();
    const char *yes = menu_text(UI_MENU_CHEATS_NEW_OK), *no = menu_text(UI_MENU_RESET_NO);
    const ImGuiStyle &st = ImGui::GetStyle();
    float bw = (ImGui::CalcTextSize(yes).x > ImGui::CalcTextSize(no).x ? ImGui::CalcTextSize(yes).x
                                                                       : ImGui::CalcTextSize(no).x) +
               st.FramePadding.x * 4;
    bool close = ImGui::Button(no, ImVec2(bw, 0));
    ImGui::SameLine();
    ImGui::BeginDisabled(!ok);
    if ((ImGui::Button(yes, ImVec2(bw, 0)) || enter) && ok) {
        char path[1024];
        cheat_path(path, sizeof path, g_name);
        plat_file_mkdir_p(cheats_folder());
        if (!plat_file_exists(path)) plat_file_write(path, "", 0);
        if (!plat_open_folder(cheats_folder())) g_failed = plat_now_ns() + 3000000000ull;
        close = true;
    }
    ImGui::EndDisabled();
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))
        close = true;
    if (close) {
        ImGui::CloseCurrentPopup();
        opt_focus_key("##cheats_open");   // back on the row it came from
    }
    ImGui::EndPopup();
}

static void open_popup(void) {
    if (!cheats_folder()[0]) {
        g_failed = plat_now_ns() + 3000000000ull;
        return;
    }
    char path[1024];
    for (int i = 1; i < 100; i++) {   // the first free name: Cheats, Cheats 2, ...
        snprintf(g_name, sizeof g_name, i == 1 ? "Cheats" : "Cheats %d", i);
        cheat_path(path, sizeof path, g_name);
        if (!plat_file_exists(path)) break;
    }
    ImGui::OpenPopup("##cheat_new");
}

// Returns true when "Rebuild the game now" was chosen: the menu then asks to restart (ui/menu.cpp restart_confirm).
extern "C" bool tab_cheats(float scale) {
    opt_begin("##cheats", scale);
    static char line[512], desc[768], buttons[192];
    int n = cheats_count();
    if (!n) {
        snprintf(line, sizeof line, menu_text(UI_MENU_CHEATS_NONE), cheats_file()[0] ? cheats_file() : "<build id>.txt");
        opt_text_str(line);
    }
    bool rebuild = n && cheats_rebuild_pending() &&
                   opt_button("##restart", UI_MENU_CHEATS_REBUILD, UI_MENU_CHEATS_REBUILD_DESC);
    for (int i = 0; i < n; i++) {
        const CheatInfo *c = cheats_info(i);
        if (!i || strcmp(c->mod, cheats_info(i - 1)->mod)) {
            int listed = 0;
            for (int j = i; j < n && !strcmp(cheats_info(j)->mod, c->mod); j++)
                listed += cheats_info(j)->kind != CHEAT_HEADING;
            // the port's own cheats (cheats.c kBuiltin) apart from the ones players added (cheats folder, mods)
            const char *group = strncmp(c->mod, "cheats/", 7) ? c->mod : c->mod + 7;
            if (!strcmp(c->mod, "Built-in")) snprintf(line, sizeof line, menu_text(UI_MENU_CHEATS_BUILTIN), listed);
            else snprintf(line, sizeof line, menu_text(UI_MENU_CHEATS_ADDED), group, listed);
            opt_group_text(line);
        }
        UiTextId text = UI_MENU_CHEAT_CODE_DESC;
        switch (c->kind) {
        case CHEAT_HEADING:
            if (!strstr(c->name, "TID=")) opt_text_str(c->name);   // the file's title line only names the game
            continue;
        case CHEAT_CODE: break;
        case CHEAT_KEY: text = UI_MENU_CHEAT_KEY_DESC; break;
        case CHEAT_DATA: text = UI_MENU_CHEAT_DATA_DESC; break;
        case CHEAT_MASTER: text = UI_MENU_CHEAT_MASTER_DESC, opt_disable_next(UI_MENU_CHEAT_MASTER); break;
        case CHEAT_RESTORE: text = UI_MENU_CHEAT_RESTORE_DESC, opt_disable_next(UI_MENU_CHEAT_RESTORE); break;
        case CHEAT_REBUILD: text = UI_MENU_CHEAT_REBUILD_DESC, opt_disable_next(UI_MENU_CHEAT_REBUILD); break;
        case CHEAT_UNSUPPORTED:
            text = UI_MENU_CHEAT_UNSUPPORTED_DESC, opt_disable_next(UI_MENU_CHEAT_UNSUPPORTED);
            break;
        }
        if (c->kind == CHEAT_KEY)
            snprintf(desc, sizeof desc, menu_text(text), cheats_buttons(c->buttons, buttons, sizeof buttons));
        else if (c->kind == CHEAT_UNSUPPORTED)
            snprintf(desc, sizeof desc, "%s %s", menu_text(text), c->note);
        else
            snprintf(desc, sizeof desc, "%s", menu_text(text));
        if (opt_toggle_text(c->key, c->name, desc, cheats_on(i) != 0)) {
            cheats_set(i, !cheats_on(i));
            opt_save_soon();
        }
    }
    bool add = opt_button("##cheats_open", UI_MENU_CHEATS_OPEN, UI_MENU_CHEATS_OPEN_DESC,
                          plat_now_ns() < g_failed ? menu_text(UI_MENU_ACTION_FAILED) : "");
    opt_end();
    if (add) open_popup();   // at the level BeginPopupModal looks it up
    new_cheat_popup();
    return rebuild;
}

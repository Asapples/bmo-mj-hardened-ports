// The test window (modrelay/imgui.hpp): one tab per thing a port must get
// right, so a new game or platform can be checked at a glance.
#include "input.hpp"
#include "memory.hpp"
#include <modrelay/imgui.hpp>
#include <math.h>
#include <stdio.h>

namespace modrelay::imgui {
namespace {

constexpr int FrameHistory = 120;
float g_frameTimes[FrameHistory];
int g_frameIndex;

struct ButtonName {
    uint32_t button;
    const char* name;
};
constexpr ButtonName ButtonNames[] = {
    {ButtonA, "A"},   {ButtonB, "B"},     {ButtonX, "X"},         {ButtonY, "Y"},
    {ButtonL, "L"},   {ButtonR, "R"},     {ButtonZL, "ZL"},       {ButtonZR, "ZR"},
    {ButtonPlus, "+"}, {ButtonMinus, "-"}, {ButtonUp, "Haut"},    {ButtonDown, "Bas"},
    {ButtonLeft, "Gauche"}, {ButtonRight, "Droite"}, {ButtonStickL, "L3"}, {ButtonStickR, "R3"},
};

void button_list(uint32_t buttons) {
    bool any = false;
    for (const ButtonName& entry : ButtonNames) {
        if (!(buttons & entry.button)) continue;
        if (any) ImGui::SameLine();
        ImGui::TextUnformatted(entry.name);
        any = true;
    }
    if (!any) ImGui::TextDisabled("aucun");
}

void stick_view(const char* label, const float* value) {
    const float size = ImGui::GetFrameHeight() * 3.f;
    ImGui::BeginGroup();
    ImGui::TextUnformatted(label);
    const ImVec2 corner = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(size, size));
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 centre(corner.x + size / 2, corner.y + size / 2);
    draw->AddCircle(centre, size / 2, ImGui::GetColorU32(ImGuiCol_Border), 32, 2.f);
    draw->AddCircleFilled(ImVec2(centre.x + value[0] * size / 2, centre.y - value[1] * size / 2), size / 10,
                          ImGui::GetColorU32(ImGuiCol_PlotHistogram));
    ImGui::Text("%+.2f %+.2f", value[0], value[1]);
    ImGui::EndGroup();
}

void system_tab() {
    const ImGuiIO& io = ImGui::GetIO();
    g_frameTimes[g_frameIndex] = io.DeltaTime * 1000.f;
    g_frameIndex = (g_frameIndex + 1) % FrameHistory;
    ImGui::Text("Dear ImGui %s, %s / %s", ImGui::GetVersion(),
                io.BackendPlatformName ? io.BackendPlatformName : "?",
                io.BackendRendererName ? io.BackendRendererName : "?");
    ImGui::Text("Écran : %.0f x %.0f", io.DisplaySize.x, io.DisplaySize.y);
    ImGui::Text("%.1f FPS (%.2f ms)", io.Framerate, 1000.f / io.Framerate);
    char overlay[32];
    snprintf(overlay, sizeof(overlay), "%.2f ms", io.DeltaTime * 1000.f);
    ImGui::PlotLines("##frames", g_frameTimes, FrameHistory, g_frameIndex, overlay, 0.f, 50.f,
                     ImVec2(-1.f, ImGui::GetFrameHeight() * 3.f));

    size_t used = 0, capacity = 0;
    memory::usage(&used, &capacity);
    if (capacity) {
        char text[64];
        snprintf(text, sizeof(text), "%.0f / %.0f Kio", used / 1024.0, capacity / 1024.0);
        ImGui::TextUnformatted("Mémoire d'ImGui");
        ImGui::ProgressBar(float(used) / float(capacity), ImVec2(-1.f, 0.f), text);
    } else {
        ImGui::TextUnformatted("Mémoire d'ImGui : allocateur du mod");
    }
    ImGui::Text("Sommets : %d, indices : %d", io.MetricsRenderVertices, io.MetricsRenderIndices);

    static float scale = 1.f;
    if (ImGui::SliderFloat("Échelle", &scale, 0.5f, 2.f, "%.2f")) set_scale(scale);
}

void input_tab() {
    const input::Sample& sample = input::last();
    const bool captured = pad_captured();
    ImGui::Text("Manette : %s", captured ? "tenue par ImGui" : "au jeu");
    ImGui::TextWrapped("Les deux clics de stick ensemble donnent la manette à ImGui ou la rendent au jeu.");
    if (ImGui::Button(captured ? "Rendre la manette au jeu" : "Prendre la manette")) set_pad_captured(!captured);

    ImGui::SeparatorText("Boutons");
    button_list(sample.buttons);
    stick_view("Stick gauche", sample.stickL);
    ImGui::SameLine();
    stick_view("Stick droit", sample.stickR);

    ImGui::SeparatorText("Tactile");
    if (sample.touching)
        ImGui::Text("Appui en %.0f, %.0f", sample.touch[0] * ImGui::GetIO().DisplaySize.x,
                    sample.touch[1] * ImGui::GetIO().DisplaySize.y);
    else
        ImGui::TextDisabled("aucun appui");
    static int taps = 0;
    if (ImGui::Button("Touche-moi", ImVec2(-1.f, ImGui::GetFrameHeight() * 2.f))) ++taps;
    ImGui::Text("Appuis : %d", taps);
}

void widgets_tab() {
    static int clicks = 0;
    static bool check = true;
    static int choice = 0;
    static float slider = 0.5f;
    static int count = 3;
    static float vector[3] = {1.f, 2.f, 3.f};
    static int item = 0;
    static float colour[4] = {0.3f, 0.6f, 1.f, 1.f};
    static int selected = -1;

    if (ImGui::Button("Bouton")) ++clicks;
    ImGui::SameLine();
    ImGui::Text("cliqué %d fois", clicks);
    ImGui::SetItemTooltip("Une infobulle");
    ImGui::Checkbox("Case à cocher", &check);
    ImGui::RadioButton("Un", &choice, 0);
    ImGui::SameLine();
    ImGui::RadioButton("Deux", &choice, 1);
    ImGui::SameLine();
    ImGui::RadioButton("Trois", &choice, 2);
    ImGui::SliderFloat("Curseur", &slider, 0.f, 1.f);
    ImGui::SliderInt("Entier", &count, 0, 10);
    ImGui::DragFloat3("Vecteur", vector, 0.05f);
    const char* items[] = {"Premier", "Second", "Troisième"};
    ImGui::Combo("Liste", &item, items, IM_ARRAYSIZE(items));
    ImGui::ColorEdit4("Couleur", colour);
    ImGui::ProgressBar(fmodf(float(ImGui::GetTime()) * 0.25f, 1.f), ImVec2(-1.f, 0.f));

    if (ImGui::CollapsingHeader("Arbre")) {
        for (int i = 0; i < 3; ++i)
            if (ImGui::TreeNode((void*)(intptr_t)i, "Noeud %d", i)) {
                for (int j = 0; j < 3; ++j) {
                    const int id = i * 3 + j;
                    char label[32];
                    snprintf(label, sizeof(label), "Élément %d.%d", i, j);
                    if (ImGui::Selectable(label, selected == id)) selected = id;
                }
                ImGui::TreePop();
            }
    }
    if (ImGui::CollapsingHeader("Popup")) {
        if (ImGui::Button("Ouvrir")) ImGui::OpenPopup("test_popup");
        if (ImGui::BeginPopupModal("test_popup", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted("Une fenêtre modale.");
            if (ImGui::Button("Fermer")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }
}

void table_tab() {
    constexpr ImGuiTableFlags flags =
        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable;
    if (!ImGui::BeginTable("table", 3, flags, ImVec2(0.f, ImGui::GetTextLineHeightWithSpacing() * 10.f))) return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Ligne");
    ImGui::TableSetupColumn("Valeur");
    ImGui::TableSetupColumn("Barre");
    ImGui::TableHeadersRow();
    for (int row = 0; row < 30; ++row) {
        const float value = sinf(float(ImGui::GetTime()) + row * 0.4f) * 0.5f + 0.5f;
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::Text("%d", row);
        ImGui::TableNextColumn();
        ImGui::Text("%.3f", value);
        ImGui::TableNextColumn();
        ImGui::ProgressBar(value, ImVec2(-1.f, 0.f), "");
    }
    ImGui::EndTable();
}

void drawing_tab() {
    const ImVec2 corner = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = ImGui::GetFrameHeight() * 6.f;
    ImGui::Dummy(ImVec2(width, height));
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilledMultiColor(corner, ImVec2(corner.x + width, corner.y + height), IM_COL32(40, 40, 120, 255),
                                  IM_COL32(120, 40, 40, 255), IM_COL32(40, 120, 40, 255), IM_COL32(40, 40, 40, 255));
    const float time = float(ImGui::GetTime());
    const float radius = height / 4;
    for (int i = 0; i < 6; ++i) {
        const float angle = time + i * 1.0472f;
        const ImVec2 centre(corner.x + width / 2 + cosf(angle) * width / 4, corner.y + height / 2 + sinf(angle) * radius);
        draw->AddCircleFilled(centre, radius / 3, ImColor::HSV(i / 6.f, 0.7f, 1.f));
    }
    draw->AddText(ImVec2(corner.x + 8, corner.y + 8), IM_COL32_WHITE, "AddText, AddCircleFilled, dégradé");
    ImGui::TextColored(ImVec4(1.f, 0.8f, 0.2f, 1.f), "Texte coloré");
    ImGui::BulletText("Puce, accents : é è à ç ô, symbole : °");
    ImGui::TextWrapped("Ce texte se replie à la largeur de la fenêtre, quelle que soit l'échelle choisie dans l'onglet Système.");
}

}

void show_test_window() {
    // At first, as large as the screen allows with a margin of two lines.
    const float font = ImGui::GetFontSize();
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(font * 2, font * 2), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(fminf(font * 32, screen.x - font * 4), fminf(font * 30, screen.y - font * 4)),
                             ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("ModRelay ImGui")) {
        ImGui::End();
        return;
    }
    if (ImGui::BeginTabBar("tabs")) {
        if (ImGui::BeginTabItem("Système")) {
            system_tab();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Entrées")) {
            input_tab();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Widgets")) {
            widgets_tab();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Tableau")) {
            table_tab();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Dessin")) {
            drawing_tab();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

}

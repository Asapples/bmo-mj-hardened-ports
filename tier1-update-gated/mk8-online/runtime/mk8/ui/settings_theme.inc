extern "C" int mk8_settings_variant(void);
extern "C" bool mk8_settings_overlay_style_active(void) {
    return !mk8_hub_enabled();
}

static ImVec4 mk8_theme_rgb(unsigned rgb, float brightness=1.f) {
    return ImVec4(((rgb >> 16) & 255) * brightness / 255.f,
                  ((rgb >> 8) & 255) * brightness / 255.f,
                  (rgb & 255) * brightness / 255.f, 1.f);
}

static const ThemePalette &mk8_settings_palette(const ThemePalette &base) {
    static ThemePalette p;
    const unsigned *colors = mk8_theme_colors[mk8_settings_variant()];
    p = base;
    p.window = p.popup = mk8_theme_rgb(colors[1], .48f);
    p.child = mk8_theme_rgb(colors[0], .37f);
    p.frame = p.button = p.tab = mk8_theme_rgb(colors[0], .65f);
    p.hover = p.active = p.pressed = p.tab_selected = mk8_theme_rgb(colors[0]);
    p.tab_alt = p.child;
    p.accent = p.accent_dim = mk8_theme_rgb(colors[2]);
    p.text = {1,1,1,1};
    p.text_dim = p.muted = {.85f,.88f,.90f,1};
    p.line = mk8_theme_rgb(colors[2], .55f);
    p.window_round = 4; p.child_round = 3; p.frame_round = 3; p.tab_round = 3;
    p.window_border = 1; p.frame_border = 1; p.row_round = 3; p.row_border = 1; p.row_notch = 0;
    return p;
}

static void mk8_settings_style_extras(ImGuiStyle &s) {
    s.Colors[ImGuiCol_TableHeaderBg] = s.Colors[ImGuiCol_FrameBg];
    s.Colors[ImGuiCol_TableRowBgAlt] = ImVec4(1,1,1,.06f);
    s.Colors[ImGuiCol_ScrollbarGrab] = s.Colors[ImGuiCol_Separator];
}

static void mk8_settings_backdrop(ImVec2 size) {
    if (!mk8_settings_overlay_style_active() || size.y <= 0) return;
    ImDrawList *draw = ImGui::GetBackgroundDrawList();
    const unsigned *colors = mk8_theme_colors[mk8_settings_variant()];
    ImU32 left = ImGui::GetColorU32(mk8_theme_rgb(colors[0]));
    ImU32 right = ImGui::GetColorU32(mk8_theme_rgb(colors[1]));
    draw->AddRectFilledMultiColor(ImVec2(0,0),size,left,right,right,left);
    float cell = size.y / 18;
    for (int y=0; y<18; ++y)
        for (int x=y%2; x*cell<size.x; x+=2)
            draw->AddRectFilled(ImVec2(x*cell,y*cell),ImVec2((x+1)*cell,(y+1)*cell),IM_COL32(255,255,255,12));
}

#include "SetupModal.h"
#include "Language.h"
#include "Logger.h"
#include "LauncherState.h"
#include "Theme.h"
#include <algorithm>
#include <cmath>
#include <cstring>

// ─────────────────────────────────────────────────────────────────────────────
// Options dialog in the "Ceu Claro" theme: white card over a dimmed launcher,
// segmented tabs, settings lists with switches and the same flat buttons as the
// main window. Every colour/metric comes from theme::.
// ─────────────────────────────────────────────────────────────────────────────

namespace
{
    constexpr float kModalW = 560.0f;
    constexpr float kModalH = 468.0f;
    constexpr float kPad = 24.0f;
    constexpr float kTabsY = 84.0f;
    constexpr float kTabsH = 40.0f;
    constexpr float kContentY = 144.0f;
    constexpr float kFooterH = 76.0f;
    constexpr float kRowH = 58.0f;

    ImU32 BlendCol(ImU32 c1, ImU32 c2, float t) noexcept
    {
        t = (std::max)(0.0f, (std::min)(1.0f, t));
        auto ch = [&](int shift) {
            const int a = static_cast<int>((c1 >> shift) & 0xFF);
            const int b = static_cast<int>((c2 >> shift) & 0xFF);
            return static_cast<ImU32>(a + (b - a) * t) << shift;
        };
        return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) | ch(IM_COL32_A_SHIFT);
    }

    ImU32 WithAlpha(ImU32 c, int alpha) noexcept
    {
        alpha = (std::max)(0, (std::min)(255, alpha));
        return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(alpha) << IM_COL32_A_SHIFT);
    }

    ImVec4 ToVec4(ImU32 c) noexcept { return ImGui::ColorConvertU32ToFloat4(c); }

    ImFont* Or(ImFont* f, ImFont* fallback) noexcept { return f ? f : fallback; }

    /// Cuts a UTF-8 string so it fits in maxWidth with the current font, appending "...".
    std::string FitText(const std::string& text, float maxWidth)
    {
        if (ImGui::CalcTextSize(text.c_str()).x <= maxWidth)
            return text;
        std::string s = text;
        while (!s.empty())
        {
            size_t cut = s.size() - 1;
            while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80)
                --cut;
            s.erase(cut);
            if (ImGui::CalcTextSize((s + "...").c_str()).x <= maxWidth)
                return s + "...";
        }
        return "...";
    }

    float TextWidth(ImFont* font, const std::string& text) noexcept
    {
        if (font) ImGui::PushFont(font);
        const float w = ImGui::CalcTextSize(text.c_str()).x;
        if (font) ImGui::PopFont();
        return w;
    }

    void PaintText(ImDrawList* dl, ImFont* font, const ImVec2& pos, ImU32 col, const std::string& text,
                  float maxWidth = 0.0f, bool wrap = false)
    {
        if (font) ImGui::PushFont(font);
        if (wrap)
        {
            dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(floorf(pos.x), floorf(pos.y)), col,
                        text.c_str(), nullptr, maxWidth);
        }
        else
        {
            const std::string shown = maxWidth > 0.0f ? FitText(text, maxWidth) : text;
            dl->AddText(ImVec2(floorf(pos.x), floorf(pos.y)), col, shown.c_str());
        }
        if (font) ImGui::PopFont();
    }

    /// Bordered white list that groups settings rows, with hairline dividers between them.
    void DrawList(ImDrawList* dl, const ImVec2& p0, float width, int rows)
    {
        const ImVec2 p1(p0.x + width, p0.y + rows * kRowH);
        dl->AddRectFilled(p0, p1, theme::Surface, theme::RadiusMd);
        dl->AddRect(p0, p1, theme::Border, theme::RadiusMd, 0, 1.0f);
        for (int i = 1; i < rows; ++i)
        {
            const float y = floorf(p0.y + i * kRowH) + 0.5f;
            dl->AddLine(ImVec2(p0.x + 16.0f, y), ImVec2(p1.x - 16.0f, y), theme::Border, 1.0f);
        }
    }

    /// Combo / popup look shared by every dropdown in the dialog (mirrors the login inputs).
    struct ComboStyle
    {
        ComboStyle()
        {
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f, 10.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 10.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 6.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 2.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0.0f, 0.5f));
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ToVec4(theme::Surface));
            ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ToVec4(theme::SurfaceHover));
            ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ToVec4(theme::Surface));
            ImGui::PushStyleColor(ImGuiCol_Border, ToVec4(theme::BorderStrong));
            ImGui::PushStyleColor(ImGuiCol_Button, ToVec4(theme::Surface));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ToVec4(theme::SurfaceAlt));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ToVec4(theme::PrimarySoft));
            ImGui::PushStyleColor(ImGuiCol_Text, ToVec4(theme::Text));
            ImGui::PushStyleColor(ImGuiCol_PopupBg, ToVec4(theme::Surface));
            ImGui::PushStyleColor(ImGuiCol_Header, ToVec4(theme::PrimarySoft));
            ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ToVec4(theme::SurfaceAlt));
            ImGui::PushStyleColor(ImGuiCol_HeaderActive, ToVec4(theme::PrimarySoft));
            ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ToVec4(theme::Surface));
            ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ToVec4(theme::BorderStrong));
            ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, ToVec4(theme::TextFaint));
            ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, ToVec4(theme::TextMuted));
        }
        ~ComboStyle()
        {
            ImGui::PopStyleColor(16);
            ImGui::PopStyleVar(8);
        }
    };

    /// Dropdown with a list of display labels; returns true and sets index when the user picks one.
    bool Dropdown(const char* id, const std::vector<std::string>& labels, int& index,
                  const ImVec2& pos, float width, ImFont* font)
    {
        bool changed = false;
        ImGui::SetCursorPos(pos);
        ImGui::SetNextItemWidth(width);
        if (font) ImGui::PushFont(font);
        const int shown = (index >= 0 && index < static_cast<int>(labels.size())) ? index : 0;
        // Captured before BeginCombo: while open, the current window becomes the popup.
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 r0 = ImGui::GetCursorScreenPos();
        const float frameH = ImGui::GetFrameHeight();
        const ImU32 chevronCol = ImGui::GetColorU32(ImGuiCol_Text, 0.65f);

        const bool open = ImGui::BeginCombo(id, labels.empty() ? "" : labels[shown].c_str(), ImGuiComboFlags_NoArrowButton);
        {
            // Thin chevron instead of ImGui's solid arrow button
            const ImVec2 c(r0.x + width - 20.0f, floorf(r0.y + frameH * 0.5f));
            const float s = 4.5f;
            const float d = open ? -2.5f : 2.5f;
            dl->AddLine(ImVec2(c.x - s, c.y - d), ImVec2(c.x, c.y + d), chevronCol, 1.8f);
            dl->AddLine(ImVec2(c.x, c.y + d), ImVec2(c.x + s, c.y - d), chevronCol, 1.8f);
        }
        if (open)
        {
            for (int i = 0; i < static_cast<int>(labels.size()); ++i)
            {
                const bool selected = (i == index);
                if (ImGui::Selectable(labels[i].c_str(), selected, 0, ImVec2(0.0f, 26.0f)))
                {
                    index = i;
                    changed = true;
                }
                if (selected)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (font) ImGui::PopFont();
        return changed;
    }
}

void SetupModal::Open() noexcept
{
    pendingConfig_ = GameSettings::Load();
    isOpen_ = true;
    activeTab_ = 0;
    anim_["__open"] = 0.0f;
    Logger::Log("SetupModal: Opened (Current settings: " +
        std::to_string(pendingConfig_.widthPixel) + "x" + std::to_string(pendingConfig_.heightPixel) +
        ", fs=" + std::to_string(pendingConfig_.fullScreen ? 1 : 0) + ").");
}

void SetupModal::Close() noexcept
{
    isOpen_ = false;
    Logger::Log("SetupModal: Closed without saving.");
}

void SetupModal::SaveAndClose() noexcept
{
    Logger::Log("SetupModal: Saving to registry HKCU\\SOFTWARE\\Ntreev\\Trickster_NT\\Setup (" +
        std::to_string(pendingConfig_.widthPixel) + "x" + std::to_string(pendingConfig_.heightPixel) +
        ", fs=" + std::to_string(pendingConfig_.fullScreen ? 1 : 0) +
        ", freq=" + std::to_string(pendingConfig_.soundFrequency) +
        ", bit=" + std::to_string(pendingConfig_.soundBit) +
        ", ch=" + std::to_string(pendingConfig_.sample2D) +
        ", fmt=" + pendingConfig_.captureFormat +
        ", qual=" + pendingConfig_.captureQuality + ")...");

    bool ok = GameSettings::Save(pendingConfig_);
    if (ok)
    {
        Logger::Log("SetupModal: Successfully saved settings to registry.");
    }
    else
    {
        Logger::LogError("SetupModal: Errors reported while saving to registry.");
    }

    isOpen_ = false;
}

void SetupModal::ResetToDefaults() noexcept
{
    pendingConfig_ = GameSettings::GetDefaults();
    Logger::Log("SetupModal: Reset pending settings to defaults.");
}

void SetupModal::SetSuggestedResolution() noexcept
{
    const auto sug = GameSettings::GetSuggestedResolution();
    pendingConfig_.widthPixel = sug.width;
    pendingConfig_.heightPixel = sug.height;
    Logger::Log("SetupModal: Applied suggested resolution (" + sug.label + ").");
}

float SetupModal::Animate(const std::string& key, bool on, float speed) noexcept
{
    float& v = anim_[key];
    const float dt = (std::min)(ImGui::GetIO().DeltaTime, 0.1f);
    v += ((on ? 1.0f : 0.0f) - v) * (std::min)(1.0f, dt * speed);
    if (fabsf(v - (on ? 1.0f : 0.0f)) < 0.002f)
        v = on ? 1.0f : 0.0f;
    return v;
}

bool SetupModal::Button(const char* id, const char* label, const ImVec2& pos, const ImVec2& size,
                        ButtonKind kind, ImFont* font) noexcept
{
    ImGui::SetCursorPos(pos);
    ImGui::PushID(id);
    const bool pressed = ImGui::InvisibleButton("##btn", size);
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    ImGui::PopID();

    if (hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    const float anim = Animate(id, hovered);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    const float rounding = size.y >= 48.0f ? theme::RadiusMd : theme::RadiusSm;

    ImU32 fill = 0;
    ImU32 border = 0;
    ImU32 text = theme::Text;
    switch (kind)
    {
    case ButtonKind::Primary:
    {
        fill = held ? theme::PrimaryPressed : BlendCol(theme::Primary, theme::PrimaryHover, anim);
        text = theme::OnPrimary;
        const int a = 50 + static_cast<int>(anim * 40.0f);
        dl->AddRectFilled(ImVec2(p0.x + 4.0f, p0.y + 6.0f), ImVec2(p1.x - 4.0f, p1.y + 4.0f), WithAlpha(theme::Primary, a), rounding);
        break;
    }
    case ButtonKind::Secondary:
        fill = held ? theme::PrimarySoft : BlendCol(theme::Surface, theme::SurfaceAlt, anim);
        border = BlendCol(theme::BorderStrong, theme::Primary, anim * 0.7f);
        break;
    case ButtonKind::Ghost:
        fill = BlendCol(WithAlpha(theme::PrimarySoft, 0), theme::PrimarySoft, held ? 1.0f : anim);
        text = BlendCol(theme::TextMuted, theme::Text, anim);
        break;
    case ButtonKind::Chrome:
        fill = BlendCol(theme::Chrome, theme::PrimarySoft, held ? 1.0f : anim);
        text = theme::TextMuted;
        break;
    }

    if ((fill >> IM_COL32_A_SHIFT) & 0xFF)
        dl->AddRectFilled(p0, p1, fill, rounding);
    if (border)
        dl->AddRect(p0, p1, border, rounding, 0, 1.0f);

    if (label && *label)
    {
        if (font) ImGui::PushFont(font);
        const std::string shown = FitText(label, size.x - 12.0f);
        const ImVec2 ts = ImGui::CalcTextSize(shown.c_str());
        dl->AddText(ImVec2(floorf(p0.x + (size.x - ts.x) * 0.5f), floorf(p0.y + (size.y - ts.y) * 0.5f)), text, shown.c_str());
        if (font) ImGui::PopFont();
    }
    return pressed;
}

bool SetupModal::CloseButton(const ImVec2& pos, float size) noexcept
{
    const bool pressed = Button("##settings_close", "", pos, ImVec2(size, size), ButtonKind::Chrome, nullptr);
    const float anim = anim_["##settings_close"];
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 c(p0.x + size * 0.5f, p0.y + size * 0.5f);
    const float s = 5.0f;
    const ImU32 col = BlendCol(theme::TextMuted, theme::Text, anim);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddLine(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), col, 1.6f);
    dl->AddLine(ImVec2(c.x + s, c.y - s), ImVec2(c.x - s, c.y + s), col, 1.6f);
    return pressed;
}

void SetupModal::Tabs(const ImVec2& pos, float width, ImFont* font) noexcept
{
    const std::string titles[4] = {
        lang::GetString("settings_tab_video"),
        lang::GetString("settings_tab_audio"),
        lang::GetString("settings_tab_graphics"),
        lang::GetString("settings_tab_language"),
    };

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetWindowPos();
    const ImVec2 p0(origin.x + pos.x, origin.y + pos.y);
    dl->AddRectFilled(p0, ImVec2(p0.x + width, p0.y + kTabsH), theme::Chrome, theme::RadiusSm + 2.0f);

    // Segments share the free space equally on top of their text, so long labels
    // (pt-br "Graficos e captura") keep their full width instead of being cut.
    const float inner = 4.0f;
    const float avail = width - inner * 2.0f;
    float textW[4];
    float sum = 0.0f;
    for (int i = 0; i < 4; ++i)
    {
        textW[i] = TextWidth(font, titles[i]);
        sum += textW[i];
    }
    const bool proportional = sum + 4 * 16.0f <= avail;
    const float extra = proportional ? (avail - sum) / 4.0f : 0.0f;

    float x = pos.x + inner;
    for (int i = 0; i < 4; ++i)
    {
        const float segW = proportional ? textW[i] + extra : avail / 4.0f;
        const ImVec2 segPos(x, pos.y + inner);
        const ImVec2 segSize(segW, kTabsH - inner * 2.0f);
        const std::string id = "##settings_tab_" + std::to_string(i);

        ImGui::SetCursorPos(segPos);
        if (ImGui::InvisibleButton(id.c_str(), segSize))
            activeTab_ = i;
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

        const bool active = (activeTab_ == i);
        const float sel = Animate(id + "_sel", active, 18.0f);
        const float hov = Animate(id, hovered && !active);
        const ImVec2 s0 = ImGui::GetItemRectMin();
        const ImVec2 s1 = ImGui::GetItemRectMax();

        if (sel > 0.0f)
        {
            dl->AddRectFilled(ImVec2(s0.x, s0.y + 1.0f), ImVec2(s1.x, s1.y + 1.5f), WithAlpha(theme::Shadow, static_cast<int>(40 * sel)), theme::RadiusSm);
            dl->AddRectFilled(s0, s1, WithAlpha(theme::Surface, static_cast<int>(255 * sel)), theme::RadiusSm);
        }
        else if (hov > 0.0f)
        {
            dl->AddRectFilled(s0, s1, WithAlpha(theme::Surface, static_cast<int>(130 * hov)), theme::RadiusSm);
        }

        const ImU32 textCol = BlendCol(BlendCol(theme::TextMuted, theme::Text, hov), theme::Primary, sel);
        if (font) ImGui::PushFont(font);
        const std::string shown = FitText(titles[i], segW - 12.0f);
        const ImVec2 ts = ImGui::CalcTextSize(shown.c_str());
        dl->AddText(ImVec2(floorf(s0.x + (segW - ts.x) * 0.5f), floorf(s0.y + (segSize.y - ts.y) * 0.5f)), textCol, shown.c_str());
        if (font) ImGui::PopFont();

        x += segW;
    }
}

bool SetupModal::ToggleRow(const char* id, const char* label, const char* hint, bool* value,
                           const ImVec2& pos, float width, float height, const Fonts& fonts) noexcept
{
    ImGui::SetCursorPos(pos);
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(width, height));
    const bool hovered = ImGui::IsItemHovered();
    if (hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (pressed)
        *value = !*value;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();

    const float hov = Animate(std::string(id) + "_hov", hovered);
    if (hov > 0.0f)
        dl->AddRectFilled(ImVec2(p0.x + 4.0f, p0.y + 4.0f), ImVec2(p1.x - 4.0f, p1.y - 4.0f),
                          WithAlpha(theme::SurfaceAlt, static_cast<int>(255 * hov)), theme::RadiusSm);

    // Switch
    const float sw = 40.0f, sh = 22.0f;
    const ImVec2 t0(p1.x - 16.0f - sw, floorf(p0.y + (height - sh) * 0.5f));
    const ImVec2 t1(t0.x + sw, t0.y + sh);
    const float on = Animate(std::string(id) + "_on", *value, 16.0f);
    dl->AddRectFilled(t0, t1, BlendCol(theme::BorderStrong, theme::Primary, on), sh * 0.5f);
    const float r = sh * 0.5f - 3.0f;
    const ImVec2 knob(t0.x + 3.0f + r + (sw - 6.0f - 2.0f * r) * on, t0.y + sh * 0.5f);
    dl->AddCircleFilled(ImVec2(knob.x, knob.y + 1.0f), r, WithAlpha(theme::Text, 40), 20);
    dl->AddCircleFilled(knob, r, theme::Surface, 20);

    // Text
    const float textX = p0.x + 16.0f;
    const float textMaxW = (t0.x - 16.0f) - textX;
    ImFont* labelFont = Or(fonts.body, fonts.label);
    if (hint && *hint)
    {
        PaintText(dl, labelFont, ImVec2(textX, p0.y + 10.0f), theme::Text, label, textMaxW);
        PaintText(dl, fonts.caption, ImVec2(textX, p0.y + 32.0f), theme::TextMuted, hint, textMaxW);
    }
    else
    {
        if (labelFont) ImGui::PushFont(labelFont);
        const float th = ImGui::GetFontSize();
        if (labelFont) ImGui::PopFont();
        PaintText(dl, labelFont, ImVec2(textX, p0.y + (height - th) * 0.5f), theme::Text, label, textMaxW);
    }
    return pressed;
}

void SetupModal::RenderVideoTab(const ImVec2& o, float width, const Fonts& fonts) noexcept
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos();

    // Header row: label + "Detect" button
    PaintText(dl, fonts.label, ImVec2(wp.x + o.x, wp.y + o.y + 4.0f), theme::Text, lang::GetString("settings_resolution"), width - 140.0f);

    const std::string detect = lang::GetString("settings_suggested_btn");
    const float detectW = (std::max)(96.0f, TextWidth(fonts.label, detect) + 32.0f);
    if (Button("##settings_detect", detect.c_str(), ImVec2(o.x + width - detectW, o.y - 2.0f), ImVec2(detectW, 30.0f),
               ButtonKind::Secondary, fonts.label))
    {
        SetSuggestedResolution();
    }
    if (ImGui::IsItemHovered())
    {
        const auto sug = GameSettings::GetSuggestedResolution();
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 6.0f));
        ImGui::SetTooltip("%s", sug.label.c_str());
        ImGui::PopStyleVar();
    }

    // Resolution dropdown
    std::vector<ResolutionOption> resolutions = GameSettings::GetSupportedResolutions();
    int current = -1;
    for (size_t i = 0; i < resolutions.size(); ++i)
    {
        if (resolutions[i].width == pendingConfig_.widthPixel && resolutions[i].height == pendingConfig_.heightPixel)
        {
            current = static_cast<int>(i);
            break;
        }
    }
    if (current < 0 && pendingConfig_.widthPixel > 0 && pendingConfig_.heightPixel > 0)
    {
        ResolutionOption custom;
        custom.width = pendingConfig_.widthPixel;
        custom.height = pendingConfig_.heightPixel;
        custom.label = std::to_string(custom.width) + " x " + std::to_string(custom.height) +
                       " (" + lang::GetString("settings_custom_res") + ")";
        resolutions.push_back(custom);
        current = static_cast<int>(resolutions.size() - 1);
    }
    if (current < 0)
        current = 0;

    std::vector<std::string> labels;
    labels.reserve(resolutions.size());
    for (const auto& r : resolutions)
        labels.push_back(r.label);

    {
        ComboStyle style;
        if (Dropdown("##resolution_combo", labels, current, ImVec2(o.x, o.y + 36.0f), width, fonts.body) &&
            current < static_cast<int>(resolutions.size()))
        {
            pendingConfig_.widthPixel = resolutions[current].width;
            pendingConfig_.heightPixel = resolutions[current].height;
        }
    }

    PaintText(dl, fonts.caption, ImVec2(wp.x + o.x + 2.0f, wp.y + o.y + 84.0f), theme::TextMuted,
             lang::GetString("settings_resolution_tip"), width - 4.0f, true);

    // Toggles
    const float listY = o.y + 128.0f;
    DrawList(dl, ImVec2(wp.x + o.x, wp.y + listY), width, 1);
    ToggleRow("##toggle_fullscreen", lang::GetString("settings_fullscreen").c_str(),
              lang::GetString("settings_fullscreen_hint").c_str(), &pendingConfig_.fullScreen,
              ImVec2(o.x, listY), width, kRowH, fonts);
}

void SetupModal::RenderAudioTab(const ImVec2& o, float width, const Fonts& fonts) noexcept
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos();

    DrawList(dl, ImVec2(wp.x + o.x, wp.y + o.y), width, 2);
    ToggleRow("##toggle_sound", lang::GetString("settings_sound_enable").c_str(),
              lang::GetString("settings_sound_hint").c_str(), &pendingConfig_.useSound,
              ImVec2(o.x, o.y), width, kRowH, fonts);
    ToggleRow("##toggle_stereo", lang::GetString("settings_sound_stereo").c_str(), nullptr,
              &pendingConfig_.soundStereo, ImVec2(o.x, o.y + kRowH), width, kRowH, fonts);

    const float gap = 16.0f;
    const float colW = (width - gap) * 0.5f;
    const float labelY = o.y + 2.0f * kRowH + 22.0f;
    PaintText(dl, fonts.label, ImVec2(wp.x + o.x, wp.y + labelY), theme::Text, lang::GetString("settings_sound_freq"), colW);
    PaintText(dl, fonts.label, ImVec2(wp.x + o.x + colW + gap, wp.y + labelY), theme::Text, lang::GetString("settings_sound_bit"), colW);

    ComboStyle style;
    const std::vector<std::string> freq = { lang::GetString("settings_freq_high"), lang::GetString("settings_freq_low") };
    int freqIdx = (pendingConfig_.soundFrequency == 22050) ? 1 : 0;
    if (Dropdown("##freq_combo", freq, freqIdx, ImVec2(o.x, labelY + 26.0f), colW, fonts.body))
        pendingConfig_.soundFrequency = (freqIdx == 1) ? 22050 : 44100;

    const std::vector<std::string> bits = { lang::GetString("settings_bit_high"), lang::GetString("settings_bit_low") };
    int bitIdx = (pendingConfig_.soundBit == 8) ? 1 : 0;
    if (Dropdown("##bit_combo", bits, bitIdx, ImVec2(o.x + colW + gap, labelY + 26.0f), colW, fonts.body))
        pendingConfig_.soundBit = (bitIdx == 1) ? 8 : 16;
}

void SetupModal::RenderGraphicsTab(const ImVec2& o, float width, const Fonts& fonts) noexcept
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos();

    DrawList(dl, ImVec2(wp.x + o.x, wp.y + o.y), width, 2);
    ToggleRow("##toggle_3d", lang::GetString("settings_3d_effect").c_str(),
              lang::GetString("settings_3d_hint").c_str(), &pendingConfig_.use3dEffect,
              ImVec2(o.x, o.y), width, kRowH, fonts);
    ToggleRow("##toggle_map", lang::GetString("settings_map_effect").c_str(),
              lang::GetString("settings_map_hint").c_str(), &pendingConfig_.useMapEffect,
              ImVec2(o.x, o.y + kRowH), width, kRowH, fonts);

    const float gap = 16.0f;
    const float colW = (width - gap) * 0.5f;
    const float labelY = o.y + 2.0f * kRowH + 22.0f;
    PaintText(dl, fonts.label, ImVec2(wp.x + o.x, wp.y + labelY), theme::Text, lang::GetString("settings_capture_format"), colW);
    PaintText(dl, fonts.label, ImVec2(wp.x + o.x + colW + gap, wp.y + labelY), theme::Text, lang::GetString("settings_capture_quality"), colW);

    ComboStyle style;
    static const char* kFormats[2] = { "JPG", "BMP" };
    const std::vector<std::string> formats = { kFormats[0], kFormats[1] };
    int fmtIdx = (_stricmp(pendingConfig_.captureFormat.c_str(), "BMP") == 0) ? 1 : 0;
    if (Dropdown("##fmt_combo", formats, fmtIdx, ImVec2(o.x, labelY + 26.0f), colW, fonts.body))
        pendingConfig_.captureFormat = kFormats[fmtIdx];

    // Registry values stay in English; only the shown labels are translated.
    static const char* kQualities[4] = { "Low", "Middle", "High", "Very High" };
    const std::vector<std::string> qualities = {
        lang::GetString("settings_quality_low"), lang::GetString("settings_quality_middle"),
        lang::GetString("settings_quality_high"), lang::GetString("settings_quality_very_high"),
    };
    int qualIdx = 3;
    for (int q = 0; q < 4; ++q)
    {
        if (_stricmp(pendingConfig_.captureQuality.c_str(), kQualities[q]) == 0)
        {
            qualIdx = q;
            break;
        }
    }
    const bool isBmp = (fmtIdx == 1);
    ImGui::BeginDisabled(isBmp);
    if (Dropdown("##qual_combo", qualities, qualIdx, ImVec2(o.x + colW + gap, labelY + 26.0f), colW, fonts.body))
        pendingConfig_.captureQuality = kQualities[qualIdx];
    ImGui::EndDisabled();
    if (isBmp)
    {
        PaintText(dl, fonts.caption, ImVec2(wp.x + o.x + colW + gap + 2.0f, wp.y + labelY + 72.0f), theme::TextMuted,
                 lang::GetString("settings_quality_hint"), colW - 4.0f);
    }
}

void SetupModal::RenderLanguageTab(const ImVec2& o, float width, const Fonts& fonts) noexcept
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos();

    PaintText(dl, fonts.label, ImVec2(wp.x + o.x, wp.y + o.y), theme::Text, lang::GetString("settings_lang_label"), width);
    PaintText(dl, fonts.caption, ImVec2(wp.x + o.x, wp.y + o.y + 22.0f), theme::TextMuted, lang::GetString("settings_lang_hint"), width);

    const std::string currentLang = lang::GetCurrentLanguage();
    const auto languages = lang::GetAvailableLanguages();
    const float rowH = 50.0f;
    float y = o.y + 52.0f;

    for (size_t i = 0; i < languages.size(); ++i)
    {
        const auto& info = languages[i];
        const std::string id = "##lang_row_" + info.code;
        const bool selected = (currentLang == info.code);

        ImGui::SetCursorPos(ImVec2(o.x, y));
        const bool pressed = ImGui::InvisibleButton(id.c_str(), ImVec2(width, rowH));
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const float hov = Animate(id, hovered && !selected);
        const float sel = Animate(id + "_sel", selected, 18.0f);

        const ImVec2 p0 = ImGui::GetItemRectMin();
        const ImVec2 p1 = ImGui::GetItemRectMax();
        const ImU32 fill = BlendCol(BlendCol(theme::Surface, theme::SurfaceHover, hov), theme::SurfaceAlt, sel);
        const ImU32 border = BlendCol(BlendCol(theme::Border, theme::BorderStrong, hov), theme::Primary, sel);
        dl->AddRectFilled(p0, p1, fill, theme::RadiusSm + 2.0f);
        dl->AddRect(p0, p1, border, theme::RadiusSm + 2.0f, 0, selected ? 1.5f : 1.0f);

        // Radio indicator
        const ImVec2 c(p1.x - 26.0f, p0.y + rowH * 0.5f);
        if (sel > 0.5f)
        {
            dl->AddCircleFilled(c, 10.0f, theme::Primary, 24);
            dl->AddLine(ImVec2(c.x - 4.5f, c.y + 0.5f), ImVec2(c.x - 1.5f, c.y + 3.5f), theme::OnPrimary, 2.0f);
            dl->AddLine(ImVec2(c.x - 1.5f, c.y + 3.5f), ImVec2(c.x + 4.5f, c.y - 3.0f), theme::OnPrimary, 2.0f);
        }
        else
        {
            dl->AddCircle(c, 9.5f, BlendCol(theme::BorderStrong, theme::Primary, hov * 0.6f), 24, 1.5f);
        }

        const float textMaxW = width - 16.0f - 52.0f;
        PaintText(dl, fonts.label, ImVec2(p0.x + 16.0f, p0.y + 8.0f), theme::Text, info.displayName, textMaxW);
        std::string code = info.code;
        std::transform(code.begin(), code.end(), code.begin(), [](unsigned char ch) { return static_cast<char>(toupper(ch)); });
        PaintText(dl, fonts.caption, ImVec2(p0.x + 16.0f, p0.y + 28.0f), theme::TextMuted, code, textMaxW);

        if (pressed && !selected)
        {
            lang::SetLanguage(info.code);
            if (LauncherState::fileProgress.load(std::memory_order_relaxed) >= 1.0f)
            {
                std::lock_guard<std::mutex> lock(LauncherState::fileStringMutex);
                LauncherState::fileString = lang::GetString("launcher_worker_complete");
            }
        }
        y += rowH + 8.0f;
    }
}

void SetupModal::Render(const Fonts& fontsIn, const ImVec2& parentSize) noexcept
{
    if (!isOpen_)
        return;

    Fonts fonts = fontsIn;
    fonts.label = Or(fonts.label, fonts.body);
    fonts.caption = Or(fonts.caption, fonts.body);
    fonts.title = Or(fonts.title, fonts.label);

    // Full-size overlay window: dims the launcher and keeps it from reacting to the mouse.
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(parentSize);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                                   ImGuiWindowFlags_NoScrollWithMouse;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const bool visible = ImGui::Begin("##SetupModalWindow", nullptr, nullptr, flags);
    ImGui::PopStyleVar(2);

    if (visible)
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 wp = ImGui::GetWindowPos();
        const float appear = Animate("__open", true, 16.0f);

        // Scrim
        dl->AddRectFilled(wp, ImVec2(wp.x + parentSize.x, wp.y + parentSize.y),
                          WithAlpha(theme::Scrim, static_cast<int>(((theme::Scrim >> IM_COL32_A_SHIFT) & 0xFF) * appear)),
                          theme::WindowRounding);

        // Card (slides up a few pixels while fading in)
        const float cx = floorf((parentSize.x - kModalW) * 0.5f);
        const float cy = floorf((parentSize.y - kModalH) * 0.5f + (1.0f - appear) * 10.0f);
        const ImVec2 c0(wp.x + cx, wp.y + cy);
        const ImVec2 c1(c0.x + kModalW, c0.y + kModalH);

        for (int i = 0; i < 6; ++i)
        {
            const float spread = 2.0f + i * 4.0f;
            const int alpha = static_cast<int>((16 - i * 2) * appear);
            dl->AddRectFilled(ImVec2(c0.x - spread, c0.y - spread + 6.0f + i * 2.0f),
                              ImVec2(c1.x + spread, c1.y + spread + 6.0f + i * 2.0f),
                              WithAlpha(theme::Shadow, alpha), theme::RadiusLg + spread);
        }
        dl->AddRectFilled(c0, c1, theme::Surface, theme::RadiusLg);
        dl->AddRect(c0, c1, theme::Border, theme::RadiusLg, 0, 1.0f);

        // Header
        const float closeSize = 32.0f;
        PaintText(dl, fonts.title, ImVec2(c0.x + kPad, c0.y + 20.0f), theme::Text, lang::GetString("settings_title"),
                 kModalW - kPad * 2.0f - closeSize - 12.0f);
        PaintText(dl, fonts.caption, ImVec2(c0.x + kPad, c0.y + 50.0f), theme::TextMuted, lang::GetString("settings_subtitle"),
                 kModalW - kPad * 2.0f - closeSize - 12.0f);
        if (CloseButton(ImVec2(cx + kModalW - kPad - closeSize, cy + 20.0f), closeSize))
            Close();

        // Tabs + content
        const float contentW = kModalW - kPad * 2.0f;
        Tabs(ImVec2(cx + kPad, cy + kTabsY), contentW, fonts.label);

        const ImVec2 contentOrigin(cx + kPad, cy + kContentY);
        switch (activeTab_)
        {
        case 0: RenderVideoTab(contentOrigin, contentW, fonts); break;
        case 1: RenderAudioTab(contentOrigin, contentW, fonts); break;
        case 2: RenderGraphicsTab(contentOrigin, contentW, fonts); break;
        default: RenderLanguageTab(contentOrigin, contentW, fonts); break;
        }

        // Footer
        const float footerTop = kModalH - kFooterH;
        dl->AddLine(ImVec2(c0.x, floorf(c0.y + footerTop) + 0.5f), ImVec2(c1.x, floorf(c0.y + footerTop) + 0.5f), theme::Border, 1.0f);

        const float btnH = 40.0f;
        const float btnY = cy + footerTop + (kFooterH - btnH) * 0.5f;
        const std::string saveText = lang::GetString("settings_save");
        const std::string cancelText = lang::GetString("settings_cancel");
        const std::string defaultsText = lang::GetString("settings_defaults");
        const float saveW = (std::max)(120.0f, TextWidth(fonts.label, saveText) + 40.0f);
        const float cancelW = (std::max)(110.0f, TextWidth(fonts.label, cancelText) + 40.0f);
        const float defaultsW = TextWidth(fonts.label, defaultsText) + 32.0f;

        bool save = false, cancel = false, defaults = false;
        if (Button("##btn_settings_defaults", defaultsText.c_str(), ImVec2(cx + kPad - 8.0f, btnY), ImVec2(defaultsW, btnH),
                   ButtonKind::Ghost, fonts.label))
            defaults = true;
        if (Button("##btn_settings_cancel", cancelText.c_str(), ImVec2(cx + kModalW - kPad - saveW - 10.0f - cancelW, btnY),
                   ImVec2(cancelW, btnH), ButtonKind::Secondary, fonts.label))
            cancel = true;
        if (Button("##btn_settings_save", saveText.c_str(), ImVec2(cx + kModalW - kPad - saveW, btnY), ImVec2(saveW, btnH),
                   ButtonKind::Primary, fonts.label))
            save = true;

        if (!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            cancel = true;

        if (defaults)
            ResetToDefaults();
        if (cancel)
            Close();
        else if (save)
            SaveAndClose();
    }
    ImGui::End();
}

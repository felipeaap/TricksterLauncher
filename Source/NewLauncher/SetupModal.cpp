#include "SetupModal.h"
#include "Language.h"
#include "Logger.h"
#include "LauncherState.h"
#include <algorithm>
#include <cmath>

namespace
{
    ImU32 BlendCol(ImU32 col1, ImU32 col2, float t) noexcept
    {
        t = (std::max)(0.0f, (std::min)(1.0f, t));
        const int r1 = (col1 >> IM_COL32_R_SHIFT) & 0xFF;
        const int g1 = (col1 >> IM_COL32_G_SHIFT) & 0xFF;
        const int b1 = (col1 >> IM_COL32_B_SHIFT) & 0xFF;
        const int a1 = (col1 >> IM_COL32_A_SHIFT) & 0xFF;

        const int r2 = (col2 >> IM_COL32_R_SHIFT) & 0xFF;
        const int g2 = (col2 >> IM_COL32_G_SHIFT) & 0xFF;
        const int b2 = (col2 >> IM_COL32_B_SHIFT) & 0xFF;
        const int a2 = (col2 >> IM_COL32_A_SHIFT) & 0xFF;

        const int r = static_cast<int>(r1 + (r2 - r1) * t);
        const int g = static_cast<int>(g1 + (g2 - g1) * t);
        const int b = static_cast<int>(b1 + (b2 - b1) * t);
        const int a = static_cast<int>(a1 + (a2 - a1) * t);

        return IM_COL32(r, g, b, a);
    }
}

void SetupModal::Open() noexcept
{
    pendingConfig_ = GameSettings::Load();
    isOpen_ = true;
    activeTab_ = 0;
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

bool SetupModal::SetupButton(
    const char* id,
    const char* label,
    const ImVec2& size,
    ImU32 accentColor,
    bool isPrimaryCTA,
    bool isCheckIcon,
    bool isExitIcon) noexcept
{
    ImGui::PushID(id);
    const bool invisiblePressed = ImGui::InvisibleButton("##sbtn", size);
    const bool itemClicked = ImGui::IsItemClicked();
    const bool pressed = invisiblePressed || itemClicked;
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();

    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImGuiIO& io = ImGui::GetIO();
    float dt = io.DeltaTime;
    if (dt <= 0.0f) dt = 1.0f / 60.0f;
    if (dt > 0.1f) dt = 0.1f;

    float& hoverVal = buttonHover_[id];
    const float targetHover = hovered ? 1.0f : 0.0f;
    hoverVal += (targetHover - hoverVal) * (1.0f - expf(-18.0f * dt));

    const float rounding = (std::min)(size.y * 0.5f, 16.0f);
    const float yOffset = held ? 1.0f : 0.0f;
    const ImVec2 drawP0(p0.x, p0.y + yOffset);
    const ImVec2 drawP1(p1.x, p1.y + yOffset);

    if (isPrimaryCTA)
    {
        // Royal Blue CTA Button (Save)
        const float shadowH = held ? 1.0f : 3.0f;
        dl->AddRectFilled(
            ImVec2(p0.x + 1.0f, p0.y + 2.0f),
            ImVec2(p1.x - 1.0f, p1.y + shadowH),
            IM_COL32(30, 64, 175, 50),
            rounding);

        const ImU32 baseTop = IM_COL32(37, 99, 235, 255);
        const ImU32 baseBottom = IM_COL32(29, 78, 216, 255);
        const ImU32 hovTop = IM_COL32(59, 130, 246, 255);
        const ImU32 hovBottom = IM_COL32(37, 99, 235, 255);

        ImU32 colTop = BlendCol(baseTop, hovTop, hoverVal);
        ImU32 colBottom = BlendCol(baseBottom, hovBottom, hoverVal);
        if (held)
        {
            colTop = IM_COL32(30, 64, 175, 255);
            colBottom = IM_COL32(29, 78, 216, 255);
        }

        dl->AddRectFilled(drawP0, drawP1, colBottom, rounding);
        dl->AddRectFilled(drawP0, ImVec2(drawP1.x, drawP0.y + size.y * 0.5f), colTop, rounding, ImDrawFlags_RoundCornersTop);
        dl->AddRect(drawP0, drawP1, IM_COL32(191, 219, 254, 230), rounding, 0, 1.2f);

        // Icon + Label
        ImVec2 textSize = (label && *label) ? ImGui::CalcTextSize(label) : ImVec2(0, 0);
        const float iconW = isCheckIcon ? 14.0f : 0.0f;
        const float totalW = textSize.x + (isCheckIcon ? (iconW + 6.0f) : 0.0f);
        const float textStartX = p0.x + (size.x - totalW) * 0.5f;
        const float centerY = p0.y + size.y * 0.5f + yOffset;

        if (isCheckIcon)
        {
            // Draw Checkmark
            const ImVec2 cPos(textStartX + iconW * 0.5f, centerY);
            dl->AddLine(ImVec2(cPos.x - 4.5f, cPos.y), ImVec2(cPos.x - 1.5f, cPos.y + 3.5f), IM_COL32(255, 255, 255, 255), 2.0f);
            dl->AddLine(ImVec2(cPos.x - 1.5f, cPos.y + 3.5f), ImVec2(cPos.x + 5.0f, cPos.y - 3.5f), IM_COL32(255, 255, 255, 255), 2.0f);
        }

        if (label && *label)
        {
            const float lblX = isCheckIcon ? (textStartX + iconW + 6.0f) : (p0.x + (size.x - textSize.x) * 0.5f);
            const float lblY = p0.y + (size.y - textSize.y) * 0.5f + yOffset;
            dl->AddText(ImVec2(lblX + 0.5f, lblY + 1.0f), IM_COL32(15, 23, 42, 160), label);
            dl->AddText(ImVec2(lblX, lblY), IM_COL32(255, 255, 255, 255), label);
        }
    }
    else if (isExitIcon && (!label || strcmp(label, "X") == 0))
    {
        // Close 'X' Button at top-right
        const ImU32 bgCol = hovered ? IM_COL32(254, 226, 226, 255) : IM_COL32(241, 245, 249, 255);
        const ImU32 iconCol = hovered ? IM_COL32(220, 38, 38, 255) : IM_COL32(100, 116, 139, 255);
        dl->AddRectFilled(drawP0, drawP1, bgCol, rounding);
        dl->AddRect(drawP0, drawP1, hovered ? IM_COL32(248, 113, 113, 200) : IM_COL32(226, 232, 240, 200), rounding, 0, 1.0f);

        const float midX = (drawP0.x + drawP1.x) * 0.5f;
        const float midY = (drawP0.y + drawP1.y) * 0.5f;
        const float s = 4.5f;
        dl->AddLine(ImVec2(midX - s, midY - s), ImVec2(midX + s, midY + s), iconCol, 1.8f);
        dl->AddLine(ImVec2(midX + s, midY - s), ImVec2(midX - s, midY + s), iconCol, 1.8f);
    }
    else
    {
        // Standard / Secondary Pill Button (Tabs, Cancel, Defaults)
        const float shadowH = held ? 0.5f : 2.0f;
        dl->AddRectFilled(
            ImVec2(p0.x, p0.y + 1.0f),
            ImVec2(p1.x, p1.y + shadowH),
            IM_COL32(50, 80, 120, 25),
            rounding);

        const ImU32 normFill = IM_COL32(255, 255, 255, 255);
        const ImU32 hovFill = (accentColor == IM_COL32(37, 99, 235, 255))
            ? IM_COL32(239, 246, 255, 255)
            : IM_COL32(248, 250, 252, 255);

        const ImU32 baseFill = BlendCol(normFill, hovFill, hoverVal);
        const ImU32 borderCol = (accentColor == IM_COL32(37, 99, 235, 255))
            ? IM_COL32(37, 99, 235, 255)
            : BlendCol(IM_COL32(203, 213, 225, 255), IM_COL32(148, 163, 184, 255), hoverVal);

        dl->AddRectFilled(drawP0, drawP1, baseFill, rounding);
        dl->AddRect(drawP0, drawP1, borderCol, rounding, 0, (accentColor == IM_COL32(37, 99, 235, 255)) ? 1.6f : 1.0f);

        // Icon + Label
        ImVec2 textSize = (label && *label) ? ImGui::CalcTextSize(label) : ImVec2(0, 0);
        const float iconW = isExitIcon ? 14.0f : 0.0f;
        const float totalW = textSize.x + (isExitIcon ? (iconW + 6.0f) : 0.0f);
        const float textStartX = p0.x + (size.x - totalW) * 0.5f;
        const float centerY = p0.y + size.y * 0.5f + yOffset;

        const ImU32 textCol = (accentColor == IM_COL32(37, 99, 235, 255))
            ? IM_COL32(29, 78, 216, 255)
            : BlendCol(IM_COL32(51, 65, 85, 255), IM_COL32(15, 23, 42, 255), hoverVal);

        if (isExitIcon)
        {
            // Exit power / close circle
            const ImVec2 cPos(textStartX + iconW * 0.5f, centerY);
            dl->AddCircle(cPos, 4.0f, textCol, 12, 1.4f);
            dl->AddLine(ImVec2(cPos.x, cPos.y - 4.5f), ImVec2(cPos.x, cPos.y - 1.0f), textCol, 1.4f);
        }

        if (label && *label)
        {
            const float lblX = isExitIcon ? (textStartX + iconW + 6.0f) : (p0.x + (size.x - textSize.x) * 0.5f);
            const float lblY = p0.y + (size.y - textSize.y) * 0.5f + yOffset;
            dl->AddText(ImVec2(lblX, lblY), textCol, label);
        }
    }

    if (hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    ImGui::PopID();
    return pressed;
}

bool SetupModal::YellowPillButton(const char* id, const char* label, const ImVec2& size) noexcept
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::PushID(id);

    const bool invisiblePressed = ImGui::InvisibleButton("##ypbtn", size);
    const bool itemClicked = ImGui::IsItemClicked();
    const bool pressed = invisiblePressed || itemClicked;
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();

    if (hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();

    const float t = static_cast<float>(ImGui::GetTime());
    const float yOffset = active ? 1.0f : 0.0f;
    const float rounding = size.y * 0.5f;

    const ImVec2 drawP0(p0.x, p0.y + yOffset);
    const ImVec2 drawP1(p1.x, p1.y + yOffset);

    // Warm golden glow on hover
    if (hovered && !active)
    {
        const float pulseAlpha = (sinf(t * 5.0f) * 0.5f + 0.5f) * 60.0f + 70.0f;
        dl->AddRect(
            ImVec2(drawP0.x - 2.0f, drawP0.y - 2.0f),
            ImVec2(drawP1.x + 2.0f, drawP1.y + 2.0f),
            IM_COL32(245, 158, 11, static_cast<int>(pulseAlpha)),
            rounding + 2.0f, 0, 1.6f);
    }

    // Shadow
    const float shadowH = active ? 1.0f : 2.5f;
    dl->AddRectFilled(
        ImVec2(p0.x + 1.0f, p0.y + 1.5f),
        ImVec2(p1.x - 1.0f, p1.y + shadowH),
        IM_COL32(180, 83, 9, 50),
        rounding);

    // Amber / Yellow gradient
    const ImU32 colTop = hovered ? IM_COL32(254, 240, 138, 255) : IM_COL32(253, 224, 71, 255);
    const ImU32 colBottom = hovered ? IM_COL32(245, 158, 11, 255) : IM_COL32(217, 119, 6, 255);
    const ImU32 colBorder = hovered ? IM_COL32(245, 158, 11, 255) : IM_COL32(202, 138, 4, 255);

    dl->AddRectFilled(drawP0, drawP1, colBottom, rounding);
    dl->AddRectFilled(drawP0, ImVec2(drawP1.x, drawP0.y + size.y * 0.5f), colTop, rounding, ImDrawFlags_RoundCornersTop);
    dl->AddRect(drawP0, drawP1, colBorder, rounding, 0, 1.2f);

    if (label && *label)
    {
        const ImVec2 textSize = ImGui::CalcTextSize(label);
        const float textX = drawP0.x + (size.x - textSize.x) * 0.5f;
        const float textY = drawP0.y + (size.y - textSize.y) * 0.5f;

        dl->AddText(ImVec2(textX + 0.5f, textY + 1.0f), IM_COL32(255, 255, 255, 180), label);
        dl->AddText(ImVec2(textX, textY), IM_COL32(120, 53, 15, 255), label);
    }

    ImGui::PopID();
    return pressed;
}

void SetupModal::Render(ImFont* fontRegular, ImFont* fontBold, ImFont* fontSmall, const ImVec2& parentSize) noexcept
{
    if (!isOpen_)
        return;

    const float modalW = 492.0f;
    const float modalH = 432.0f;
    const float modalX = (parentSize.x - modalW) * 0.5f;
    const float modalY = (parentSize.y - modalH) * 0.5f;

    // Independent top-level ImGui window with Z-order priority (No background darkening, no stray lines)
    ImGui::SetNextWindowPos(ImVec2(modalX, modalY));
    ImGui::SetNextWindowSize(ImVec2(modalW, modalH));

    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration |
                                   ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoBackground |
                                   ImGuiWindowFlags_NoScrollbar |
                                   ImGuiWindowFlags_NoScrollWithMouse;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    if (ImGui::Begin("##SetupModalWindow", nullptr, nullptr, flags))
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 cardP0 = ImGui::GetWindowPos();
        const ImVec2 cardP1(cardP0.x + modalW, cardP0.y + modalH);
        const float cardRounding = 12.0f;

        // 1. Soft Card Drop Shadow (Unclipped, realistic multi-pass elevation shadow around the modal card)
        dl->PushClipRectFullScreen();
        const struct ShadowPass {
            float offsetX;
            float offsetY;
            float spread;
            int alpha;
        } shadowPasses[] = {
            { 0.0f, 18.0f, 24.0f,  8 },
            { 0.0f, 14.0f, 18.0f, 14 },
            { 0.0f, 10.0f, 13.0f, 22 },
            { 0.0f,  6.0f,  8.0f, 32 },
            { 0.0f,  3.0f,  4.0f, 45 },
            { 0.0f,  1.0f,  2.0f, 60 }
        };

        for (const auto& pass : shadowPasses)
        {
            dl->AddRectFilled(
                ImVec2(cardP0.x - pass.spread + pass.offsetX, cardP0.y - pass.spread + pass.offsetY),
                ImVec2(cardP1.x + pass.spread + pass.offsetX, cardP1.y + pass.spread + pass.offsetY),
                IM_COL32(0, 0, 0, pass.alpha),
                cardRounding + pass.spread);
        }
        dl->PopClipRect();

        // 2. Card Background & Subtle Border
        dl->AddRectFilled(cardP0, cardP1, IM_COL32(255, 255, 255, 255), cardRounding);
        dl->AddRect(cardP0, cardP1, IM_COL32(203, 213, 225, 255), cardRounding, 0, 1.0f);

        // 3. Header Background & Internal Separator Line (strictly within card bounds)
        const float headerH = 46.0f;
        dl->AddRectFilled(
            cardP0,
            ImVec2(cardP1.x, cardP0.y + headerH),
            IM_COL32(240, 246, 252, 255),
            cardRounding,
            ImDrawFlags_RoundCornersTop);
        dl->AddLine(
            ImVec2(cardP0.x, cardP0.y + headerH),
            ImVec2(cardP1.x, cardP0.y + headerH),
            IM_COL32(218, 228, 239, 255),
            1.0f);

        // Header Title
        if (fontBold) ImGui::PushFont(fontBold);
        dl->AddText(
            ImVec2(cardP0.x + 18.0f, cardP0.y + 8.0f),
            IM_COL32(15, 23, 42, 255),
            lang::GetString("settings_title").c_str());
        if (fontBold) ImGui::PopFont();

        if (fontSmall) ImGui::PushFont(fontSmall);
        dl->AddText(
            ImVec2(cardP0.x + 18.0f, cardP0.y + 26.0f),
            IM_COL32(100, 116, 139, 255),
            "HKCU\\SOFTWARE\\Ntreev\\Trickster_NT\\Setup");
        if (fontSmall) ImGui::PopFont();

        // Close 'X' Button at top-right of modal
        ImGui::SetCursorPos(ImVec2(modalW - 36.0f, 9.0f));
        if (SetupButton("##settings_close_x", "X", ImVec2(28.0f, 28.0f), IM_COL32(220, 38, 38, 255), false, false, true))
        {
            Close();
        }

        // 4. Tab Switchers
        const float tabY = headerH + 10.0f;
        const float tabH = 30.0f;
        const float tabW = (modalW - 36.0f - 24.0f) / 4.0f;

        const std::string tabTitles[4] = {
            lang::GetString("settings_tab_video"),
            lang::GetString("settings_tab_audio"),
            lang::GetString("settings_tab_graphics"),
            lang::GetString("settings_tab_language")
        };

        if (fontSmall) ImGui::PushFont(fontSmall);
        for (int i = 0; i < 4; ++i)
        {
            const float tabX = 18.0f + i * (tabW + 8.0f);
            ImGui::SetCursorPos(ImVec2(tabX, tabY));
            const bool isActiveTab = (activeTab_ == i);
            const std::string tabId = "##tab_btn_" + std::to_string(i);

            const ImU32 tabAccent = isActiveTab ? IM_COL32(37, 99, 235, 255) : IM_COL32(226, 232, 240, 255);
            if (SetupButton(tabId.c_str(), tabTitles[i].c_str(), ImVec2(tabW, tabH), tabAccent, isActiveTab))
            {
                activeTab_ = i;
            }
        }
        if (fontSmall) ImGui::PopFont();

        // 5. Content Area
        const float contentX = 18.0f;
        const float contentY = tabY + tabH + 12.0f;
        const float contentW = modalW - 36.0f;
        const float contentH = 250.0f;

        dl->AddRectFilled(
            ImVec2(cardP0.x + contentX, cardP0.y + contentY),
            ImVec2(cardP0.x + contentX + contentW, cardP0.y + contentY + contentH),
            IM_COL32(248, 250, 252, 255),
            8.0f);
        dl->AddRect(
            ImVec2(cardP0.x + contentX, cardP0.y + contentY),
            ImVec2(cardP0.x + contentX + contentW, cardP0.y + contentY + contentH),
            IM_COL32(226, 232, 240, 255),
            8.0f,
            0,
            1.0f);

        // Styling for inputs inside the content card
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 4.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 8.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 6.0f));

        ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(255, 255, 255, 255));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(241, 245, 249, 255));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(230, 240, 255, 255));
        ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(203, 213, 225, 255));
        ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(15, 23, 42, 255));
        ImGui::PushStyleColor(ImGuiCol_CheckMark, IM_COL32(37, 99, 235, 255));
        ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(224, 242, 254, 255));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32(186, 230, 253, 255));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, IM_COL32(125, 211, 252, 255));
        ImGui::PushStyleColor(ImGuiCol_PopupBg, IM_COL32(255, 255, 255, 255));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, IM_COL32(241, 245, 249, 255));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, IM_COL32(203, 213, 225, 255));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, IM_COL32(148, 163, 184, 255));
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, IM_COL32(100, 116, 139, 255));

        // ── Tab 0: Video & Display ──
        if (activeTab_ == 0)
        {
            float curY = contentY + 16.0f;

            // Resolution Header & Suggested Button
            ImGui::SetCursorPos(ImVec2(contentX + 16.0f, curY));
            if (fontBold) ImGui::PushFont(fontBold);
            ImGui::TextColored(ImVec4(0.12f, 0.18f, 0.28f, 1.0f), "%s", lang::GetString("settings_resolution").c_str());
            if (fontBold) ImGui::PopFont();

            const auto suggestedRes = GameSettings::GetSuggestedResolution();
            const std::string suggestedLabel = lang::GetString("settings_suggested_btn");
            const float suggestedBtnW = 96.0f;
            const float suggestedBtnH = 22.0f;

            ImGui::SetCursorPos(ImVec2(contentX + contentW - 16.0f - suggestedBtnW, curY - 2.0f));
            if (fontSmall) ImGui::PushFont(fontSmall);
            if (YellowPillButton("##btn_suggested_res", suggestedLabel.c_str(), ImVec2(suggestedBtnW, suggestedBtnH)))
            {
                SetSuggestedResolution();
            }
            if (ImGui::IsItemHovered())
            {
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 6.0f));
                ImGui::SetTooltip("%s: %s", lang::GetString("settings_suggested_btn").c_str(), suggestedRes.label.c_str());
                ImGui::PopStyleVar();
            }
            if (fontSmall) ImGui::PopFont();
            curY += 26.0f;

            // Resolution Combo Box
            const auto& baseResolutions = GameSettings::GetSupportedResolutions();
            std::vector<ResolutionOption> resolutions = baseResolutions;
            bool foundRes = false;
            int currentResIdx = 1;
            for (size_t i = 0; i < resolutions.size(); ++i)
            {
                if (resolutions[i].width == pendingConfig_.widthPixel &&
                    resolutions[i].height == pendingConfig_.heightPixel)
                {
                    currentResIdx = static_cast<int>(i);
                    foundRes = true;
                    break;
                }
            }

            if (!foundRes && pendingConfig_.widthPixel > 0 && pendingConfig_.heightPixel > 0)
            {
                ResolutionOption customRes;
                customRes.width = pendingConfig_.widthPixel;
                customRes.height = pendingConfig_.heightPixel;
                customRes.label = std::to_string(customRes.width) + " x " + std::to_string(customRes.height) + " (Custom)";
                resolutions.push_back(customRes);
                currentResIdx = static_cast<int>(resolutions.size() - 1);
            }

            ImGui::SetCursorPos(ImVec2(contentX + 16.0f, curY));
            ImGui::SetNextItemWidth(contentW - 32.0f);
            if (fontRegular) ImGui::PushFont(fontRegular);
            if (ImGui::BeginCombo("##resolution_combo", resolutions[currentResIdx].label.c_str()))
            {
                for (size_t i = 0; i < resolutions.size(); ++i)
                {
                    const bool isSelected = (currentResIdx == static_cast<int>(i));
                    if (ImGui::Selectable(resolutions[i].label.c_str(), isSelected))
                    {
                        pendingConfig_.widthPixel = resolutions[i].width;
                        pendingConfig_.heightPixel = resolutions[i].height;
                    }
                    if (isSelected)
                        ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            if (fontRegular) ImGui::PopFont();
            curY += 40.0f;

            // Full Screen Checkbox
            ImGui::SetCursorPos(ImVec2(contentX + 16.0f, curY));
            if (fontRegular) ImGui::PushFont(fontRegular);
            ImGui::Checkbox(lang::GetString("settings_fullscreen").c_str(), &pendingConfig_.fullScreen);
            if (fontRegular) ImGui::PopFont();
            curY += 34.0f;

            // Tip note
            ImGui::SetCursorPos(ImVec2(contentX + 16.0f, curY));
            if (fontSmall) ImGui::PushFont(fontSmall);
            ImGui::TextColored(
                ImVec4(0.40f, 0.48f, 0.58f, 1.0f),
                "Tip: Select 1024x768 for classic 4:3 or 1280x720 / 1920x1080\nfor widescreen monitors.");
            if (fontSmall) ImGui::PopFont();
        }
        // ── Tab 1: Audio ──
        else if (activeTab_ == 1)
        {
            float curY = contentY + 16.0f;

            ImGui::SetCursorPos(ImVec2(contentX + 16.0f, curY));
            if (fontRegular) ImGui::PushFont(fontRegular);
            ImGui::Checkbox(lang::GetString("settings_sound_enable").c_str(), &pendingConfig_.useSound);
            curY += 32.0f;

            ImGui::SetCursorPos(ImVec2(contentX + 16.0f, curY));
            ImGui::Checkbox(lang::GetString("settings_sound_stereo").c_str(), &pendingConfig_.soundStereo);
            if (fontRegular) ImGui::PopFont();
            curY += 36.0f;

            const float halfColW = (contentW - 40.0f) * 0.5f;

            // Frequency & Bit Depth side by side
            ImGui::SetCursorPos(ImVec2(contentX + 16.0f, curY));
            if (fontBold) ImGui::PushFont(fontBold);
            ImGui::TextColored(ImVec4(0.12f, 0.18f, 0.28f, 1.0f), "%s", lang::GetString("settings_sound_freq").c_str());
            if (fontBold) ImGui::PopFont();

            ImGui::SetCursorPos(ImVec2(contentX + 24.0f + halfColW, curY));
            if (fontBold) ImGui::PushFont(fontBold);
            ImGui::TextColored(ImVec4(0.12f, 0.18f, 0.28f, 1.0f), "%s", lang::GetString("settings_sound_bit").c_str());
            if (fontBold) ImGui::PopFont();
            curY += 22.0f;

            ImGui::SetCursorPos(ImVec2(contentX + 16.0f, curY));
            ImGui::SetNextItemWidth(halfColW);
            const char* freqLabels[2] = { "44,100 Hz (High)", "22,050 Hz (Low)" };
            int freqIdx = (pendingConfig_.soundFrequency == 22050) ? 1 : 0;
            if (fontRegular) ImGui::PushFont(fontRegular);
            if (ImGui::BeginCombo("##freq_combo", freqLabels[freqIdx]))
            {
                if (ImGui::Selectable(freqLabels[0], freqIdx == 0)) pendingConfig_.soundFrequency = 44100;
                if (ImGui::Selectable(freqLabels[1], freqIdx == 1)) pendingConfig_.soundFrequency = 22050;
                ImGui::EndCombo();
            }

            ImGui::SetCursorPos(ImVec2(contentX + 24.0f + halfColW, curY));
            ImGui::SetNextItemWidth(halfColW);
            const char* bitLabels[2] = { "16-Bit (High Quality)", "8-Bit (Standard)" };
            int bitIdx = (pendingConfig_.soundBit == 8) ? 1 : 0;
            if (ImGui::BeginCombo("##bit_combo", bitLabels[bitIdx]))
            {
                if (ImGui::Selectable(bitLabels[0], bitIdx == 0)) pendingConfig_.soundBit = 16;
                if (ImGui::Selectable(bitLabels[1], bitIdx == 1)) pendingConfig_.soundBit = 8;
                ImGui::EndCombo();
            }
            if (fontRegular) ImGui::PopFont();
            curY += 38.0f;


        }
        // ── Tab 2: Graphics & Capture ──
        else if (activeTab_ == 2)
        {
            float curY = contentY + 16.0f;

            ImGui::SetCursorPos(ImVec2(contentX + 16.0f, curY));
            if (fontRegular) ImGui::PushFont(fontRegular);
            ImGui::Checkbox(lang::GetString("settings_3d_effect").c_str(), &pendingConfig_.use3dEffect);
            curY += 30.0f;

            ImGui::SetCursorPos(ImVec2(contentX + 16.0f, curY));
            ImGui::Checkbox(lang::GetString("settings_map_effect").c_str(), &pendingConfig_.useMapEffect);
            if (fontRegular) ImGui::PopFont();
            curY += 36.0f;

            const float halfColW = (contentW - 40.0f) * 0.5f;

            ImGui::SetCursorPos(ImVec2(contentX + 16.0f, curY));
            if (fontBold) ImGui::PushFont(fontBold);
            ImGui::TextColored(ImVec4(0.12f, 0.18f, 0.28f, 1.0f), "%s", lang::GetString("settings_capture_format").c_str());
            if (fontBold) ImGui::PopFont();

            ImGui::SetCursorPos(ImVec2(contentX + 24.0f + halfColW, curY));
            if (fontBold) ImGui::PushFont(fontBold);
            ImGui::TextColored(ImVec4(0.12f, 0.18f, 0.28f, 1.0f), "%s", lang::GetString("settings_capture_quality").c_str());
            if (fontBold) ImGui::PopFont();
            curY += 22.0f;

            // Format Combo
            ImGui::SetCursorPos(ImVec2(contentX + 16.0f, curY));
            ImGui::SetNextItemWidth(halfColW);
            const char* fmtLabels[2] = { "JPG", "BMP" };
            int fmtIdx = (_stricmp(pendingConfig_.captureFormat.c_str(), "BMP") == 0) ? 1 : 0;
            if (fontRegular) ImGui::PushFont(fontRegular);
            if (ImGui::BeginCombo("##fmt_combo", fmtLabels[fmtIdx]))
            {
                if (ImGui::Selectable(fmtLabels[0], fmtIdx == 0)) pendingConfig_.captureFormat = "JPG";
                if (ImGui::Selectable(fmtLabels[1], fmtIdx == 1)) pendingConfig_.captureFormat = "BMP";
                ImGui::EndCombo();
            }

            // Quality Combo
            ImGui::SetCursorPos(ImVec2(contentX + 24.0f + halfColW, curY));
            ImGui::SetNextItemWidth(halfColW);
            const char* qualLabels[4] = { "Low", "Middle", "High", "Very High" };
            int qualIdx = 3;
            for (int q = 0; q < 4; ++q)
            {
                if (_stricmp(pendingConfig_.captureQuality.c_str(), qualLabels[q]) == 0)
                {
                    qualIdx = q;
                    break;
                }
            }
            if (ImGui::BeginCombo("##qual_combo", qualLabels[qualIdx]))
            {
                for (int q = 0; q < 4; ++q)
                {
                    if (ImGui::Selectable(qualLabels[q], qualIdx == q))
                        pendingConfig_.captureQuality = qualLabels[q];
                }
                ImGui::EndCombo();
            }
            if (fontRegular) ImGui::PopFont();
        }
        else if (activeTab_ == 3)
        {
            // ── Language Tab ──
            float curY = contentY + 24.0f;
            ImGui::SetCursorPos(ImVec2(contentX + 16.0f, curY));
            if (fontBold) ImGui::PushFont(fontBold);
            ImGui::TextColored(ImVec4(0.12f, 0.18f, 0.28f, 1.0f), "%s", lang::GetString("settings_lang_label").c_str());
            if (fontBold) ImGui::PopFont();
            curY += 36.0f;

            const bool isThai = lang::IsThai();

            // English Option
            ImGui::SetCursorPos(ImVec2(contentX + 24.0f, curY));
            if (fontRegular) ImGui::PushFont(fontRegular);
            bool selectEn = !isThai;
            if (ImGui::RadioButton("English (US)  -  Game Flag: [english]", selectEn))
            {
                if (isThai)
                {
                    lang::SetLanguage("en");
                    if (LauncherState::fileProgress.load(std::memory_order_relaxed) >= 1.0f)
                    {
                        std::lock_guard<std::mutex> lock(LauncherState::fileStringMutex);
                        LauncherState::fileString = lang::GetString("launcher_worker_complete");
                    }
                }
            }
            if (fontRegular) ImGui::PopFont();
            curY += 40.0f;

            // Thai Option
            ImGui::SetCursorPos(ImVec2(contentX + 24.0f, curY));
            if (fontRegular) ImGui::PushFont(fontRegular);
            bool selectTh = isThai;
            if (ImGui::RadioButton("ภาษาไทย (Thai)  -  Game Flag: [thailand]", selectTh))
            {
                if (!isThai)
                {
                    lang::SetLanguage("th");
                    if (LauncherState::fileProgress.load(std::memory_order_relaxed) >= 1.0f)
                    {
                        std::lock_guard<std::mutex> lock(LauncherState::fileStringMutex);
                        LauncherState::fileString = lang::GetString("launcher_worker_complete");
                    }
                }
            }
            if (fontRegular) ImGui::PopFont();
        }

        ImGui::PopStyleColor(14);
        ImGui::PopStyleVar(5);

        // 6. Modal Footer Action Bar
        const float footerY = modalH - 44.0f;

        // Button: DEFAULTS
        ImGui::SetCursorPos(ImVec2(18.0f, footerY));
        if (fontSmall) ImGui::PushFont(fontSmall);
        if (SetupButton(
                "##btn_settings_defaults",
                lang::GetString("settings_defaults").c_str(),
                ImVec2(90.0f, 32.0f),
                IM_COL32(148, 163, 184, 255)))
        {
            ResetToDefaults();
        }
        if (fontSmall) ImGui::PopFont();

        // Button: CANCEL
        ImGui::SetCursorPos(ImVec2(modalW - 206.0f, footerY));
        if (fontSmall) ImGui::PushFont(fontSmall);
        if (SetupButton(
                "##btn_settings_cancel",
                lang::GetString("settings_cancel").c_str(),
                ImVec2(88.0f, 32.0f),
                IM_COL32(148, 163, 184, 255),
                false,
                false,
                true))
        {
            Close();
        }
        if (fontSmall) ImGui::PopFont();

        // Button: SAVE (Royal Blue CTA)
        ImGui::SetCursorPos(ImVec2(modalW - 108.0f, footerY));
        if (fontBold) ImGui::PushFont(fontBold);
        if (SetupButton(
                "##btn_settings_save",
                lang::GetString("settings_save").c_str(),
                ImVec2(90.0f, 32.0f),
                IM_COL32(37, 99, 235, 255),
                true,
                true,
                false))
        {
            SaveAndClose();
        }
        if (fontBold) ImGui::PopFont();

        ImGui::End();
    }

    ImGui::PopStyleVar(2);
}

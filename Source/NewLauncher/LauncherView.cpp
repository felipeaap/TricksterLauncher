#include "LauncherView.h"
#include "UiScale.h"
#include "resource.h"

#include <algorithm>
#include <array>
#define NOMINMAX
#include <windows.h>
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif

#include <d3d9.h>
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include <filesystem>
#include <random>
#include <cctype>
#include "Config.h"
#include "Language.h"
#include "Logger.h"

LauncherView::~LauncherView()
{
    abortTextureLoading_.store(true, std::memory_order_release);
    if (heroLoaderThread_.joinable())
        heroLoaderThread_.join();
    if (drillLoaderThread_.joinable())
        drillLoaderThread_.join();
    UnloadHeroTexture();
    UnloadDrillTexture();
    SecureZeroMemory(passwordBuffer_, sizeof(passwordBuffer_));
    SecureZeroMemory(accountBuffer_, sizeof(accountBuffer_));
}

void LauncherView::Initialize() noexcept
{
    ImGuiStyle& style = ImGui::GetStyle();
    style.Colors[ImGuiCol_Text] = ImVec4(0.06f, 0.09f, 0.16f, 1.0f);
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.92f, 0.96f, 0.99f, 1.0f);
    style.Colors[ImGuiCol_PopupBg] = ImVec4(1.0f, 1.0f, 1.0f, 0.98f);
    style.Colors[ImGuiCol_Border] = ImVec4(0.80f, 0.85f, 0.92f, 0.90f);
    style.PopupRounding = 6.0f;
    style.PopupBorderSize = 1.0f;
    style.WindowRounding = 12.0f;
    style.WindowBorderSize = 0.0f;
    style.WindowPadding = ImVec2(0, 0);

    char windowsDir[MAX_PATH]{};
    GetWindowsDirectoryA(windowsDir, MAX_PATH);
    const std::string winDir = windowsDir;

    auto FindFirstExisting = [](const std::initializer_list<std::string>& paths) -> std::string {
        std::error_code ec;
        for (const auto& p : paths) {
            if (!p.empty() && std::filesystem::exists(p, ec))
                return p;
        }
        return "";
    };

    const std::string fontRegPath = FindFirstExisting({
        winDir + "\\Fonts\\segoeui.ttf",
        winDir + "\\Fonts\\arial.ttf",
        winDir + "\\Fonts\\tahoma.ttf"
    });

    const std::string fontBoldPath = FindFirstExisting({
        winDir + "\\Fonts\\segoeuib.ttf",
        winDir + "\\Fonts\\arialbd.ttf",
        winDir + "\\Fonts\\tahomabd.ttf",
        fontRegPath
    });

    const std::string thaiFontRegPath = FindFirstExisting({
        winDir + "\\Fonts\\LeelawUI.ttf",
        winDir + "\\Fonts\\leelawad.ttf",
        winDir + "\\Fonts\\tahoma.ttf",
        winDir + "\\Fonts\\arial.ttf"
    });

    const std::string thaiFontBoldPath = FindFirstExisting({
        winDir + "\\Fonts\\LeelaUIb.ttf",
        winDir + "\\Fonts\\LeelawUIb.ttf",
        winDir + "\\Fonts\\leelawdb.ttf",
        winDir + "\\Fonts\\tahomabd.ttf",
        winDir + "\\Fonts\\arialbd.ttf",
        thaiFontRegPath
    });

    const std::string tahomaRegPath = winDir + "\\Fonts\\tahoma.ttf";
    const std::string tahomaBoldPath = winDir + "\\Fonts\\tahomabd.ttf";

    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();

    const float smallFontSize = 13.0f;
    const float baseFontSize = 14.5f;
    const float boldFontSize = 16.5f;
    const float largeFontSize = 19.0f;

    auto LoadFont = [&](const std::string& latinPath, const std::string& thaiPath, const std::string& fallbackThaiPath, float size) -> ImFont*
    {
        if (latinPath.empty())
            return nullptr;

        ImFontConfig fontCfg;
        fontCfg.RasterizerDensity = ui::Scale(); // crisp glyphs at the physical pixel size
        fontCfg.MergeMode = false;
        ImFont* f = io.Fonts->AddFontFromFileTTF(latinPath.c_str(), size, &fontCfg, io.Fonts->GetGlyphRangesDefault());
        if (!f)
            return nullptr;

        std::error_code ec;
        if (!thaiPath.empty() && std::filesystem::exists(thaiPath, ec))
        {
            ImFontConfig thaiCfg;
        thaiCfg.RasterizerDensity = ui::Scale(); // crisp glyphs at the physical pixel size
            thaiCfg.MergeMode = true;
            io.Fonts->AddFontFromFileTTF(thaiPath.c_str(), size, &thaiCfg, io.Fonts->GetGlyphRangesThai());
            Logger::Log("Loaded and merged Thai font: " + thaiPath + " (" + std::to_string(static_cast<int>(size)) + "px)");
        }

        if (!fallbackThaiPath.empty() && fallbackThaiPath != thaiPath && std::filesystem::exists(fallbackThaiPath, ec))
        {
            ImFontConfig fallbackCfg;
        fallbackCfg.RasterizerDensity = ui::Scale(); // crisp glyphs at the physical pixel size
            fallbackCfg.MergeMode = true;
            io.Fonts->AddFontFromFileTTF(fallbackThaiPath.c_str(), size, &fallbackCfg, io.Fonts->GetGlyphRangesThai());
            Logger::Log("Merged fallback Thai font: " + fallbackThaiPath + " (" + std::to_string(static_cast<int>(size)) + "px)");
        }

        return f;
    };

    fontSmall_ = LoadFont(fontBoldPath, thaiFontBoldPath, tahomaBoldPath, smallFontSize);
    if (!fontSmall_)
        fontSmall_ = LoadFont(fontRegPath, thaiFontRegPath, tahomaRegPath, smallFontSize);

    fontRegular_ = LoadFont(fontRegPath, thaiFontRegPath, tahomaRegPath, baseFontSize);
    if (!fontRegular_)
        fontRegular_ = LoadFont(fontBoldPath, thaiFontBoldPath, tahomaBoldPath, baseFontSize);

    fontBold_ = LoadFont(fontBoldPath, thaiFontBoldPath, tahomaBoldPath, boldFontSize);
    if (!fontBold_)
        fontBold_ = LoadFont(fontRegPath, thaiFontRegPath, tahomaRegPath, boldFontSize);

    fontLarge_ = LoadFont(fontBoldPath, thaiFontBoldPath, tahomaBoldPath, largeFontSize);
    if (!fontLarge_)
        fontLarge_ = LoadFont(fontRegPath, thaiFontRegPath, tahomaRegPath, largeFontSize);

    fontDisplay_ = LoadFont(fontBoldPath, thaiFontBoldPath, tahomaBoldPath, 21.0f);
    if (!fontDisplay_) fontDisplay_ = fontLarge_;
    fontLabel_ = LoadFont(fontBoldPath, thaiFontBoldPath, tahomaBoldPath, 14.0f);
    if (!fontLabel_) fontLabel_ = fontSmall_;
    fontCaption_ = LoadFont(fontRegPath, thaiFontRegPath, tahomaRegPath, 12.5f);
    if (!fontCaption_) fontCaption_ = fontRegular_;

    io.FontDefault = fontRegular_ ? fontRegular_ : (io.Fonts->Fonts.empty() ? nullptr : io.Fonts->Fonts[0]);
    io.Fonts->Build();
    io.IniFilename = nullptr;
}

static inline ImU32 BlendCol(ImU32 c1, ImU32 c2, float t) noexcept
{
    t = (std::clamp)(t, 0.0f, 1.0f);
    int r1 = (c1 >> IM_COL32_R_SHIFT) & 0xFF;
    int g1 = (c1 >> IM_COL32_G_SHIFT) & 0xFF;
    int b1 = (c1 >> IM_COL32_B_SHIFT) & 0xFF;
    int a1 = (c1 >> IM_COL32_A_SHIFT) & 0xFF;

    int r2 = (c2 >> IM_COL32_R_SHIFT) & 0xFF;
    int g2 = (c2 >> IM_COL32_G_SHIFT) & 0xFF;
    int b2 = (c2 >> IM_COL32_B_SHIFT) & 0xFF;
    int a2 = (c2 >> IM_COL32_A_SHIFT) & 0xFF;

    int r = static_cast<int>(r1 + (r2 - r1) * t);
    int g = static_cast<int>(g1 + (g2 - g1) * t);
    int b = static_cast<int>(b1 + (b2 - b1) * t);
    int a = static_cast<int>(a1 + (a2 - a1) * t);

    return IM_COL32(r, g, b, a);
}

void LauncherView::RenderButtonIcon(
    ButtonIcon icon,
    const ImVec2& center,
    float size,
    ImU32 color,
    ImDrawList* dl) noexcept
{
    if (icon == ButtonIcon::None || !dl)
        return;

    const float r = size * 0.5f;

    switch (icon)
    {
    case ButtonIcon::Play:
    {
        // Stylized crisp play triangle pointing right
        ImVec2 p0(center.x - r * 0.45f, center.y - r * 0.70f);
        ImVec2 p1(center.x + r * 0.85f, center.y);
        ImVec2 p2(center.x - r * 0.45f, center.y + r * 0.70f);
        dl->AddTriangleFilled(p0, p1, p2, color);
        break;
    }
    case ButtonIcon::Check:
    {
        // Stylized checkmark with crisp lines
        ImVec2 p0(center.x - r * 0.65f, center.y);
        ImVec2 p1(center.x - r * 0.15f, center.y + r * 0.55f);
        ImVec2 p2(center.x + r * 0.75f, center.y - r * 0.55f);
        dl->AddLine(p0, p1, color, 1.8f);
        dl->AddLine(p1, p2, color, 1.8f);
        break;
    }
    case ButtonIcon::Settings:
    {
        // Minimalist modern gear: outer ring + core + 4 tick rays
        dl->AddCircle(center, r * 0.70f, color, 12, 1.5f);
        dl->AddCircleFilled(center, r * 0.20f, color);
        for (int i = 0; i < 4; ++i)
        {
            const float ang = static_cast<float>(i) * (3.14159265f / 2.0f);
            const float cosA = cosf(ang);
            const float sinA = sinf(ang);
            dl->AddLine(
                ImVec2(center.x + cosA * (r * 0.55f), center.y + sinA * (r * 0.55f)),
                ImVec2(center.x + cosA * (r * 0.95f), center.y + sinA * (r * 0.95f)),
                color,
                1.5f);
        }
        break;
    }
    case ButtonIcon::Exit:
    {
        // Minimalist power icon: circle arc + vertical line
        dl->AddCircle(center, r * 0.70f, color, 12, 1.5f);
        dl->AddLine(
            ImVec2(center.x, center.y - r * 0.90f),
            ImVec2(center.x, center.y - r * 0.15f),
            color,
            1.8f);
        break;
    }
    default:
        break;
    }
}

bool LauncherView::ModernButton(
    const char* id,
    const char* label,
    const ImVec2& size,
    bool isLocked,
    ButtonIcon icon,
    ImU32 accentColor,
    bool pulseGlow) noexcept
{
    ImGui::PushID(id);
    bool pressedResult = ImGui::InvisibleButton("##mbtn", size);
    bool hovered = ImGui::IsItemHovered();
    bool held = ImGui::IsItemActive();
    ImVec2 p0 = ImGui::GetItemRectMin();
    ImVec2 p1 = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImGuiIO& io = ImGui::GetIO();
    float dt = io.DeltaTime;
    if (dt <= 0.0f) dt = 1.0f / 60.0f;
    if (dt > 0.1f) dt = 0.1f;

    // Smooth hover lerp animation
    float& hoverVal = buttonHover_[id];
    const float targetHover = (hovered && !isLocked) ? 1.0f : 0.0f;
    hoverVal += (targetHover - hoverVal) * (1.0f - expf(-18.0f * dt));

    const float rounding = (std::min)(size.y * 0.5f, 18.0f); // Full smooth pill shape
    const float t = static_cast<float>(ImGui::GetTime());
    const bool isPrimaryCTA = (accentColor == IM_COL32(37, 99, 235, 255)) || pulseGlow;
    const float yOffset = (held && !isLocked) ? 1.2f : 0.0f;

    // Icon & Label geometry
    const float iconSize = (icon != ButtonIcon::None) ? ((icon == ButtonIcon::Play) ? 14.0f : 12.0f) : 0.0f;
    const float iconSpacing = (icon != ButtonIcon::None && label && *label) ? 6.0f : 0.0f;
    ImVec2 textSize = (label && *label) ? ImGui::CalcTextSize(label) : ImVec2(0, 0);
    const float totalContentW = iconSize + iconSpacing + textSize.x;
    const float startX = p0.x + (size.x - totalContentW) * 0.5f;
    const float centerY = p0.y + size.y * 0.5f + yOffset;

    if (isLocked)
    {
        // Neutral muted gray pill (distinctly disabled, easily readable without looking active)
        dl->AddRectFilled(p0, p1, IM_COL32(241, 245, 249, 255), rounding);
        dl->AddRect(p0, p1, IM_COL32(203, 213, 225, 255), rounding, 0, 1.0f);

        const ImU32 lockedCol = IM_COL32(100, 116, 139, 255); // #64748b - Slate-500 neutral gray

        if (icon != ButtonIcon::None)
        {
            RenderButtonIcon(icon, ImVec2(startX + iconSize * 0.5f, centerY), iconSize, lockedCol, dl);
        }

        if (label && *label)
        {
            ImVec2 textPos(
                (icon != ButtonIcon::None) ? (startX + iconSize + iconSpacing) : (p0.x + (size.x - textSize.x) * 0.5f),
                p0.y + (size.y - textSize.y) * 0.5f);
            dl->AddText(textPos, lockedCol, label);
        }
    }
    else if (isPrimaryCTA)
    {
        // ── Primary Call-To-Action Button (Royal Blue Pill like website เข้าสู่ระบบ) ──
        if (pulseGlow)
        {
            const float pulseAlpha = (sinf(t * 3.5f) * 0.5f + 0.5f) * 90.0f + 50.0f;
            dl->AddRect(
                ImVec2(p0.x - 3.0f, p0.y - 3.0f),
                ImVec2(p1.x + 3.0f, p1.y + 3.0f),
                IM_COL32(37, 99, 235, static_cast<int>(pulseAlpha)),
                rounding + 3.0f,
                0,
                2.0f);
        }

        // Tactile depth shadow
        const float shadowH = (held) ? 1.5f : 4.5f;
        dl->AddRectFilled(
            ImVec2(p0.x + 1.0f, p0.y + 2.0f),
            ImVec2(p1.x - 1.0f, p1.y + shadowH),
            IM_COL32(30, 64, 175, 60),
            rounding);

        // Gradient Fill (smoothly blended on hover)
        const ImU32 baseTop = IM_COL32(37, 99, 235, 255);   // #2563eb
        const ImU32 baseBottom = IM_COL32(29, 78, 216, 255); // #1d4ed8
        const ImU32 hoverTop = IM_COL32(59, 130, 246, 255);  // #3b82f6
        const ImU32 hoverBottom = IM_COL32(37, 99, 235, 255);

        ImU32 colTop = BlendCol(baseTop, hoverTop, hoverVal);
        ImU32 colBottom = BlendCol(baseBottom, hoverBottom, hoverVal);

        if (held)
        {
            colTop = IM_COL32(30, 64, 175, 255);
            colBottom = IM_COL32(29, 78, 216, 255);
        }

        ImVec2 drawP0 = ImVec2(p0.x, p0.y + yOffset);
        ImVec2 drawP1 = ImVec2(p1.x, p1.y + yOffset);

        // Gradient Fill — two rounded rects stacked (AddRectFilledMultiColor ignores rounding)
        dl->AddRectFilled(drawP0, drawP1, colBottom, rounding);
        dl->AddRectFilled(drawP0,
            ImVec2(drawP1.x, drawP0.y + size.y * 0.5f),
            colTop, rounding, ImDrawFlags_RoundCornersTop);


        // Soft top-half specular sheen
        const int sheenAlpha = static_cast<int>(45.0f + 25.0f * hoverVal);
        dl->AddRectFilled(
            drawP0,
            ImVec2(drawP1.x, drawP0.y + size.y * 0.45f),
            IM_COL32(255, 255, 255, sheenAlpha),
            rounding,
            ImDrawFlags_RoundCornersTop);

        // Luminous border
        dl->AddRect(drawP0, drawP1, IM_COL32(191, 219, 254, 240), rounding, 0, 1.2f);

        // Diagonal shimmer sweep glide
        if (!held)
        {
            dl->PushClipRect(drawP0, drawP1, true);
            const float skewX = size.y * 0.6f;
            const float sweepPhase = fmodf(t * 0.9f, 2.2f) - 0.5f;
            const float sweepCenter = drawP0.x + (size.x + skewX * 2.0f) * sweepPhase - skewX;
            dl->AddQuadFilled(
                ImVec2(sweepCenter + skewX - 16.0f, drawP0.y),
                ImVec2(sweepCenter + skewX + 16.0f, drawP0.y),
                ImVec2(sweepCenter - skewX + 16.0f, drawP1.y),
                ImVec2(sweepCenter - skewX - 16.0f, drawP1.y),
                IM_COL32(255, 255, 255, 45));
            dl->PopClipRect();
        }

        // Crisp White Typography & Play Icon with soft depth
        if (icon != ButtonIcon::None)
        {
            RenderButtonIcon(icon, ImVec2(startX + iconSize * 0.5f, centerY + 1.0f), iconSize, IM_COL32(15, 23, 42, 160), dl);
            RenderButtonIcon(icon, ImVec2(startX + iconSize * 0.5f, centerY), iconSize, IM_COL32(255, 255, 255, 255), dl);
        }

        if (label && *label)
        {
            ImVec2 textPos(
                (icon != ButtonIcon::None) ? (startX + iconSize + iconSpacing) : (p0.x + (size.x - textSize.x) * 0.5f),
                p0.y + (size.y - textSize.y) * 0.5f + yOffset);

            dl->AddText(ImVec2(textPos.x + 0.5f, textPos.y + 1.0f), IM_COL32(15, 23, 42, 180), label);
            dl->AddText(textPos, IM_COL32(255, 255, 255, 255), label);
        }
    }
    else
    {
        // ── Secondary Floating White Pill Buttons (Check, Options, Exit) ──
        ImVec2 drawP0 = ImVec2(p0.x, p0.y + yOffset);
        ImVec2 drawP1 = ImVec2(p1.x, p1.y + yOffset);

        // Luminous warm orange glow on hover
        if (hoverVal > 0.01f && !held)
        {
            const float pulse = (sinf(t * 4.5f) * 0.5f + 0.5f) * 35.0f + 65.0f;
            const int glowAlpha = static_cast<int>(pulse * hoverVal);
            dl->AddRect(
                ImVec2(drawP0.x - 2.5f, drawP0.y - 2.5f),
                ImVec2(drawP1.x + 2.5f, drawP1.y + 2.5f),
                IM_COL32(249, 115, 22, glowAlpha),
                rounding + 2.5f,
                0,
                1.8f);
        }

        // Tactile ambient shadow
        const float shadowH = (held) ? 1.0f : 3.0f;
        dl->AddRectFilled(
            ImVec2(p0.x, p0.y + 1.0f),
            ImVec2(p1.x, p1.y + shadowH),
            IM_COL32(50, 80, 120, 35),
            rounding);

        // Smoothly animated Base fill & Border with Trickster Orange Palette
        const ImU32 normFill = IM_COL32(255, 255, 255, 255);
        const ImU32 hovFill = IM_COL32(255, 247, 237, 255); // #fff7ed
        const ImU32 normBorder = IM_COL32(148, 163, 184, 255); // #94a3b8
        const ImU32 hovBorder = IM_COL32(249, 115, 22, 255);  // #f97316

        ImU32 baseFill = BlendCol(normFill, hovFill, hoverVal);
        ImU32 borderCol = BlendCol(normBorder, hovBorder, hoverVal);

        if (held)
        {
            baseFill = IM_COL32(255, 237, 213, 255);  // #ffedd5
            borderCol = IM_COL32(234, 88, 12, 255);   // #ea580c
        }

        dl->AddRectFilled(drawP0, drawP1, baseFill, rounding);
        dl->AddRect(drawP0, drawP1, borderCol, rounding, 0, 1.3f + 0.3f * hoverVal);

        // Diagonal shimmer sweep reflection on hover
        if (hoverVal > 0.05f && !held)
        {
            dl->PushClipRect(drawP0, drawP1, true);
            const float skewX = size.y * 0.65f;
            const float sweepPhase = fmodf(t * 1.5f, 1.8f) - 0.4f;
            const float sweepCenter = drawP0.x + (size.x + skewX * 2.0f) * sweepPhase - skewX;
            const int shimmerAlpha = static_cast<int>(90.0f * hoverVal);
            const int coreAlpha = static_cast<int>(150.0f * hoverVal);

            // Soft outer beam
            dl->AddQuadFilled(
                ImVec2(sweepCenter + skewX - 14.0f, drawP0.y),
                ImVec2(sweepCenter + skewX + 14.0f, drawP0.y),
                ImVec2(sweepCenter - skewX + 14.0f, drawP1.y),
                ImVec2(sweepCenter - skewX - 14.0f, drawP1.y),
                IM_COL32(255, 247, 237, shimmerAlpha));

            // Bright core beam
            dl->AddQuadFilled(
                ImVec2(sweepCenter + skewX - 5.0f, drawP0.y),
                ImVec2(sweepCenter + skewX + 5.0f, drawP0.y),
                ImVec2(sweepCenter - skewX + 5.0f, drawP1.y),
                ImVec2(sweepCenter - skewX - 5.0f, drawP1.y),
                IM_COL32(255, 255, 255, coreAlpha));

            dl->PopClipRect();
        }

        // Smoothly animated Typography and Icon (Deep Navy normal ➔ Trickster Orange on hover)
        const ImU32 normText = IM_COL32(15, 23, 42, 255);
        const ImU32 hovText = IM_COL32(234, 88, 12, 255); // #ea580c
        ImU32 textCol = BlendCol(normText, hovText, hoverVal);

        if (icon != ButtonIcon::None)
        {
            RenderButtonIcon(icon, ImVec2(startX + iconSize * 0.5f, centerY), iconSize, textCol, dl);
        }

        if (label && *label)
        {
            ImVec2 textPos(
                (icon != ButtonIcon::None) ? (startX + iconSize + iconSpacing) : (p0.x + (size.x - textSize.x) * 0.5f),
                p0.y + (size.y - textSize.y) * 0.5f + yOffset);

            dl->AddText(textPos, textCol, label);
        }
    }

    ImGui::PopID();
    return pressedResult && !isLocked;
}

static bool YellowPillButton(const char* id, const char* label, const ImVec2& size) noexcept
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::PushID(id);

    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1(p0.x + size.x, p0.y + size.y);

    ImGui::InvisibleButton(id, size);
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    const bool pressed = ImGui::IsItemClicked();

    if (hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    const float t = static_cast<float>(ImGui::GetTime());
    const float yOffset = active ? 1.0f : 0.0f;
    const float rounding = size.y * 0.5f;

    ImVec2 drawP0 = ImVec2(p0.x, p0.y + yOffset);
    ImVec2 drawP1 = ImVec2(p1.x, p1.y + yOffset);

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

    // Yellow / Amber Gradient
    const ImU32 colTop = hovered ? IM_COL32(254, 240, 138, 255) : IM_COL32(253, 224, 71, 255);    // #fef08a / #fde047
    const ImU32 colBottom = hovered ? IM_COL32(245, 158, 11, 255) : IM_COL32(217, 119, 6, 255); // #f59e0b / #d97706
    const ImU32 colBorder = hovered ? IM_COL32(245, 158, 11, 255) : IM_COL32(202, 138, 4, 255);

    dl->AddRectFilled(drawP0, drawP1, colBottom, rounding);
    dl->AddRectFilled(drawP0, ImVec2(drawP1.x, drawP0.y + size.y * 0.5f), colTop, rounding, ImDrawFlags_RoundCornersTop);

    // Top sheen
    dl->AddRectFilled(drawP0, ImVec2(drawP1.x, drawP0.y + size.y * 0.45f), IM_COL32(255, 255, 255, hovered ? 70 : 45), rounding, ImDrawFlags_RoundCornersTop);

    // Border
    dl->AddRect(drawP0, drawP1, colBorder, rounding, 0, 1.2f);

    // Text (Dark warm navy/brown for ultra clear contrast)
    if (label && *label)
    {
        const ImVec2 textSize = ImGui::CalcTextSize(label);
        const ImVec2 textPos(
            p0.x + (size.x - textSize.x) * 0.5f,
            p0.y + (size.y - textSize.y) * 0.5f + yOffset);

        dl->AddText(ImVec2(textPos.x + 0.5f, textPos.y + 0.5f), IM_COL32(255, 255, 255, 140), label);
        dl->AddText(textPos, IM_COL32(69, 26, 3, 255), label);
    }

    ImGui::PopID();
    return pressed;
}

void LauncherView::RenderLink(
    const char* label,
    const char* url,
    const std::function<void(const std::string&)>& onClick) noexcept
{
    // Trickster Classic Amber/Orange Accent with crisp bold contrast
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(217, 119, 6, 255));
    if (ImGui::Text("%s", label); ImGui::IsItemHovered())
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImVec2 p0 = ImGui::GetItemRectMin();
        ImVec2 p1 = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddLine(
            ImVec2(p0.x, p1.y - 1.0f),
            ImVec2(p1.x, p1.y - 1.0f),
            IM_COL32(217, 119, 6, 255),
            1.2f);

        if (ImGui::IsItemClicked())
        {
            if (onClick)
                onClick(url ? url : "");
        }
    }
    ImGui::PopStyleColor();
}

static void RenderGear(
    ImDrawList* dl,
    const ImVec2& center,
    float radius,
    int teeth,
    ImU32 bodyCol,
    ImU32 borderCol,
    ImU32 centerCol,
    float angle) noexcept
{
    if (!dl || radius <= 2.0f) return;

    const float toothDepth = radius * 0.35f;
    const float innerR = radius - toothDepth;
    const float holeR = innerR * 0.40f;
    const float step = (3.14159265f * 2.0f) / static_cast<float>(teeth);

    // Draw teeth & outer body using polyline and convex fill
    std::vector<ImVec2> pts;
    pts.reserve(teeth * 4);
    for (int i = 0; i < teeth; ++i)
    {
        const float a0 = angle + i * step;
        const float a1 = a0 + step * 0.32f;
        const float a2 = a0 + step * 0.50f;
        const float a3 = a0 + step * 0.82f;

        pts.push_back(ImVec2(center.x + cosf(a0) * radius, center.y + sinf(a0) * radius));
        pts.push_back(ImVec2(center.x + cosf(a1) * radius, center.y + sinf(a1) * radius));
        pts.push_back(ImVec2(center.x + cosf(a2) * innerR, center.y + sinf(a2) * innerR));
        pts.push_back(ImVec2(center.x + cosf(a3) * innerR, center.y + sinf(a3) * innerR));
    }

    if (!pts.empty())
    {
        dl->AddConvexPolyFilled(pts.data(), static_cast<int>(pts.size()), bodyCol);
        dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), borderCol, ImDrawFlags_Closed, 1.2f);
    }

    // Inner core
    dl->AddCircleFilled(center, innerR * 0.70f, bodyCol);
    dl->AddCircle(center, innerR * 0.70f, borderCol, 12, 1.0f);

    // Axle hole
    dl->AddCircleFilled(center, holeR, centerCol);
    dl->AddCircle(center, holeR, borderCol, 8, 1.0f);
}

static void RenderSparkleStar(ImDrawList* dl, ImVec2 pos, float size, ImU32 color, float alpha) noexcept
{
    if (!dl || size <= 0.0f) return;
    const int r = (color >> IM_COL32_R_SHIFT) & 0xFF;
    const int g = (color >> IM_COL32_G_SHIFT) & 0xFF;
    const int b = (color >> IM_COL32_B_SHIFT) & 0xFF;
    const ImU32 c = IM_COL32(r, g, b, static_cast<int>(alpha * 255.0f));

    // 4-point diamond star
    const ImVec2 pT(pos.x, pos.y - size);
    const ImVec2 pR(pos.x + size * 0.55f, pos.y);
    const ImVec2 pB(pos.x, pos.y + size);
    const ImVec2 pL(pos.x - size * 0.55f, pos.y);

    dl->AddQuadFilled(pT, pR, pB, pL, c);
    dl->AddCircleFilled(pos, size * 0.25f, IM_COL32(255, 255, 255, static_cast<int>(alpha * 255.0f)));
}

static void RenderMascotDrillIndicator(
    ImDrawList* dl,
    const ImVec2& tipPos,
    float time,
    bool isDownloading) noexcept
{
    if (!dl || !isDownloading) return;

    // Drilling vibration jitter while active
    const float jitterY = sinf(time * 35.0f) * 0.5f;
    const float jitterX = cosf(time * 28.0f) * 0.25f;
    const ImVec2 baseTip(tipPos.x + jitterX, tipPos.y + jitterY);

    // 1. Floating sparkling stars around the mascot (Cyan, Gold, Pink, White)
    const float s1Alpha = sinf(time * 6.0f) * 0.35f + 0.65f;
    const float s2Alpha = cosf(time * 5.0f + 1.2f) * 0.35f + 0.65f;
    const float s3Alpha = sinf(time * 7.0f + 2.5f) * 0.35f + 0.65f;

    RenderSparkleStar(dl, ImVec2(baseTip.x - 8.0f, baseTip.y - 12.0f + sinf(time * 3.0f) * 1.5f), 3.0f, IM_COL32(56, 189, 248, 255), s1Alpha);
    RenderSparkleStar(dl, ImVec2(baseTip.x + 8.0f, baseTip.y - 13.0f + cosf(time * 3.5f) * 1.5f), 2.5f, IM_COL32(251, 191, 36, 255), s2Alpha);
    RenderSparkleStar(dl, ImVec2(baseTip.x - 9.0f, baseTip.y - 5.0f + sinf(time * 4.0f) * 1.0f), 2.0f, IM_COL32(244, 114, 182, 255), s3Alpha);
    RenderSparkleStar(dl, ImVec2(baseTip.x + 9.0f, baseTip.y - 6.0f + cosf(time * 4.5f) * 1.0f), 2.0f, IM_COL32(255, 255, 255, 255), s1Alpha);

    // 2. Metallic Spiral Drill Bit pointing directly at tipPos
    const ImVec2 bitTip(baseTip.x, baseTip.y + 1.0f);
    const ImVec2 bitL(baseTip.x - 3.2f, baseTip.y - 6.0f);
    const ImVec2 bitR(baseTip.x + 3.2f, baseTip.y - 6.0f);

    // Drill cone fill & border
    dl->AddTriangleFilled(bitTip, bitL, bitR, IM_COL32(226, 232, 240, 255));
    dl->AddTriangle(bitTip, bitL, bitR, IM_COL32(51, 65, 85, 255), 1.0f);

    // 3. Drill Motor / Head Unit
    const ImVec2 unitP0(baseTip.x - 4.5f, baseTip.y - 11.0f);
    const ImVec2 unitP1(baseTip.x + 4.5f, baseTip.y - 6.0f);

    dl->AddRectFilled(
        ImVec2(unitP0.x, unitP0.y + 1.0f),
        ImVec2(unitP1.x, unitP1.y + 1.0f),
        IM_COL32(0, 0, 0, 50),
        2.5f);
    dl->AddRectFilled(unitP0, unitP1, IM_COL32(254, 240, 138, 255), 2.5f);
    dl->AddRect(unitP0, unitP1, IM_COL32(161, 98, 7, 255), 2.5f, 0, 1.0f);

    // 4. Mascot Character Head
    const ImVec2 headCenter(baseTip.x, baseTip.y - 15.0f);

    // Animal ears (cat/bunny ears)
    dl->AddTriangleFilled(
        ImVec2(headCenter.x - 4.5f, headCenter.y - 2.5f),
        ImVec2(headCenter.x - 3.2f, headCenter.y - 7.5f),
        ImVec2(headCenter.x - 1.0f, headCenter.y - 4.0f),
        IM_COL32(146, 64, 14, 255));
    dl->AddTriangleFilled(
        ImVec2(headCenter.x + 1.0f, headCenter.y - 4.0f),
        ImVec2(headCenter.x + 3.2f, headCenter.y - 7.5f),
        ImVec2(headCenter.x + 4.5f, headCenter.y - 2.5f),
        IM_COL32(146, 64, 14, 255));
    dl->AddTriangleFilled(
        ImVec2(headCenter.x - 3.5f, headCenter.y - 3.5f),
        ImVec2(headCenter.x - 3.0f, headCenter.y - 6.0f),
        ImVec2(headCenter.x - 1.8f, headCenter.y - 4.0f),
        IM_COL32(244, 114, 182, 255));
    dl->AddTriangleFilled(
        ImVec2(headCenter.x + 1.8f, headCenter.y - 4.0f),
        ImVec2(headCenter.x + 3.0f, headCenter.y - 6.0f),
        ImVec2(headCenter.x + 3.5f, headCenter.y - 3.5f),
        IM_COL32(244, 114, 182, 255));

    // Blonde Hair Back & Face
    dl->AddCircleFilled(headCenter, 4.2f, IM_COL32(253, 224, 71, 255)); // Bright yellow hair
    dl->AddCircleFilled(ImVec2(headCenter.x, headCenter.y + 0.5f), 3.2f, IM_COL32(254, 226, 226, 255)); // Skin tone
    dl->AddCircle(headCenter, 4.2f, IM_COL32(180, 83, 9, 255), 12, 1.0f);

    // Eyes & Blush
    dl->AddCircleFilled(ImVec2(headCenter.x - 1.4f, headCenter.y + 0.2f), 0.7f, IM_COL32(69, 26, 3, 255));
    dl->AddCircleFilled(ImVec2(headCenter.x + 1.4f, headCenter.y + 0.2f), 0.7f, IM_COL32(69, 26, 3, 255));
    dl->AddCircleFilled(ImVec2(headCenter.x - 2.2f, headCenter.y + 1.4f), 0.8f, IM_COL32(244, 114, 182, 180));
    dl->AddCircleFilled(ImVec2(headCenter.x + 2.2f, headCenter.y + 1.4f), 0.8f, IM_COL32(244, 114, 182, 180));
}

void LauncherView::RenderTricksterProgressBar(
    float fraction,
    const ImVec2& size,
    bool showGears,
    bool showDrill,
    bool showRulerNumbers,
    ImFont* fontSmall) noexcept
{
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1 = ImVec2(p0.x + size.x, p0.y + size.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float t = static_cast<float>(ImGui::GetTime());

    // 1. Tactile shadow behind track
    dl->AddRectFilled(
        ImVec2(p0.x + 1.0f, p0.y + 1.5f),
        ImVec2(p1.x + 1.0f, p1.y + 1.5f),
        IM_COL32(0, 0, 0, 40),
        2.0f);

    // 2. Base Checkered Retro Gauge Background Track
    dl->AddRectFilled(p0, p1, IM_COL32(100, 116, 139, 200), 2.0f); // Slate-500

    // Draw subtle 3x3 checkered pixel grid
    dl->PushClipRect(p0, p1, true);
    const int checkSize = 3;
    const int numX = static_cast<int>(size.x) / checkSize + 1;
    const int numY = static_cast<int>(size.y) / checkSize + 1;
    for (int y = 0; y < numY; ++y)
    {
        for (int x = 0; x < numX; ++x)
        {
            if ((x + y) % 2 == 0)
            {
                dl->AddRectFilled(
                    ImVec2(p0.x + x * checkSize, p0.y + y * checkSize),
                    ImVec2(p0.x + (x + 1) * checkSize, p0.y + (y + 1) * checkSize),
                    IM_COL32(148, 163, 184, 120)); // Light tile
            }
        }
    }

    // 3. Ruler / Gauge Scale Numbers & Tick Marks (10, 20, 30, ... 100)
    if (showRulerNumbers && size.y >= 13.0f)
    {
        if (fontSmall) ImGui::PushFont(fontSmall);
        for (int pct = 10; pct <= 100; pct += 10)
        {
            const float markX = p0.x + size.x * (static_cast<float>(pct) / 100.0f);
            // Top and bottom tick markers
            dl->AddLine(
                ImVec2(markX, p0.y + 1.0f),
                ImVec2(markX, p0.y + 3.0f),
                IM_COL32(255, 255, 255, 150),
                1.0f);
            dl->AddLine(
                ImVec2(markX, p1.y - 3.0f),
                ImVec2(markX, p1.y - 1.0f),
                IM_COL32(255, 255, 255, 150),
                1.0f);

            // Scale number text (e.g. 70, 80, 90, 100)
            if (pct >= 50 || size.x > 300.0f)
            {
                char numStr[8]{};
                snprintf(numStr, sizeof(numStr), "%d", pct);
                ImVec2 numSize = ImGui::CalcTextSize(numStr);
                const float textX = markX - numSize.x * 0.5f;
                const float textY = p0.y + (size.y - numSize.y) * 0.5f;

                dl->AddText(ImVec2(textX + 0.5f, textY + 0.5f), IM_COL32(15, 23, 42, 160), numStr);
                dl->AddText(ImVec2(textX, textY), IM_COL32(241, 245, 249, 210), numStr);
            }
        }
        if (fontSmall) ImGui::PopFont();
    }

    dl->PopClipRect();

    // 4. Solid Bright Golden-Yellow Fill Bar
    const float f = (std::clamp)(fraction, 0.0f, 1.0f);
    const float pad = 1.0f;
    const ImVec2 barP0 = ImVec2(p0.x + pad, p0.y + pad);
    const float maxBarW = size.x - pad * 2.0f;
    const float barH = size.y - pad * 2.0f;
    const float barW = maxBarW * f;

    if (barW >= 1.0f)
    {
        const ImVec2 barP1 = ImVec2(barP0.x + barW, barP0.y + barH);

        // Gradient Golden Yellow Fill (#FFEB3B / #FFC107 / #F57F17)
        const ImU32 colTop = IM_COL32(255, 241, 118, 255);    // #fff176 Bright gold
        const ImU32 colMid = IM_COL32(255, 214, 0, 255);      // #ffd600 Rich Trickster yellow
        const ImU32 colBottom = IM_COL32(245, 158, 11, 255);  // #f59e0b Warm amber

        // Top half fill
        dl->AddRectFilledMultiColor(
            barP0,
            ImVec2(barP1.x, barP0.y + barH * 0.5f),
            colTop, colTop, colMid, colMid);

        // Bottom half fill
        dl->AddRectFilledMultiColor(
            ImVec2(barP0.x, barP0.y + barH * 0.5f),
            barP1,
            colMid, colMid, colBottom, colBottom);

        // Crisp Top Specular Sheen (White/Gold Highlight)
        dl->AddLine(
            ImVec2(barP0.x, barP0.y + 0.5f),
            ImVec2(barP1.x, barP0.y + 0.5f),
            IM_COL32(255, 255, 255, 230),
            1.0f);

        // Bottom Edge Bevel (Dark Amber)
        dl->AddLine(
            ImVec2(barP0.x, barP1.y - 0.5f),
            ImVec2(barP1.x, barP1.y - 0.5f),
            IM_COL32(217, 119, 6, 255),
            1.0f);

        // Animated diagonal sweep reflection
        dl->PushClipRect(barP0, barP1, true);
        const float skewX = barH * 0.7f;
        const float sweepPhase = fmodf(t * 1.15f, 2.0f) - 0.5f;
        const float sweepCenter = barP0.x + (maxBarW + skewX * 2.0f) * sweepPhase - skewX;

        dl->AddQuadFilled(
            ImVec2(sweepCenter + skewX - 16.0f, barP0.y),
            ImVec2(sweepCenter + skewX + 16.0f, barP0.y),
            ImVec2(sweepCenter - skewX + 16.0f, barP1.y),
            ImVec2(sweepCenter - skewX - 16.0f, barP1.y),
            IM_COL32(255, 255, 255, 75));

        dl->PopClipRect();

        // Right edge dividing border of the fill
        dl->AddLine(
            ImVec2(barP1.x - 0.5f, barP0.y),
            ImVec2(barP1.x - 0.5f, barP1.y),
            IM_COL32(217, 119, 6, 255),
            1.0f);
    }

    // 5. Outer Beveled White / Crisp Border
    dl->AddRect(
        p0,
        p1,
        IM_COL32(255, 255, 255, 255),
        2.0f,
        0,
        1.5f);
    dl->AddRect(
        ImVec2(p0.x - 1.0f, p0.y - 1.0f),
        ImVec2(p1.x + 1.0f, p1.y + 1.0f),
        IM_COL32(71, 85, 105, 170),
        2.5f,
        0,
        1.0f);

    // 6. Spinning Gears at Origin (Left side, tucked neatly on the outer track)
    if (showGears)
    {
        const bool isBusy = (f > 0.001f && f < 0.999f);
        const float gearSpeed = isBusy ? 2.5f : 0.6f;

        // Upper Orange Gear (nestled on left track border)
        RenderGear(
            dl,
            ImVec2(p0.x - 3.0f, p0.y + size.y * 0.5f - 4.0f),
            6.5f,
            7,
            IM_COL32(249, 115, 22, 255), // #f97316 Orange
            IM_COL32(194, 65, 12, 255),  // #c2410c Dark orange border
            IM_COL32(255, 237, 213, 255),// #ffedd5 Axle center
            t * gearSpeed);

        // Lower Lime Green Gear (nestled on bottom-left track border)
        RenderGear(
            dl,
            ImVec2(p0.x - 7.0f, p0.y + size.y * 0.5f + 4.0f),
            5.5f,
            6,
            IM_COL32(132, 204, 22, 255), // #84cc16 Lime
            IM_COL32(77, 124, 15, 255),  // #4d7c0f Dark lime border
            IM_COL32(236, 252, 203, 255),// #ecfccb Axle center
            -t * (gearSpeed * 1.2f));
    }

    // 7. Mascot Drill Indicator at the Leading Edge (barP1.x)
    const bool isDownloading = (f > 0.001f && f < 0.999f);
    if (showDrill && barW >= 2.0f && isDownloading)
    {
        const float jitterY = sinf(t * 35.0f) * 0.5f;
        const float jitterX = cosf(t * 28.0f) * 0.25f;
        const ImVec2 tipPos(barP0.x + barW + jitterX, p0.y + jitterY);

        // Sparkles floating around
        const float s1Alpha = sinf(t * 6.0f) * 0.35f + 0.65f;
        const float s2Alpha = cosf(t * 5.0f + 1.2f) * 0.35f + 0.65f;
        const float s3Alpha = sinf(t * 7.0f + 2.5f) * 0.35f + 0.65f;

        RenderSparkleStar(dl, ImVec2(tipPos.x - 8.0f, tipPos.y - 12.0f + sinf(t * 3.0f) * 1.5f), 3.0f, IM_COL32(56, 189, 248, 255), s1Alpha);
        RenderSparkleStar(dl, ImVec2(tipPos.x + 8.0f, tipPos.y - 13.0f + cosf(t * 3.5f) * 1.5f), 2.5f, IM_COL32(251, 191, 36, 255), s2Alpha);
        RenderSparkleStar(dl, ImVec2(tipPos.x - 9.0f, tipPos.y - 5.0f + sinf(t * 4.0f) * 1.0f), 2.0f, IM_COL32(244, 114, 182, 255), s3Alpha);
        RenderSparkleStar(dl, ImVec2(tipPos.x + 9.0f, tipPos.y - 6.0f + cosf(t * 4.5f) * 1.0f), 2.0f, IM_COL32(255, 255, 255, 255), s1Alpha);

        if (drillTexture_ && drillFrameCount_ > 0 && drillTexW_ > 0 && drillTexH_ > 0)
        {
            // Frame calculation: dynamically loop through drillFrameCount_ frames (~40 FPS downloading, ~20 FPS idle)
            const int frameIdx = static_cast<int>(fmodf(t * 40.0f, static_cast<float>(drillFrameCount_)));
            const float cellW = drillCellW_ > 0.0f ? drillCellW_ : 49.0f;
            const float cellH = drillCellH_ > 0.0f ? drillCellH_ : 64.0f;

            const float u0 = (frameIdx * cellW) / static_cast<float>(drillTexW_);
            const float v0 = 0.0f;
            const float u1 = ((frameIdx + 1) * cellW) / static_cast<float>(drillTexW_);
            const float v1 = cellH / static_cast<float>(drillTexH_);

            // Compact proportionate size ~20px so it sits neatly above the total progress bar
            const float targetH = 20.0f;
            const float scale = targetH / cellH;
            const float drawW = cellW * scale;
            const float drawH = cellH * scale;

            const ImVec2 spriteMin(tipPos.x - drawW * 0.5f, tipPos.y - drawH + 2.0f);
            const ImVec2 spriteMax(tipPos.x + drawW * 0.5f, tipPos.y + 2.0f);

            dl->AddImage(
                reinterpret_cast<ImTextureID>(drillTexture_),
                spriteMin,
                spriteMax,
                ImVec2(u0, v0),
                ImVec2(u1, v1),
                IM_COL32(255, 255, 255, 255));
        }
        else
        {
            RenderMascotDrillIndicator(dl, tipPos, t, isDownloading);
        }
    }

    ImGui::Dummy(size);
}

void LauncherView::RenderBeveledProgressBar(
    float fraction,
    const ImVec2& size,
    ImU32 colTop,
    ImU32 colBottom,
    ImU32 colHighlight,
    ImU32 colShadow,
    ImU32 colBorder,
    float rounding,
    bool showPercentage) noexcept
{
    // Redirect to the iconic Trickster Progress Bar
    RenderTricksterProgressBar(fraction, size, false, false, showPercentage, nullptr);
}

void LauncherView::SetSavedAccount(const std::string& account, bool remember) noexcept
{
    SetSavedAccounts(account, account.empty() ? std::vector<std::string>{} : std::vector<std::string>{ account }, remember, multiClient_);
}

void LauncherView::SetSavedAccounts(
    const std::string& activeAccount,
    const std::vector<std::string>& accounts,
    bool remember,
    bool multiClient) noexcept
{
    rememberAccount_ = remember;
    multiClient_ = multiClient;
    savedAccounts_ = accounts;
    if (!activeAccount.empty())
    {
        strncpy_s(accountBuffer_, activeAccount.c_str(), sizeof(accountBuffer_) - 1);
    }
    else if (!savedAccounts_.empty())
    {
        strncpy_s(accountBuffer_, savedAccounts_.front().c_str(), sizeof(accountBuffer_) - 1);
    }
}

void LauncherView::RemoveSavedAccountLocally(const std::string& account) noexcept
{
    auto it = std::find(savedAccounts_.begin(), savedAccounts_.end(), account);
    if (it != savedAccounts_.end())
    {
        savedAccounts_.erase(it);
    }
    if (strcmp(accountBuffer_, account.c_str()) == 0)
    {
        if (!savedAccounts_.empty())
        {
            strncpy_s(accountBuffer_, savedAccounts_.front().c_str(), sizeof(accountBuffer_) - 1);
        }
        else
        {
            accountBuffer_[0] = '\0';
        }
    }
}

bool LauncherView::HasSavedPassword(const std::string& account) const noexcept
{
    for (const auto& info : accountInfos_)
        if (info.id == account)
            return info.hasPassword;
    return false;
}

// ─────────────────────────────────────────────────────────────────────────────
// "Ceu Claro" layout (960x600): top bar, hero banner, progress card and the
// accounts panel with the primary Play button. Colours/metrics live in theme::.
// ─────────────────────────────────────────────────────────────────────────────

namespace
{
    constexpr float kPi = 3.14159265358979f;

    ImVec4 ToVec4(ImU32 c) noexcept { return ImGui::ColorConvertU32ToFloat4(c); }

    ImU32 WithAlpha(ImU32 c, int alpha) noexcept
    {
        return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(alpha & 0xFF) << IM_COL32_A_SHIFT);
    }

    /// Cuts a UTF-8 string so it fits in maxWidth with the current font, appending "...".
    std::string FitText(const std::string& text, float maxWidth)
    {
        if (ImGui::CalcTextSize(text.c_str()).x <= maxWidth)
            return text;
        std::string s = text;
        while (!s.empty())
        {
            // drop one UTF-8 code point
            size_t cut = s.size() - 1;
            while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80)
                --cut;
            s.erase(cut);
            if (ImGui::CalcTextSize((s + "...").c_str()).x <= maxWidth)
                return s + "...";
        }
        return "...";
    }

    /// First code point of an account id, upper-cased when ASCII.
    std::string AvatarInitial(const std::string& id)
    {
        if (id.empty())
            return "?";
        const unsigned char c = static_cast<unsigned char>(id[0]);
        if (c < 0x80)
            return std::string(1, static_cast<char>(toupper(c)));
        size_t len = 1;
        while (len < id.size() && (static_cast<unsigned char>(id[len]) & 0xC0) == 0x80)
            ++len;
        return id.substr(0, len);
    }

    std::string ReplaceToken(std::string text, const char* token, const std::string& value)
    {
        const auto pos = text.find(token);
        if (pos != std::string::npos)
            text.replace(pos, strlen(token), value);
        return text;
    }

    void DrawDashedRoundRect(ImDrawList* dl, ImVec2 p0, ImVec2 p1, ImU32 col, float rounding, float dash, float gap)
    {
        auto dashLine = [&](ImVec2 a, ImVec2 b)
        {
            const float len = sqrtf((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
            if (len <= 0.0f) return;
            const ImVec2 dir((b.x - a.x) / len, (b.y - a.y) / len);
            for (float t = 0.0f; t < len; t += dash + gap)
            {
                const float e = (std::min)(t + dash, len);
                dl->AddLine(ImVec2(a.x + dir.x * t, a.y + dir.y * t), ImVec2(a.x + dir.x * e, a.y + dir.y * e), col, 1.0f);
            }
        };
        dashLine(ImVec2(p0.x + rounding, p0.y + 0.5f), ImVec2(p1.x - rounding, p0.y + 0.5f));
        dashLine(ImVec2(p0.x + rounding, p1.y - 0.5f), ImVec2(p1.x - rounding, p1.y - 0.5f));
        dashLine(ImVec2(p0.x + 0.5f, p0.y + rounding), ImVec2(p0.x + 0.5f, p1.y - rounding));
        dashLine(ImVec2(p1.x - 0.5f, p0.y + rounding), ImVec2(p1.x - 0.5f, p1.y - rounding));
        // corners as short arcs
        dl->PathArcTo(ImVec2(p0.x + rounding, p0.y + rounding), rounding - 0.5f, kPi, kPi * 1.5f, 6);
        dl->PathStroke(col, 0, 1.0f);
        dl->PathArcTo(ImVec2(p1.x - rounding, p0.y + rounding), rounding - 0.5f, kPi * 1.5f, kPi * 2.0f, 6);
        dl->PathStroke(col, 0, 1.0f);
        dl->PathArcTo(ImVec2(p1.x - rounding, p1.y - rounding), rounding - 0.5f, 0.0f, kPi * 0.5f, 6);
        dl->PathStroke(col, 0, 1.0f);
        dl->PathArcTo(ImVec2(p0.x + rounding, p1.y - rounding), rounding - 0.5f, kPi * 0.5f, kPi, 6);
        dl->PathStroke(col, 0, 1.0f);
    }

    void DrawCard(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float rounding)
    {
        dl->AddRectFilled(ImVec2(p0.x, p0.y + 2.0f), ImVec2(p1.x, p1.y + 2.0f), theme::Shadow, rounding);
        dl->AddRectFilled(p0, p1, theme::Surface, rounding);
        dl->AddRect(p0, p1, theme::Border, rounding, 0, 1.0f);
    }
}

bool LauncherView::FlatButton(
    const char* id,
    const char* label,
    const ImVec2& pos,
    const ImVec2& size,
    FlatButtonKind kind,
    bool disabled,
    ImFont* font) noexcept
{
    ImGui::SetCursorPos(pos);
    ImGui::PushID(id);
    const bool pressed = ImGui::InvisibleButton("##flat", size);
    const bool hovered = !disabled && ImGui::IsItemHovered();
    const bool held = !disabled && ImGui::IsItemActive();
    ImGui::PopID();

    if (hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    float& anim = buttonHover_[id];
    const float dt = (std::min)(ImGui::GetIO().DeltaTime, 0.1f);
    anim += ((hovered ? 1.0f : 0.0f) - anim) * (std::min)(1.0f, dt * 14.0f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    const float rounding = size.y >= 48.0f ? theme::RadiusMd : theme::RadiusSm;

    ImU32 fill = 0;
    ImU32 border = 0;
    ImU32 text = theme::Text;
    switch (kind)
    {
    case FlatButtonKind::Primary:
        fill = disabled ? theme::PrimaryDisabled
                        : (held ? theme::PrimaryPressed : BlendCol(theme::Primary, theme::PrimaryHover, anim));
        text = theme::OnPrimary;
        if (!disabled)
        {
            // soft coloured shadow under the main call to action
            const int a = 50 + static_cast<int>(anim * 40.0f);
            dl->AddRectFilled(ImVec2(p0.x + 4.0f, p0.y + 6.0f), ImVec2(p1.x - 4.0f, p1.y + 4.0f), WithAlpha(theme::Primary, a), rounding);
        }
        break;
    case FlatButtonKind::Secondary:
        fill = held ? theme::PrimarySoft : BlendCol(theme::Surface, theme::SurfaceAlt, anim);
        border = disabled ? theme::Border : BlendCol(theme::BorderStrong, theme::Primary, anim * 0.7f);
        text = disabled ? theme::TextFaint : theme::Text;
        break;
    case FlatButtonKind::Ghost:
        fill = BlendCol(WithAlpha(theme::PrimarySoft, 0), theme::PrimarySoft, held ? 1.0f : anim);
        text = disabled ? theme::TextFaint : BlendCol(theme::TextMuted, theme::Text, anim);
        break;
    case FlatButtonKind::Chrome:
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

    return pressed && !disabled;
}

void LauncherView::SyncAccounts(const LauncherViewState& state) noexcept
{
    if (state.accountsRevision != accountsRevisionSeen_)
    {
        accountsRevisionSeen_ = state.accountsRevision;
        accountInfos_ = state.accounts;
        savedAccounts_.clear();
        for (const auto& info : accountInfos_)
            savedAccounts_.push_back(info.id);
        if (accountBuffer_[0] == '\0' && !savedAccounts_.empty() && !showLoginForm_)
            strncpy_s(accountBuffer_, savedAccounts_.front().c_str(), sizeof(accountBuffer_) - 1);
    }

    // Keep a valid selection: the last used account comes first in the list.
    const bool selectionValid = std::any_of(accountInfos_.begin(), accountInfos_.end(),
        [&](const SavedAccountInfo& a) { return a.id == selectedAccount_; });
    if (!selectionValid)
    {
        selectedAccount_.clear();
        if (accountBuffer_[0] != '\0')
        {
            for (const auto& a : accountInfos_)
                if (a.id == accountBuffer_)
                    selectedAccount_ = a.id;
        }
        if (selectedAccount_.empty() && !accountInfos_.empty())
            selectedAccount_ = accountInfos_.front().id;
    }

    // A finished authentication without error means the client was opened:
    // go back to the account list so another account can be started.
    if (wasAuthenticating_ && !state.isAuthenticating && state.authErrorText.empty())
    {
        showLoginForm_ = false;
        SecureZeroMemory(passwordBuffer_, sizeof(passwordBuffer_));
    }
    wasAuthenticating_ = state.isAuthenticating;
}

void LauncherView::BeginLoginForm(const std::string& account) noexcept
{
    showLoginForm_ = true;
    authErrorText_.clear();
    SecureZeroMemory(passwordBuffer_, sizeof(passwordBuffer_));
    if (account.empty())
    {
        accountBuffer_[0] = '\0';
        focusAccountNext_ = true;
    }
    else
    {
        strncpy_s(accountBuffer_, account.c_str(), sizeof(accountBuffer_) - 1);
        focusPasswordNext_ = true;
    }
    savePassword_ = account.empty() ? true : (HasSavedPassword(account) || savePassword_);
}

void LauncherView::RenderTopBar(const LauncherViewState& state, const LauncherViewEvents& events, bool modalActive) noexcept
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float w = static_cast<float>(kWidth);
    const float h = theme::TopBarH;

    dl->AddRectFilled(ImVec2(0, 0), ImVec2(w, h), theme::Surface, theme::WindowRounding, ImDrawFlags_RoundCornersTop);
    dl->AddLine(ImVec2(0, h - 0.5f), ImVec2(w, h - 0.5f), theme::Border, 1.0f);

    // Logo / title
    std::string titleStr = "Trickster";
    if (!config::WindowTitle.empty())
    {
        const int n = WideCharToMultiByte(CP_UTF8, 0, config::WindowTitle.c_str(), static_cast<int>(config::WindowTitle.size()), nullptr, 0, nullptr, nullptr);
        if (n > 0)
        {
            titleStr.assign(static_cast<size_t>(n), '\0');
            WideCharToMultiByte(CP_UTF8, 0, config::WindowTitle.c_str(), static_cast<int>(config::WindowTitle.size()), titleStr.data(), n, nullptr, nullptr);
        }
    }

    float x = theme::Pad;
    if (fontDisplay_) ImGui::PushFont(fontDisplay_);
    const std::string titleFit = FitText(titleStr, 300.0f);
    const ImVec2 titleSize = ImGui::CalcTextSize(titleFit.c_str());
    dl->AddText(ImVec2(x, floorf((h - titleSize.y) * 0.5f)), theme::Primary, titleFit.c_str());
    if (fontDisplay_) ImGui::PopFont();
    x += titleSize.x + 16.0f;

    // Subtitle as a soft pill (mirrors the "Inicio" nav pill of the mockup)
    if (!config::SubTitle.empty())
    {
        if (fontLabel_) ImGui::PushFont(fontLabel_);
        const std::string sub = FitText(config::SubTitle, 220.0f);
        const ImVec2 ss = ImGui::CalcTextSize(sub.c_str());
        const ImVec2 pp0(x, floorf((h - 28.0f) * 0.5f));
        const ImVec2 pp1(x + ss.x + 24.0f, pp0.y + 28.0f);
        dl->AddRectFilled(pp0, pp1, theme::PrimarySoft, theme::RadiusSm);
        dl->AddText(ImVec2(pp0.x + 12.0f, floorf(pp0.y + (28.0f - ss.y) * 0.5f)), theme::Text, sub.c_str());
        if (fontLabel_) ImGui::PopFont();
    }

    // Right side, laid out right-to-left: close, minimize, status, language.
    const float btn = 32.0f;
    const float by = floorf((h - btn) * 0.5f);
    float rx = w - theme::Pad - btn;

    // Close
    ImGui::SetCursorPos(ImVec2(rx, by));
    const bool closeClicked = ImGui::InvisibleButton("##btn_close", ImVec2(btn, btn));
    {
        const bool hov = !modalActive && ImGui::IsItemHovered();
        const ImVec2 c0 = ImGui::GetItemRectMin();
        const ImVec2 c1 = ImGui::GetItemRectMax();
        dl->AddRectFilled(c0, c1, hov ? theme::Danger : theme::Chrome, theme::RadiusSm);
        const ImU32 ic = hov ? theme::OnPrimary : theme::TextMuted;
        dl->AddLine(ImVec2(c0.x + 11, c0.y + 11), ImVec2(c1.x - 11, c1.y - 11), ic, 1.6f);
        dl->AddLine(ImVec2(c1.x - 11, c0.y + 11), ImVec2(c0.x + 11, c1.y - 11), ic, 1.6f);
    }
    if (!modalActive && closeClicked)
    {
        if (events.onExitClicked)
            events.onExitClicked();
        else
            shouldClose_ = true;
    }

    // Minimize
    rx -= btn + 8.0f;
    if (FlatButton("##btn_min", "", ImVec2(rx, by), ImVec2(btn, btn), FlatButtonKind::Chrome, modalActive, nullptr))
    {
        if (events.onMinimizeClicked)
            events.onMinimizeClicked();
    }
    {
        const ImVec2 m0 = ImGui::GetItemRectMin();
        dl->AddLine(ImVec2(m0.x + 11, m0.y + 16), ImVec2(m0.x + btn - 11, m0.y + 16), theme::TextMuted, 1.6f);
    }

    // Server status: dot + label
    std::string statusText = lang::GetString("status_unknown");
    ImU32 dotCol = theme::Warning;
    ImU32 statusCol = theme::TextMuted;
    if (state.serverStatus == ServerStatus::Online)
    {
        statusText = lang::GetString("status_online");
        dotCol = theme::Success;
        statusCol = theme::SuccessText;
    }
    else if (state.serverStatus == ServerStatus::Maintenance)
    {
        statusText = lang::GetString("status_maintenance");
        dotCol = theme::Danger;
        statusCol = theme::Danger;
    }
    else if (state.serverStatus == ServerStatus::Offline)
    {
        statusText = lang::GetString("status_offline");
        dotCol = theme::Danger;
        statusCol = theme::Danger;
    }
    if (fontLabel_) ImGui::PushFont(fontLabel_);
    const ImVec2 st = ImGui::CalcTextSize(statusText.c_str());
    rx -= 16.0f + st.x;
    const float pulse = (sinf(static_cast<float>(ImGui::GetTime()) * 3.0f) * 0.5f + 0.5f);
    dl->AddCircleFilled(ImVec2(rx, h * 0.5f), 4.0f + pulse * 3.0f, WithAlpha(dotCol, static_cast<int>(40 * (1.0f - pulse))));
    dl->AddCircleFilled(ImVec2(rx, h * 0.5f), 4.0f, dotCol);
    dl->AddText(ImVec2(rx + 10.0f, floorf((h - st.y) * 0.5f)), statusCol, statusText.c_str());
    if (fontLabel_) ImGui::PopFont();

    // Language chip -> popup with every available language
    rx -= 24.0f + 56.0f;
    std::string code = lang::GetCurrentLanguage();
    std::string shortCode = code.substr(0, 2);
    for (auto& ch : shortCode)
        ch = static_cast<char>(toupper(static_cast<unsigned char>(ch)));
    if (FlatButton("##btn_lang", shortCode.c_str(), ImVec2(rx, by), ImVec2(56.0f, btn), FlatButtonKind::Chrome, modalActive, fontLabel_))
        ImGui::OpenPopup("##lang_popup");

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 4.0f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ToVec4(theme::Surface));
    ImGui::PushStyleColor(ImGuiCol_Border, ToVec4(theme::Border));
    ImGui::PushStyleColor(ImGuiCol_Header, ToVec4(theme::PrimarySoft));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ToVec4(theme::SurfaceAlt));
    ImGui::PushStyleColor(ImGuiCol_Text, ToVec4(theme::Text));
    ImGui::SetNextWindowPos(ImVec2(rx, by + btn + 6.0f));
    if (ImGui::BeginPopup("##lang_popup"))
    {
        if (fontRegular_) ImGui::PushFont(fontRegular_);
        for (const auto& info : lang::GetAvailableLanguages())
        {
            const bool active = (info.code == code);
            if (ImGui::Selectable(info.displayName.c_str(), active, 0, ImVec2(180.0f, 0.0f)) && !active)
            {
                lang::SetLanguage(info.code);
                if (LauncherState::fileProgress.load(std::memory_order_relaxed) >= 1.0f)
                {
                    std::lock_guard<std::mutex> lock(LauncherState::fileStringMutex);
                    LauncherState::fileString = lang::GetString("launcher_worker_complete");
                }
            }
        }
        if (fontRegular_) ImGui::PopFont();
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar(3);
}

void LauncherView::RenderBanner(const ImVec2& p0, const ImVec2& p1) noexcept
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float r = theme::RadiusLg;

    dl->AddRectFilled(ImVec2(p0.x, p0.y + 2.0f), ImVec2(p1.x, p1.y + 2.0f), theme::Shadow, r);
    if (heroTexture_)
    {
        dl->AddImageRounded(reinterpret_cast<ImTextureID>(heroTexture_), p0, p1, heroTexUvMin_, heroTexUvMax_,
                            IM_COL32(255, 255, 255, 255), r);
    }
    else
    {
        dl->AddRectFilled(p0, p1, theme::BannerFill, r);
        // Soft clouds while the artwork is not available
        const float t = static_cast<float>(ImGui::GetTime());
        const float drift = sinf(t * 0.4f) * 12.0f;
        dl->PushClipRect(p0, p1, true);
        dl->AddCircleFilled(ImVec2(p0.x + 140.0f + drift, p0.y + 110.0f), 90.0f, IM_COL32(255, 255, 255, 70), 48);
        dl->AddCircleFilled(ImVec2(p0.x + 230.0f + drift, p0.y + 90.0f), 70.0f, IM_COL32(255, 255, 255, 60), 48);
        dl->AddCircleFilled(ImVec2(p1.x - 120.0f - drift, p0.y + 170.0f), 110.0f, IM_COL32(255, 255, 255, 55), 48);
        dl->AddCircleFilled(ImVec2(p1.x - 60.0f, p1.y - 40.0f), 140.0f, IM_COL32(29, 95, 209, 22), 48);
        dl->PopClipRect();
    }
    dl->AddRect(p0, p1, WithAlpha(theme::Border, 200), r, 0, 1.0f);

    // Event / news overlay card (bottom-left). The artwork already carries its own logo,
    // so the card is only drawn over the placeholder.
    if (heroTexture_)
        return;
    const std::string tag = lang::GetString("launcher_banner_tag");
    std::string headline = config::SubTitle.empty() ? std::string("Trickster Online") : config::SubTitle;

    if (fontDisplay_) ImGui::PushFont(fontDisplay_);
    headline = FitText(headline, 330.0f);
    const ImVec2 hs = ImGui::CalcTextSize(headline.c_str());
    if (fontDisplay_) ImGui::PopFont();
    if (fontCaption_) ImGui::PushFont(fontCaption_);
    const ImVec2 ts = ImGui::CalcTextSize(tag.c_str());
    if (fontCaption_) ImGui::PopFont();

    const float cardW = (std::max)(hs.x, ts.x) + 32.0f;
    const float cardH = 14.0f + ts.y + 4.0f + hs.y + 14.0f;
    const ImVec2 c0(p0.x + 24.0f, p1.y - 24.0f - cardH);
    const ImVec2 c1(c0.x + cardW, p1.y - 24.0f);
    dl->AddRectFilled(c0, c1, IM_COL32(255, 255, 255, 235), 12.0f);

    if (fontCaption_) ImGui::PushFont(fontCaption_);
    dl->AddText(ImVec2(c0.x + 16.0f, c0.y + 14.0f), theme::Primary, tag.c_str());
    if (fontCaption_) ImGui::PopFont();
    if (fontDisplay_) ImGui::PushFont(fontDisplay_);
    dl->AddText(ImVec2(c0.x + 16.0f, c0.y + 14.0f + ts.y + 4.0f), theme::Text, headline.c_str());
    if (fontDisplay_) ImGui::PopFont();
}

void LauncherView::RenderProgressCard(
    const ImVec2& p0,
    const ImVec2& p1,
    const LauncherViewState& state,
    const LauncherViewEvents& events,
    bool modalActive) noexcept
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    DrawCard(dl, p0, p1, theme::RadiusMd);

    const float x0 = p0.x + 18.0f;
    const float x1 = p1.x - 18.0f;
    const float innerW = x1 - x0;

    // Row 1: headline (status) + speed / size details on the right
    if (fontLabel_) ImGui::PushFont(fontLabel_);
    const float headlineMax = state.speedString.empty() ? innerW : innerW * 0.52f;
    const std::string headline = FitText(state.fileString, headlineMax);
    dl->AddText(ImVec2(x0, p0.y + 16.0f), theme::Text, headline.c_str());
    if (fontLabel_) ImGui::PopFont();
    const bool headlineCut = headline != state.fileString;

    if (!state.speedString.empty())
    {
        if (fontCaption_) ImGui::PushFont(fontCaption_);
        const std::string speed = FitText(state.speedString, innerW * 0.46f);
        const ImVec2 ss = ImGui::CalcTextSize(speed.c_str());
        dl->AddText(ImVec2(x1 - ss.x, p0.y + 18.0f), theme::TextMuted, speed.c_str());
        if (fontCaption_) ImGui::PopFont();
    }
    if (headlineCut && ImGui::IsMouseHoveringRect(ImVec2(x0, p0.y + 12.0f), ImVec2(x0 + headlineMax, p0.y + 36.0f)))
        ImGui::SetTooltip("%s", state.fileString.c_str());

    // Row 2: progress bar
    const float barY = p0.y + 46.0f;
    const float barH = 8.0f;
    const ImVec2 b0(x0, barY);
    const ImVec2 b1(x1, barY + barH);
    dl->AddRectFilled(b0, b1, theme::PrimarySoft, barH * 0.5f);

    const float t = static_cast<float>(ImGui::GetTime());
    const ImU32 barCol = state.isPaused ? theme::Warning : theme::Primary;
    if (state.isDownloading && state.progressIndeterminate)
    {
        const float seg = innerW * 0.25f;
        const float pos = fmodf(t * 0.6f, 1.0f) * (innerW + seg) - seg;
        dl->PushClipRect(b0, b1, true);
        dl->AddRectFilled(ImVec2(x0 + pos, barY), ImVec2(x0 + pos + seg, barY + barH), barCol, barH * 0.5f);
        dl->PopClipRect();
    }
    else
    {
        const float frac = (std::clamp)(animTotalProgress_, 0.0f, 1.0f);
        if (frac > 0.0f)
        {
            const float fx = x0 + (std::max)(barH, innerW * frac);
            dl->AddRectFilled(b0, ImVec2(fx, barY + barH), barCol, barH * 0.5f);
            if (state.isDownloading && !state.isPaused)
            {
                // moving highlight on the filled part
                const float span = fx - x0;
                const float hx = x0 + fmodf(t * 0.8f, 1.0f) * (span + 60.0f) - 60.0f;
                dl->PushClipRect(b0, ImVec2(fx, barY + barH), true);
                dl->AddRectFilledMultiColor(ImVec2(hx, barY), ImVec2(hx + 30.0f, barY + barH),
                    IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 90), IM_COL32(255, 255, 255, 90), IM_COL32(255, 255, 255, 0));
                dl->AddRectFilledMultiColor(ImVec2(hx + 30.0f, barY), ImVec2(hx + 60.0f, barY + barH),
                    IM_COL32(255, 255, 255, 90), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 90));
                dl->PopClipRect();
            }
        }
    }

    // Row 3: percentage + file counter on the left, pause/cancel on the right
    const float rowY = p1.y - 16.0f - 32.0f;
    std::string detail;
    const bool showPercent = state.isDownloading || (animTotalProgress_ > 0.0f && animTotalProgress_ < 0.999f);
    if (showPercent && !(state.isDownloading && state.progressIndeterminate))
        detail = std::to_string(static_cast<int>(animTotalProgress_ * 100.0f + 0.5f)) + "%";
    if (state.filesTotal > 0 && state.isDownloading)
    {
        std::string files = lang::GetString("launcher_files_progress");
        files = ReplaceToken(files, "{done}", std::to_string(state.filesDone));
        files = ReplaceToken(files, "{total}", std::to_string(state.filesTotal));
        detail += detail.empty() ? files : ("  \xC2\xB7  " + files);
    }
    if (!detail.empty())
    {
        if (fontCaption_) ImGui::PushFont(fontCaption_);
        const ImVec2 ds = ImGui::CalcTextSize(detail.c_str());
        dl->AddText(ImVec2(x0, floorf(rowY + (32.0f - ds.y) * 0.5f)), theme::TextMuted, detail.c_str());
        if (fontCaption_) ImGui::PopFont();
    }
    else if (!state.isDownloading && state.isGameEnabled && state.verifiedVersion > 0)
    {
        // "Client verified" seal: shown only after the latest signed manifest was checked.
        std::string seal = lang::GetString("launcher_verified_badge");
        seal = ReplaceToken(seal, "{version}", std::to_string(state.verifiedVersion));
        seal = ReplaceToken(seal, "{files}", std::to_string(state.verifiedFiles));
        if (fontCaption_) ImGui::PushFont(fontCaption_);
        seal = FitText(seal, innerW - 30.0f);
        const ImVec2 ss = ImGui::CalcTextSize(seal.c_str());
        const float h = 26.0f;
        const float y = floorf(rowY + (32.0f - h) * 0.5f);
        const float w = 30.0f + ss.x + 12.0f;
        dl->AddRectFilled(ImVec2(x0, y), ImVec2(x0 + w, y + h), theme::SuccessSoft, h * 0.5f);
        // check mark
        const ImVec2 c(x0 + 15.0f, y + h * 0.5f);
        dl->AddCircleFilled(c, 7.0f, theme::Success, 16);
        dl->AddPolyline(std::array<ImVec2, 3>{ ImVec2(c.x - 3.5f, c.y + 0.2f), ImVec2(c.x - 1.0f, c.y + 2.7f), ImVec2(c.x + 3.6f, c.y - 2.4f) }.data(),
                        3, IM_COL32(255, 255, 255, 255), ImDrawFlags_None, 1.6f);
        dl->AddText(ImVec2(x0 + 28.0f, floorf(y + (h - ss.y) * 0.5f)), theme::SuccessText, seal.c_str());
        if (fontCaption_) ImGui::PopFont();
    }

    if (state.isDownloading)
    {
        const std::string cancelLabel = lang::GetString("launcher_cancel");
        const std::string pauseLabel = lang::GetString(state.isPaused ? "launcher_resume" : "launcher_pause");
        const float cancelW = 96.0f;
        const float pauseW = 104.0f;
        if (FlatButton("##btn_cancel_dl", cancelLabel.c_str(), ImVec2(x1 - cancelW, rowY), ImVec2(cancelW, 32.0f),
                       FlatButtonKind::Ghost, modalActive, fontLabel_))
        {
            if (events.onCancelClicked)
                events.onCancelClicked();
        }
        if (FlatButton("##btn_pause", pauseLabel.c_str(), ImVec2(x1 - cancelW - 8.0f - pauseW, rowY), ImVec2(pauseW, 32.0f),
                       FlatButtonKind::Secondary, modalActive, fontLabel_))
        {
            if (state.isPaused && events.onResumeClicked)
                events.onResumeClicked();
            else if (!state.isPaused && events.onPauseClicked)
                events.onPauseClicked();
        }
    }
}

void LauncherView::RenderAccountList(
    const ImVec2& p0,
    const ImVec2& size,
    const LauncherViewState& state,
    const LauncherViewEvents& events,
    bool modalActive) noexcept
{
    ImGui::SetCursorPos(p0);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 3.0f);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ToVec4(theme::BorderStrong));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, ToVec4(theme::TextFaint));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, ToVec4(theme::TextMuted));

    const float cardH = 56.0f;
    const float gap = 8.0f;
    const float listContentH = accountInfos_.size() * (cardH + gap) + 44.0f + 2.0f;
    const bool needsScroll = listContentH > size.y;
    const float itemW = size.x - (needsScroll ? 10.0f : 0.0f);

    ImGui::BeginChild("##accounts_list", size, false, ImGuiWindowFlags_NoBackground);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    std::string toRemove;
    std::string toForget;
    std::string toPlay;
    std::string toLoginForm;
    bool addAccount = false;

    const bool interactive = !modalActive && !state.isAuthenticating;

    for (size_t i = 0; i < accountInfos_.size(); ++i)
    {
        const SavedAccountInfo& info = accountInfos_[i];
        ImGui::PushID(static_cast<int>(i));

        // Two non-overlapping hit areas: the card body and the "..." menu on its right.
        const ImVec2 local = ImGui::GetCursorPos();
        const float moreW = 36.0f;
        const bool clicked = ImGui::InvisibleButton("##acc", ImVec2(itemW - moreW, cardH));
        const bool bodyHovered = interactive && ImGui::IsItemHovered();
        const bool doubleClicked = bodyHovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        const bool rightClicked = interactive && ImGui::IsItemClicked(ImGuiMouseButton_Right);
        const ImVec2 a0 = ImGui::GetItemRectMin();
        const ImVec2 a1(a0.x + itemW, a0.y + cardH);

        ImGui::SetCursorPos(ImVec2(local.x + itemW - moreW, local.y));
        const bool moreClicked = ImGui::InvisibleButton("##more", ImVec2(moreW, cardH));
        const bool moreHovered = interactive && ImGui::IsItemHovered();
        const bool moreRightClicked = interactive && ImGui::IsItemClicked(ImGuiMouseButton_Right);
        ImGui::SetCursorPos(ImVec2(local.x, local.y + cardH + gap));

        const bool hovered = bodyHovered || moreHovered;
        if (hovered)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

        if (interactive && clicked)
        {
            selectedAccount_ = info.id;
            if (!showLoginForm_)
                strncpy_s(accountBuffer_, info.id.c_str(), sizeof(accountBuffer_) - 1);
        }
        if (interactive && doubleClicked)
            toPlay = info.id;
        if (rightClicked || moreRightClicked || (interactive && moreClicked))
        {
            selectedAccount_ = info.id;
            ImGui::OpenPopup("##acc_menu");
        }

        const bool selected = (info.id == selectedAccount_);
        const ImU32 fill = selected ? theme::SurfaceAlt : (hovered ? theme::SurfaceHover : theme::Surface);
        dl->AddRectFilled(a0, a1, fill, 12.0f);
        if (selected)
            dl->AddRect(ImVec2(a0.x + 1.0f, a0.y + 1.0f), ImVec2(a1.x - 1.0f, a1.y - 1.0f), theme::Primary, 11.0f, 0, 2.0f);
        else
            dl->AddRect(a0, a1, hovered ? theme::BorderStrong : theme::Border, 12.0f, 0, 1.0f);

        // Avatar
        const ImVec2 avatarC(a0.x + 12.0f + 16.0f, (a0.y + a1.y) * 0.5f);
        dl->AddCircleFilled(avatarC, 16.0f, selected ? theme::Primary : theme::PrimarySoft, 32);
        if (fontLabel_) ImGui::PushFont(fontLabel_);
        const std::string initial = AvatarInitial(info.id);
        const ImVec2 is = ImGui::CalcTextSize(initial.c_str());
        dl->AddText(ImVec2(floorf(avatarC.x - is.x * 0.5f), floorf(avatarC.y - is.y * 0.5f)),
                    selected ? theme::OnPrimary : theme::Primary, initial.c_str());

        // Name + subtitle
        const float textX = a0.x + 12.0f + 32.0f + 10.0f;
        const float textMaxW = a1.x - textX - 34.0f;
        const std::string name = FitText(info.nickname.empty() ? info.id : info.nickname, textMaxW);
        dl->AddText(ImVec2(textX, a0.y + 10.0f), theme::Text, name.c_str());
        if (fontLabel_) ImGui::PopFont();

        std::string subtitle;
        ImU32 subCol = theme::TextMuted;
        if (info.isRunning)
        {
            subCol = theme::SuccessText;
        }
        else if (info.hasPassword)
        {
            subtitle = lang::GetString("launcher_account_saved_password");
        }
        else
        {
            subtitle = lang::GetString("launcher_account_needs_password");
            subCol = theme::TextFaint;
        }
        if (fontCaption_) ImGui::PushFont(fontCaption_);
        if (info.isRunning)
        {
            // draw the dot as a circle (the font may not have U+25CF)
            subtitle = lang::GetString("launcher_account_playing");
            dl->AddCircleFilled(ImVec2(textX + 4.0f, a0.y + 38.0f), 3.5f, theme::Success);
            dl->AddText(ImVec2(textX + 12.0f, a0.y + 30.0f), subCol, FitText(subtitle, textMaxW - 12.0f).c_str());
        }
        else
        {
            dl->AddText(ImVec2(textX, a0.y + 30.0f), subCol, FitText(subtitle, textMaxW).c_str());
        }
        if (fontCaption_) ImGui::PopFont();

        // "..." menu glyph (visible on hover / selection)
        if (hovered || selected)
        {
            const ImVec2 m0(a1.x - 32.0f, a0.y + (cardH - 24.0f) * 0.5f);
            if (moreHovered)
                dl->AddRectFilled(m0, ImVec2(m0.x + 24.0f, m0.y + 24.0f), theme::PrimarySoft, 6.0f);
            for (int d = -1; d <= 1; ++d)
                dl->AddCircleFilled(ImVec2(m0.x + 12.0f + d * 5.0f, m0.y + 12.0f), 1.8f, theme::TextMuted);
        }
        if (moreHovered)
            ImGui::SetTooltip("%s", lang::GetString("launcher_account_menu_hint").c_str());

        // Context menu
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 10.0f);
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ToVec4(theme::Surface));
        ImGui::PushStyleColor(ImGuiCol_Border, ToVec4(theme::Border));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ToVec4(theme::SurfaceAlt));
        ImGui::PushStyleColor(ImGuiCol_Text, ToVec4(theme::Text));
        if (ImGui::BeginPopup("##acc_menu"))
        {
            if (fontRegular_) ImGui::PushFont(fontRegular_);
            if (ImGui::Selectable(lang::GetString("launcher_account_type_password").c_str(), false, 0, ImVec2(200.0f, 0.0f)))
                toLoginForm = info.id;
            if (info.hasPassword && ImGui::Selectable(lang::GetString("launcher_forget_password").c_str(), false, 0, ImVec2(200.0f, 0.0f)))
                toForget = info.id;
            ImGui::Separator();
            ImGui::PushStyleColor(ImGuiCol_Text, ToVec4(theme::Danger));
            if (ImGui::Selectable(lang::GetString("launcher_remove_account").c_str(), false, 0, ImVec2(200.0f, 0.0f)))
                toRemove = info.id;
            ImGui::PopStyleColor();
            if (fontRegular_) ImGui::PopFont();
            ImGui::EndPopup();
        }
        ImGui::PopStyleColor(4);
        ImGui::PopStyleVar(2);

        ImGui::PopID();
    }

    if (accountInfos_.empty())
    {
        if (fontCaption_) ImGui::PushFont(fontCaption_);
        ImGui::PushStyleColor(ImGuiCol_Text, ToVec4(theme::TextMuted));
        ImGui::PushTextWrapPos(itemW);
        ImGui::TextWrapped("%s", lang::GetString("launcher_no_accounts_hint").c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        if (fontCaption_) ImGui::PopFont();
        ImGui::Dummy(ImVec2(1.0f, 6.0f));
    }

    // "+ Add account" (dashed)
    {
        const bool clicked = ImGui::InvisibleButton("##add_account", ImVec2(itemW, 44.0f));
        const bool hovered = interactive && ImGui::IsItemHovered();
        const ImVec2 d0 = ImGui::GetItemRectMin();
        const ImVec2 d1 = ImGui::GetItemRectMax();
        if (hovered)
        {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            dl->AddRectFilled(d0, d1, theme::SurfaceAlt, 12.0f);
        }
        DrawDashedRoundRect(dl, d0, d1, hovered ? theme::Primary : theme::BorderStrong, 12.0f, 5.0f, 4.0f);
        if (fontLabel_) ImGui::PushFont(fontLabel_);
        const std::string label = "+  " + lang::GetString("launcher_add_account");
        const ImVec2 ls = ImGui::CalcTextSize(label.c_str());
        dl->AddText(ImVec2(floorf(d0.x + (itemW - ls.x) * 0.5f), floorf(d0.y + (44.0f - ls.y) * 0.5f)), theme::Primary, label.c_str());
        if (fontLabel_) ImGui::PopFont();
        if (interactive && clicked)
            addAccount = true;
    }

    ImGui::EndChild();
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(2);

    if (!toRemove.empty())
    {
        RemoveSavedAccountLocally(toRemove);
        accountInfos_.erase(std::remove_if(accountInfos_.begin(), accountInfos_.end(),
            [&](const SavedAccountInfo& a) { return a.id == toRemove; }), accountInfos_.end());
        if (selectedAccount_ == toRemove)
            selectedAccount_.clear();
        if (events.onAccountRemoved)
            events.onAccountRemoved(toRemove);
    }
    if (!toForget.empty() && events.onForgetPassword)
        events.onForgetPassword(toForget);
    if (!toLoginForm.empty())
        BeginLoginForm(toLoginForm);
    if (addAccount)
        BeginLoginForm(std::string());
    if (!toPlay.empty())
        StartPlay(toPlay, state, events);
}

void LauncherView::StartPlay(const std::string& account, const LauncherViewState& state, const LauncherViewEvents& events) noexcept
{
    if (!state.isGameEnabled || state.isAuthenticating)
        return;
    if (events.onPlayClicked)
        events.onPlayClicked();

    if (!account.empty() && HasSavedPassword(account) && events.onQuickLogin)
    {
        authErrorText_.clear();
        strncpy_s(accountBuffer_, account.c_str(), sizeof(accountBuffer_) - 1);
        events.onQuickLogin(account);
        return;
    }
    BeginLoginForm(account);
}

bool LauncherView::RenderLoginFields(
    const ImVec2& p0,
    float width,
    const LauncherViewState& state,
    const LauncherViewEvents& events) noexcept
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float y = p0.y;

    // Header: back + title
    if (FlatButton("##btn_back", "", ImVec2(p0.x, y), ImVec2(28.0f, 28.0f), FlatButtonKind::Ghost, state.isAuthenticating, nullptr))
    {
        showLoginForm_ = false;
        authErrorText_.clear();
        SecureZeroMemory(passwordBuffer_, sizeof(passwordBuffer_));
        if (!selectedAccount_.empty())
            strncpy_s(accountBuffer_, selectedAccount_.c_str(), sizeof(accountBuffer_) - 1);
    }
    {
        const ImVec2 b0 = ImGui::GetItemRectMin();
        dl->AddLine(ImVec2(b0.x + 16.0f, b0.y + 8.0f), ImVec2(b0.x + 10.0f, b0.y + 14.0f), theme::TextMuted, 1.8f);
        dl->AddLine(ImVec2(b0.x + 10.0f, b0.y + 14.0f), ImVec2(b0.x + 16.0f, b0.y + 20.0f), theme::TextMuted, 1.8f);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", lang::GetString("launcher_login_back").c_str());

    if (fontLabel_) ImGui::PushFont(fontLabel_);
    const std::string title = lang::GetString("launcher_login_title");
    const ImVec2 ts = ImGui::CalcTextSize(title.c_str());
    dl->AddText(ImVec2(p0.x + 36.0f, floorf(y + (28.0f - ts.y) * 0.5f)), theme::Text, title.c_str());
    if (fontLabel_) ImGui::PopFont();
    y += 40.0f;

    // Inputs
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f, 9.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ToVec4(theme::Surface));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ToVec4(theme::SurfaceHover));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ToVec4(theme::Surface));
    ImGui::PushStyleColor(ImGuiCol_Border, ToVec4(theme::BorderStrong));
    ImGui::PushStyleColor(ImGuiCol_Text, ToVec4(theme::Text));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, ToVec4(theme::TextFaint));
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, ToVec4(WithAlpha(theme::Primary, 70)));

    if (fontRegular_) ImGui::PushFont(fontRegular_);
    const ImGuiInputTextFlags inputFlags = state.isAuthenticating
        ? (ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_EnterReturnsTrue)
        : ImGuiInputTextFlags_EnterReturnsTrue;

    ImGui::SetCursorPos(ImVec2(p0.x, y));
    ImGui::SetNextItemWidth(width);
    if (focusAccountNext_)
    {
        ImGui::SetKeyboardFocusHere();
        focusAccountNext_ = false;
    }
    const bool enterAccount = ImGui::InputTextWithHint("##account_input", lang::GetString("launcher_login_account").c_str(),
                                                       accountBuffer_, sizeof(accountBuffer_), inputFlags);
    y += 44.0f;

    ImGui::SetCursorPos(ImVec2(p0.x, y));
    ImGui::SetNextItemWidth(width);
    if (focusPasswordNext_ || (enterAccount && passwordBuffer_[0] == '\0'))
    {
        ImGui::SetKeyboardFocusHere();
        focusPasswordNext_ = false;
    }
    const bool enterPass = ImGui::InputTextWithHint("##password_input", lang::GetString("launcher_login_password").c_str(),
                                                    passwordBuffer_, sizeof(passwordBuffer_), ImGuiInputTextFlags_Password | inputFlags);
    if (fontRegular_) ImGui::PopFont();
    y += 50.0f;

    ImGui::PopStyleColor(7);
    ImGui::PopStyleVar(3);

    // Options (stacked checkboxes)
    if (fontCaption_) ImGui::PushFont(fontCaption_);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3.0f, 3.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ToVec4(theme::Surface));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ToVec4(theme::SurfaceAlt));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ToVec4(theme::PrimarySoft));
    ImGui::PushStyleColor(ImGuiCol_Border, ToVec4(theme::BorderStrong));
    ImGui::PushStyleColor(ImGuiCol_CheckMark, ToVec4(theme::Primary));
    ImGui::PushStyleColor(ImGuiCol_Text, ToVec4(theme::TextMuted));

    ImGui::SetCursorPos(ImVec2(p0.x, y));
    ImGui::Checkbox(lang::GetString("launcher_login_remember").c_str(), &rememberAccount_);
    y += 26.0f;

    if (!rememberAccount_)
        savePassword_ = false;
    ImGui::SetCursorPos(ImVec2(p0.x, y));
    ImGui::BeginDisabled(!rememberAccount_);
    ImGui::Checkbox(lang::GetString("launcher_save_password").c_str(), &savePassword_);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", lang::GetString("launcher_save_password_hint").c_str());
    y += 26.0f;

    ImGui::SetCursorPos(ImVec2(p0.x, y));
    if (ImGui::Checkbox(lang::GetString("launcher_multi_client").c_str(), &multiClient_))
    {
        if (events.onMultiClientToggled)
            events.onMultiClientToggled(multiClient_);
    }

    ImGui::PopStyleColor(6);
    ImGui::PopStyleVar(3);
    if (fontCaption_) ImGui::PopFont();

    return enterPass || (enterAccount && passwordBuffer_[0] != '\0');
}

void LauncherView::SubmitLogin(const LauncherViewEvents& events) noexcept
{
    if (strchr(accountBuffer_, ',') != nullptr || strchr(passwordBuffer_, ',') != nullptr)
    {
        authErrorText_ = "Credentials cannot contain commas (,).";
        return;
    }
    authErrorText_.clear();
    if (events.onConnectClicked)
    {
        selectedAccount_ = accountBuffer_;
        events.onConnectClicked(accountBuffer_, passwordBuffer_, rememberAccount_,
                                rememberAccount_ && savePassword_, multiClient_);
    }
    SecureZeroMemory(passwordBuffer_, sizeof(passwordBuffer_));
}

void LauncherView::RenderAccountsPanel(
    const ImVec2& p0,
    const ImVec2& p1,
    const LauncherViewState& state,
    const LauncherViewEvents& events,
    bool modalActive) noexcept
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    DrawCard(dl, p0, p1, theme::RadiusLg);

    const float pad = 18.0f;
    const float x0 = p0.x + pad;
    const float innerW = (p1.x - p0.x) - pad * 2.0f;

    // Title + running clients badge
    if (fontDisplay_) ImGui::PushFont(fontDisplay_);
    const std::string title = lang::GetString("launcher_accounts_title");
    dl->AddText(ImVec2(x0, p0.y + 16.0f), theme::Text, title.c_str());
    if (fontDisplay_) ImGui::PopFont();

    if (state.runningClients > 0)
    {
        if (fontCaption_) ImGui::PushFont(fontCaption_);
        const std::string badge = ReplaceToken(lang::GetString("launcher_clients_open_badge"), "{n}", std::to_string(state.runningClients));
        const ImVec2 bs = ImGui::CalcTextSize(badge.c_str());
        const ImVec2 b1(p1.x - pad, p0.y + 18.0f + 24.0f);
        const ImVec2 b0(b1.x - bs.x - 26.0f, p0.y + 18.0f);
        dl->AddRectFilled(b0, b1, theme::SuccessSoft, 12.0f);
        dl->AddCircleFilled(ImVec2(b0.x + 11.0f, (b0.y + b1.y) * 0.5f), 3.5f, theme::Success);
        dl->AddText(ImVec2(b0.x + 19.0f, floorf(b0.y + (24.0f - bs.y) * 0.5f)), theme::SuccessText, badge.c_str());
        if (fontCaption_) ImGui::PopFont();
        if (ImGui::IsMouseHoveringRect(b0, b1))
            ImGui::SetTooltip("%s", ReplaceToken(lang::GetString("launcher_clients_running"), "{n}", std::to_string(state.runningClients)).c_str());
    }

    // Bottom stack (from the bottom up): secondary buttons, Play, status line.
    const float secH = 36.0f;
    const float secY = p1.y - pad - secH;
    const float playH = 60.0f;
    const float playY = secY - 10.0f - playH;
    const float statusH = 34.0f;
    const float statusY = playY - 8.0f - statusH;
    const float listY = p0.y + 16.0f + 40.0f;
    const float listH = statusY - 6.0f - listY;

    bool submit = false;
    if (showLoginForm_)
        submit = RenderLoginFields(ImVec2(x0, listY), innerW, state, events);
    else
        RenderAccountList(ImVec2(x0, listY), ImVec2(innerW, listH), state, events, modalActive);

    // Status line (authenticating / errors)
    std::string statusText;
    ImU32 statusCol = theme::TextMuted;
    if (state.isAuthenticating)
    {
        statusText = lang::GetString("launcher_authenticating");
        statusCol = theme::Primary;
    }
    else if (!state.authErrorText.empty())
    {
        statusText = state.authErrorText;
        statusCol = theme::Danger;
    }
    else if (!authErrorText_.empty())
    {
        statusText = authErrorText_;
        statusCol = theme::Danger;
    }
    else if (!showLoginForm_ && !selectedAccount_.empty() && state.isGameEnabled)
    {
        statusText = HasSavedPassword(selectedAccount_) ? lang::GetString("launcher_quick_login_hint")
                                                        : lang::GetString("launcher_account_will_ask_password");
    }
    if (!statusText.empty())
    {
        if (fontCaption_) ImGui::PushFont(fontCaption_);
        ImGui::SetCursorPos(ImVec2(x0, statusY + 4.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, ToVec4(statusCol));
        ImGui::PushTextWrapPos(x0 + innerW);
        ImGui::TextWrapped("%s", statusText.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        if (fontCaption_) ImGui::PopFont();
    }

    // Primary button
    const bool playLocked = !state.isGameEnabled || modalActive || state.isAuthenticating;
    std::string playLabel;
    if (state.isAuthenticating)
        playLabel = "...";
    else if (showLoginForm_)
        playLabel = lang::GetString("launcher_connect_short");
    else
        playLabel = lang::GetString("launcher_play");

    if (FlatButton("##play_btn", playLabel.c_str(), ImVec2(x0, playY), ImVec2(innerW, playH),
                   FlatButtonKind::Primary, playLocked, fontDisplay_))
    {
        if (showLoginForm_)
            submit = true;
        else
            StartPlay(selectedAccount_, state, events);
    }
    if (!state.isGameEnabled && !state.isAuthenticating && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", lang::GetString("launcher_play_locked_hint").c_str());

    if (submit && showLoginForm_ && !state.isAuthenticating && state.isGameEnabled && !modalActive)
        SubmitLogin(events);

    // Secondary buttons
    const float half = (innerW - 8.0f) * 0.5f;
    const bool checkLocked = !state.isCheckEnabled || modalActive || state.isDownloading;
    if (FlatButton("##btn_check", lang::GetString("launcher_verify_short").c_str(), ImVec2(x0, secY), ImVec2(half, secH),
                   FlatButtonKind::Secondary, checkLocked, fontLabel_))
    {
        if (events.onCheckClicked)
            events.onCheckClicked();
    }
    const bool optionLocked = !state.isOptionEnabled || modalActive;
    if (FlatButton("##btn_options", lang::GetString("launcher_options_short").c_str(), ImVec2(x0 + half + 8.0f, secY), ImVec2(half, secH),
                   FlatButtonKind::Secondary, optionLocked, fontLabel_))
    {
        OpenSettings();
        if (events.onOptionClicked)
            events.onOptionClicked();
    }
}

void LauncherView::Render(
    const LauncherViewState& state,
    const LauncherViewEvents& events) noexcept
{
    ProcessPendingTextureUploads();
    SyncAccounts(state);

    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos({ 0, 0 });
    ImGui::SetNextWindowSize({ static_cast<float>(kWidth), static_cast<float>(kHeight) });

    // Smooth interpolation towards the target progress values
    float dt = io.DeltaTime;
    if (dt <= 0.0f) dt = 1.0f / 60.0f;
    if (dt > 0.1f) dt = 0.1f;
    const float lerpFactor = 1.0f - expf(-14.0f * dt);
    animFileProgress_ += (state.fileProgress - animFileProgress_) * lerpFactor;
    animTotalProgress_ += (state.totalProgress - animTotalProgress_) * lerpFactor;
    if (fabsf(animFileProgress_ - state.fileProgress) < 0.0005f)
        animFileProgress_ = state.fileProgress;
    if (fabsf(animTotalProgress_ - state.totalProgress) < 0.0005f)
        animTotalProgress_ = state.totalProgress;

    const bool modalActive = setupModal_.IsOpen();

    bool showWindow = true;
    const bool opened = ImGui::Begin(
        "##MainWindow",
        &showWindow,
        nullptr,
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBackground);

    if (opened)
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 win(static_cast<float>(kWidth), static_cast<float>(kHeight));

        dl->AddRectFilled(ImVec2(0, 0), win, theme::Bg, theme::WindowRounding);

        RenderTopBar(state, events, modalActive);

        const float contentY = theme::TopBarH + theme::Pad;
        const float contentBottom = win.y - theme::Pad;
        const float panelX = win.x - theme::Pad - theme::PanelW;
        const float leftX0 = theme::Pad;
        const float leftX1 = panelX - theme::Pad;
        const float progressY = contentBottom - theme::ProgressCardH;

        RenderBanner(ImVec2(leftX0, contentY), ImVec2(leftX1, progressY - 16.0f));
        RenderProgressCard(ImVec2(leftX0, progressY), ImVec2(leftX1, contentBottom), state, events, modalActive);
        RenderAccountsPanel(ImVec2(panelX, contentY), ImVec2(win.x - theme::Pad, contentBottom), state, events, modalActive);

        dl->AddRect(ImVec2(0, 0), win, theme::BorderStrong, theme::WindowRounding, 0, 1.0f);
    }
    ImGui::End();

    // ── Setup Modal Layer (Dedicated independent overlay window) ──
    setupModal_.Render(SetupModal::Fonts{ fontRegular_, fontLabel_, fontCaption_, fontDisplay_ },
                       ImVec2(static_cast<float>(kWidth), static_cast<float>(kHeight)));

    if (!showWindow)
        shouldClose_ = true;
}

static UINT GetNextPowerOfTwo(UINT n) noexcept
{
    UINT pow = 1;
    while (pow < n)
        pow <<= 1;
    return pow;
}

void LauncherView::ProcessPendingTextureUploads() noexcept
{
    if (!d3dDevice_) return;

    // ── Process Hero Texture Upload ──
    std::unique_ptr<DecodedHeroData> heroData;
    {
        std::lock_guard<std::mutex> lock(heroMutex_);
        if (pendingHero_)
            heroData = std::move(pendingHero_);
    }

    if (heroData && !heroData->pixels.empty() && heroData->width > 0 && heroData->height > 0)
    {
        if (heroTexture_)
        {
            heroTexture_->Release();
            heroTexture_ = nullptr;
        }

        const int width = heroData->width;
        const int height = heroData->height;
        const UINT texW = GetNextPowerOfTwo(static_cast<UINT>(width));
        const UINT texH = GetNextPowerOfTwo(static_cast<UINT>(height));

        LPDIRECT3DTEXTURE9 texture = nullptr;
        HRESULT hr = d3dDevice_->CreateTexture(
            texW, texH, 1,
            D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
            &texture, nullptr);

        if (FAILED(hr) || !texture)
        {
            hr = d3dDevice_->CreateTexture(
                texW, texH, 1,
                0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED,
                &texture, nullptr);
        }

        if (SUCCEEDED(hr) && texture)
        {
            D3DLOCKED_RECT rect;
            HRESULT lockHr = texture->LockRect(0, &rect, nullptr, D3DLOCK_DISCARD);
            if (FAILED(lockHr))
                lockHr = texture->LockRect(0, &rect, nullptr, 0);

            if (SUCCEEDED(lockHr))
            {
                unsigned char* dest = static_cast<unsigned char*>(rect.pBits);
                std::memset(dest, 0, rect.Pitch * texH);

                const unsigned char* src = heroData->pixels.data();
                for (int y = 0; y < height; ++y)
                {
                    unsigned char* rowDest = dest + y * rect.Pitch;
                    const unsigned char* rowSrc = src + y * width * 4;
                    for (int x = 0; x < width; ++x)
                    {
                        rowDest[x * 4 + 0] = rowSrc[x * 4 + 2]; // B
                        rowDest[x * 4 + 1] = rowSrc[x * 4 + 1]; // G
                        rowDest[x * 4 + 2] = rowSrc[x * 4 + 0]; // R
                        rowDest[x * 4 + 3] = rowSrc[x * 4 + 3]; // A
                    }
                }
                texture->UnlockRect(0);
                heroTexture_ = texture;

                constexpr float targetW = theme::BannerW;
                constexpr float targetH = theme::BannerH;
                constexpr float targetAspect = targetW / targetH;

                const float imgW = static_cast<float>(width);
                const float imgH = static_cast<float>(height);
                const float imgAspect = imgW / imgH;

                float cropX0 = 0.0f, cropY0 = 0.0f;
                float cropX1 = imgW, cropY1 = imgH;

                if (imgAspect > targetAspect)
                {
                    const float visibleW = imgH * targetAspect;
                    const float offset = (imgW - visibleW) * 0.5f;
                    cropX0 = offset;
                    cropX1 = offset + visibleW;
                }
                else if (imgAspect < targetAspect)
                {
                    const float visibleH = imgW / targetAspect;
                    const float offset = (imgH - visibleH) * 0.5f;
                    cropY0 = offset;
                    cropY1 = offset + visibleH;
                }

                heroTexUvMin_ = ImVec2(cropX0 / static_cast<float>(texW), cropY0 / static_cast<float>(texH));
                heroTexUvMax_ = ImVec2(cropX1 / static_cast<float>(texW), cropY1 / static_cast<float>(texH));

                Logger::Log("Hero texture uploaded to GPU successfully from '" + heroData->loadedPath + "' (" + std::to_string(width) + "x" + std::to_string(height) + ")");
            }
            else
            {
                texture->Release();
            }
        }
    }

    // ── Process Drill Texture Upload ──
    std::unique_ptr<DecodedDrillData> drillData;
    {
        std::lock_guard<std::mutex> lock(drillMutex_);
        if (pendingDrill_)
            drillData = std::move(pendingDrill_);
    }

    if (drillData && !drillData->stitched.empty() && drillData->totalW > 0 && drillData->totalH > 0)
    {
        if (drillTexture_)
        {
            drillTexture_->Release();
            drillTexture_ = nullptr;
        }

        const int totalW = drillData->totalW;
        const int totalH = drillData->totalH;
        const UINT texW = GetNextPowerOfTwo(static_cast<UINT>(totalW));
        const UINT texH = GetNextPowerOfTwo(static_cast<UINT>(totalH));

        LPDIRECT3DTEXTURE9 texture = nullptr;
        HRESULT hr = d3dDevice_->CreateTexture(
            texW, texH, 1,
            D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
            &texture, nullptr);

        if (FAILED(hr) || !texture)
        {
            hr = d3dDevice_->CreateTexture(
                texW, texH, 1,
                0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED,
                &texture, nullptr);
        }

        if (SUCCEEDED(hr) && texture)
        {
            D3DLOCKED_RECT rect;
            HRESULT lockHr = texture->LockRect(0, &rect, nullptr, D3DLOCK_DISCARD);
            if (FAILED(lockHr))
                lockHr = texture->LockRect(0, &rect, nullptr, 0);

            if (SUCCEEDED(lockHr))
            {
                unsigned char* dest = static_cast<unsigned char*>(rect.pBits);
                std::memset(dest, 0, rect.Pitch * texH);

                const unsigned char* src = drillData->stitched.data();
                for (int y = 0; y < totalH; ++y)
                {
                    unsigned char* rowDest = dest + y * rect.Pitch;
                    const unsigned char* rowSrc = src + y * totalW * 4;
                    for (int x = 0; x < totalW; ++x)
                    {
                        rowDest[x * 4 + 0] = rowSrc[x * 4 + 2]; // B
                        rowDest[x * 4 + 1] = rowSrc[x * 4 + 1]; // G
                        rowDest[x * 4 + 2] = rowSrc[x * 4 + 0]; // R
                        rowDest[x * 4 + 3] = rowSrc[x * 4 + 3]; // A
                    }
                }
                texture->UnlockRect(0);
                drillTexture_ = texture;
                drillTexW_ = texW;
                drillTexH_ = texH;
                drillCellW_ = static_cast<float>(drillData->maxW);
                drillCellH_ = static_cast<float>(drillData->maxH);
                drillFrameCount_ = drillData->frameCount;
                if (!drillData->selectedDir.empty())
                    selectedDrillDir_ = drillData->selectedDir;

                Logger::Log("Drill texture uploaded to GPU successfully (" + std::to_string(totalW) + "x" + std::to_string(totalH) + ", frames=" + std::to_string(drillFrameCount_) + ")");
            }
            else
            {
                texture->Release();
            }
        }
    }
}

void LauncherView::LoadHeroTexture(IDirect3DDevice9* device, const std::wstring& exeDir) noexcept
{
    if (device)
        d3dDevice_ = device;

    if (heroTexture_ || heroLoading_.load(std::memory_order_relaxed))
        return;

    if (!exeDir.empty())
        heroExeDir_ = exeDir;

    if (heroLoaderThread_.joinable())
        heroLoaderThread_.join();

    abortTextureLoading_.store(false, std::memory_order_release);
    heroLoading_.store(true, std::memory_order_release);

    std::wstring searchDir = heroExeDir_;
    heroLoaderThread_ = std::thread([this, searchDir]()
    {
        std::vector<std::filesystem::path> candidatePaths;
        if (!searchDir.empty())
        {
            const std::filesystem::path dir(searchDir);
            const std::filesystem::path heroDir = dir / L"LauncherData" / L"assets" / L"hero";
            candidatePaths.push_back(heroDir / L"hero.png");
            candidatePaths.push_back(heroDir / L"hero.jpg");
            candidatePaths.push_back(heroDir / L"hero.jpeg");
            candidatePaths.push_back(heroDir / L"hero_banner.png");
            candidatePaths.push_back(heroDir / L"hero_banner.jpg");
            candidatePaths.push_back(dir / L"hero.png");
            candidatePaths.push_back(dir / L"hero.jpg");
            candidatePaths.push_back(dir / L"hero.jpeg");
            candidatePaths.push_back(dir / L"hero_banner.png");
            candidatePaths.push_back(dir / L"hero_banner.jpg");
        }
        candidatePaths.push_back(L"LauncherData/assets/hero/hero.png");
        candidatePaths.push_back(L"LauncherData/assets/hero/hero.jpg");
        candidatePaths.push_back(L"LauncherData/assets/hero/hero.jpeg");
        candidatePaths.push_back(L"LauncherData/assets/hero/hero_banner.png");
        candidatePaths.push_back(L"LauncherData/assets/hero/hero_banner.jpg");
        candidatePaths.push_back(L"hero.png");
        candidatePaths.push_back(L"hero.jpg");
        candidatePaths.push_back(L"hero.jpeg");
        candidatePaths.push_back(L"hero_banner.png");
        candidatePaths.push_back(L"hero_banner.jpg");

        int width = 0, height = 0, channels = 0;
        unsigned char* data = nullptr;
        std::string loadedPath;

        for (const auto& p : candidatePaths)
        {
            if (abortTextureLoading_.load(std::memory_order_relaxed))
                break;

            if (!std::filesystem::exists(p))
                continue;

            FILE* f = nullptr;
            if (_wfopen_s(&f, p.c_str(), L"rb") == 0 && f)
            {
                data = stbi_load_from_file(f, &width, &height, &channels, 4);
                fclose(f);
                if (data)
                {
                    loadedPath = p.string();
                    break;
                }
            }
        }

        // Default banner embedded in the exe (single-file distribution).
        if (!data && !abortTextureLoading_.load(std::memory_order_relaxed))
        {
            if (HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_HERO_PNG), MAKEINTRESOURCEW(10) /*RT_RCDATA*/))
            {
                HGLOBAL handle = LoadResource(nullptr, res);
                const DWORD size = SizeofResource(nullptr, res);
                const void* bytes = handle ? LockResource(handle) : nullptr;
                if (bytes && size > 0)
                {
                    data = stbi_load_from_memory(static_cast<const stbi_uc*>(bytes), static_cast<int>(size),
                                                 &width, &height, &channels, 4);
                    if (data)
                        loadedPath = "<embedded>";
                }
            }
        }

        if (abortTextureLoading_.load(std::memory_order_relaxed))
        {
            if (data) stbi_image_free(data);
            heroLoading_.store(false, std::memory_order_release);
            return;
        }

        if (data && width > 0 && height > 0)
        {
            auto decoded = std::make_unique<DecodedHeroData>();
            decoded->width = width;
            decoded->height = height;
            decoded->loadedPath = loadedPath;
            const size_t byteCount = static_cast<size_t>(width * height * 4);
            decoded->pixels.assign(data, data + byteCount);
            stbi_image_free(data);

            {
                std::lock_guard<std::mutex> lock(heroMutex_);
                pendingHero_ = std::move(decoded);
            }
        }
        else if (data)
        {
            stbi_image_free(data);
        }

        heroLoading_.store(false, std::memory_order_release);
    });
}

void LauncherView::UnloadHeroTexture() noexcept
{
    if (heroLoaderThread_.joinable())
        heroLoaderThread_.join();
    std::lock_guard<std::mutex> lock(heroMutex_);
    pendingHero_.reset();
    if (heroTexture_)
    {
        heroTexture_->Release();
        heroTexture_ = nullptr;
    }
}

void LauncherView::LoadDrillTexture(IDirect3DDevice9* device, const std::wstring& exeDir) noexcept
{
    if (device)
        d3dDevice_ = device;

    if (drillTexture_ || drillLoading_.load(std::memory_order_relaxed))
        return;

    if (drillLoaderThread_.joinable())
        drillLoaderThread_.join();

    abortTextureLoading_.store(false, std::memory_order_release);
    drillLoading_.store(true, std::memory_order_release);

    std::wstring searchDir = exeDir;
    std::wstring chosenDir = selectedDrillDir_;

    drillLoaderThread_ = std::thread([this, searchDir, chosenDir]()
    {
        std::vector<std::filesystem::path> rootCandidates;
        if (!searchDir.empty())
        {
            const std::filesystem::path dir(searchDir);
            rootCandidates.push_back(dir / L"LauncherData" / L"assets" / L"drill");
            rootCandidates.push_back(dir / L"assets" / L"drill");
        }
        rootCandidates.push_back(L"LauncherData/assets/drill");
        rootCandidates.push_back(L"assets/drill");

        std::filesystem::path drillRoot;
        for (const auto& rc : rootCandidates)
        {
            std::error_code ec;
            if (std::filesystem::exists(rc, ec) && std::filesystem::is_directory(rc, ec))
            {
                drillRoot = rc;
                break;
            }
        }

        if (drillRoot.empty())
        {
            drillLoading_.store(false, std::memory_order_release);
            return;
        }

        std::filesystem::path targetFolder;
        if (!chosenDir.empty())
        {
            std::error_code ec;
            if (std::filesystem::exists(chosenDir, ec) && std::filesystem::is_directory(chosenDir, ec))
            {
                targetFolder = chosenDir;
            }
        }

        if (targetFolder.empty())
        {
            std::vector<std::filesystem::path> subDirs;
            std::error_code ec;
            for (const auto& entry : std::filesystem::directory_iterator(drillRoot, ec))
            {
                if (entry.is_directory(ec))
                {
                    subDirs.push_back(entry.path());
                }
            }

            if (!subDirs.empty())
            {
                std::random_device rd;
                std::mt19937 gen(rd());
                std::uniform_int_distribution<size_t> dist(0, subDirs.size() - 1);
                targetFolder = subDirs[dist(gen)];
            }
            else
            {
                targetFolder = drillRoot;
            }
        }

        struct RawFrame
        {
            int w = 0;
            int h = 0;
            unsigned char* data = nullptr;
        };
        std::vector<RawFrame> loadedFrames;

        const std::filesystem::path sheetPath = targetFolder / L"drill_sheet.png";
        std::error_code ec;
        if (std::filesystem::exists(sheetPath, ec) && !std::filesystem::is_directory(sheetPath, ec))
        {
            FILE* f = nullptr;
            if (_wfopen_s(&f, sheetPath.c_str(), L"rb") == 0 && f)
            {
                int w = 0, h = 0, c = 0;
                unsigned char* px = stbi_load_from_file(f, &w, &h, &c, 4);
                fclose(f);
                if (px)
                {
                    loadedFrames.push_back({ w, h, px });
                }
            }
        }

        if (loadedFrames.empty())
        {
            std::vector<std::filesystem::path> frameFiles;
            for (const auto& entry : std::filesystem::directory_iterator(targetFolder, ec))
            {
                if (!entry.is_regular_file(ec))
                    continue;
                const std::string ext = entry.path().extension().string();
                if (_stricmp(ext.c_str(), ".png") == 0 || _stricmp(ext.c_str(), ".bmp") == 0)
                {
                    if (entry.path().filename().string() != "drill_sheet.png")
                    {
                        frameFiles.push_back(entry.path());
                    }
                }
            }

            auto extractNumber = [](const std::filesystem::path& p) -> int
            {
                const std::string stem = p.stem().string();
                std::string num;
                for (char ch : stem)
                {
                    if (std::isdigit(static_cast<unsigned char>(ch)))
                        num += ch;
                }
                return num.empty() ? 0 : std::atoi(num.c_str());
            };

            std::sort(frameFiles.begin(), frameFiles.end(), [&](const auto& a, const auto& b)
            {
                int numA = extractNumber(a);
                int numB = extractNumber(b);
                if (numA != numB) return numA < numB;
                return a.filename().string() < b.filename().string();
            });

            for (const auto& fp : frameFiles)
            {
                FILE* f = nullptr;
                if (_wfopen_s(&f, fp.c_str(), L"rb") == 0 && f)
                {
                    int w = 0, h = 0, c = 0;
                    unsigned char* px = stbi_load_from_file(f, &w, &h, &c, 4);
                    fclose(f);
                    if (px)
                    {
                        loadedFrames.push_back({ w, h, px });
                    }
                }
            }
        }

        if (loadedFrames.empty())
        {
            drillLoading_.store(false, std::memory_order_release);
            return;
        }

        int maxW = 0, maxH = 0;
        for (const auto& fr : loadedFrames)
        {
            maxW = std::max(maxW, fr.w);
            maxH = std::max(maxH, fr.h);
        }

        if (maxW <= 0 || maxH <= 0)
        {
            for (auto& fr : loadedFrames)
                stbi_image_free(fr.data);
            drillLoading_.store(false, std::memory_order_release);
            return;
        }

        const int frameCount = static_cast<int>(loadedFrames.size());
        const int totalW = maxW * frameCount;
        const int totalH = maxH;

        auto decoded = std::make_unique<DecodedDrillData>();
        decoded->totalW = totalW;
        decoded->totalH = totalH;
        decoded->maxW = maxW;
        decoded->maxH = maxH;
        decoded->frameCount = frameCount;
        decoded->selectedDir = targetFolder.wstring();
        decoded->stitched.resize(static_cast<size_t>(totalW * totalH * 4), 0);

        for (int i = 0; i < frameCount; ++i)
        {
            const auto& fr = loadedFrames[i];
            const int offX = i * maxW + (maxW - fr.w) / 2;
            const int offY = maxH - fr.h;

            for (int y = 0; y < fr.h; ++y)
            {
                unsigned char* dst = decoded->stitched.data() + ((offY + y) * totalW + offX) * 4;
                const unsigned char* src = fr.data + (y * fr.w) * 4;
                std::memcpy(dst, src, static_cast<size_t>(fr.w * 4));
            }
            stbi_image_free(fr.data);
        }

        {
            std::lock_guard<std::mutex> lock(drillMutex_);
            pendingDrill_ = std::move(decoded);
        }

        drillLoading_.store(false, std::memory_order_release);
    });
}

void LauncherView::UnloadDrillTexture() noexcept
{
    if (drillLoaderThread_.joinable())
        drillLoaderThread_.join();
    std::lock_guard<std::mutex> lock(drillMutex_);
    pendingDrill_.reset();
    if (drillTexture_)
    {
        drillTexture_->Release();
        drillTexture_ = nullptr;
        drillTexW_ = 0;
        drillTexH_ = 0;
    }
}

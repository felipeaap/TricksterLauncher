#pragma once

#include "imgui.h"

/// Design tokens for the "Ceu Claro" launcher theme (light, blue accent).
/// Every colour/metric used by LauncherView lives here so the look can be tuned in one place.
namespace theme
{
    // Surfaces
    constexpr ImU32 Bg              = IM_COL32(238, 244, 251, 255); // #EEF4FB window background
    constexpr ImU32 Surface         = IM_COL32(255, 255, 255, 255); // cards, top bar
    constexpr ImU32 SurfaceAlt      = IM_COL32(243, 248, 255, 255); // #F3F8FF selected card
    constexpr ImU32 SurfaceHover    = IM_COL32(248, 251, 255, 255);
    constexpr ImU32 Chrome          = IM_COL32(241, 245, 250, 255); // #F1F5FA window buttons
    constexpr ImU32 BannerFill      = IM_COL32(207, 224, 245, 255); // #CFE0F5 banner placeholder
    constexpr ImU32 Shadow          = IM_COL32(30, 70, 120, 18);
    constexpr ImU32 Scrim           = IM_COL32(15, 27, 51, 92);     // dims the launcher behind a modal

    // Lines
    constexpr ImU32 Border          = IM_COL32(220, 230, 242, 255); // #DCE6F2
    constexpr ImU32 BorderStrong    = IM_COL32(197, 213, 234, 255); // #C5D5EA

    // Accent
    constexpr ImU32 Primary         = IM_COL32(29, 95, 209, 255);   // #1D5FD1
    constexpr ImU32 PrimaryHover    = IM_COL32(24, 82, 186, 255);
    constexpr ImU32 PrimaryPressed  = IM_COL32(18, 63, 143, 255);   // #123F8F
    constexpr ImU32 PrimaryDisabled = IM_COL32(164, 189, 230, 255);
    constexpr ImU32 PrimarySoft     = IM_COL32(228, 238, 251, 255); // #E4EEFB
    constexpr ImU32 OnPrimary       = IM_COL32(255, 255, 255, 255);

    // Text
    constexpr ImU32 Text            = IM_COL32(15, 27, 51, 255);    // #0F1B33
    constexpr ImU32 TextMuted       = IM_COL32(74, 90, 117, 255);   // #4A5A75
    constexpr ImU32 TextFaint       = IM_COL32(134, 148, 172, 255);

    // Status
    constexpr ImU32 Success         = IM_COL32(30, 158, 87, 255);   // #1E9E57
    constexpr ImU32 SuccessText     = IM_COL32(23, 112, 63, 255);   // #17703F
    constexpr ImU32 SuccessSoft     = IM_COL32(225, 244, 233, 255);
    constexpr ImU32 Warning         = IM_COL32(222, 146, 24, 255);
    constexpr ImU32 Danger          = IM_COL32(214, 54, 54, 255);

    // Metrics
    constexpr float WindowRounding  = 16.0f;
    constexpr float TopBarH         = 52.0f;
    constexpr float Pad             = 20.0f;
    constexpr float PanelW          = 290.0f;
    constexpr float ProgressCardH   = 112.0f;
    constexpr float RadiusLg        = 18.0f;
    constexpr float RadiusMd        = 14.0f;
    constexpr float RadiusSm        = 8.0f;

    // Banner area (window 960x600): used to crop the hero artwork.
    constexpr float BannerW         = 960.0f - Pad - PanelW - Pad - Pad;               // 610
    constexpr float BannerH         = 600.0f - TopBarH - Pad - Pad - ProgressCardH - 16.0f; // 380
}

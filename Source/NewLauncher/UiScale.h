#pragma once
// Display scale of the launcher window (Windows "Scale and layout": 100% = 1.0).
// The UI is laid out in fixed 960x600 logical units; the window, back buffer and
// font rasterisation use physical pixels = logical * Scale(), so text stays crisp
// and the window keeps its intended size on 125%-200% displays.

#include <windows.h>
#include <algorithm>
#include <cmath>

namespace ui
{
    inline float& ScaleRef() noexcept { static float s = 1.0f; return s; }
    inline float Scale() noexcept { return ScaleRef(); }
    inline int Px(int logical) noexcept { return static_cast<int>(std::lround(logical * Scale())); }

    /// Picks the scale from the system DPI, rounded to 25% steps, shrunk if the
    /// scaled window would not fit the monitor work area.
    inline float ComputeScale(int logicalWidth, int logicalHeight) noexcept
    {
        UINT dpi = 96;
        if (HMODULE user32 = GetModuleHandleW(L"user32.dll"))
        {
            using GetDpiForSystemFn = UINT(WINAPI*)();
            if (auto fn = reinterpret_cast<GetDpiForSystemFn>(GetProcAddress(user32, "GetDpiForSystem")))
                dpi = fn();
        }
        float s = std::round((static_cast<float>(dpi) / 96.0f) * 4.0f) / 4.0f;
        s = (std::clamp)(s, 1.0f, 3.0f);

        RECT work{};
        if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0))
        {
            const float workW = static_cast<float>(work.right - work.left);
            const float workH = static_cast<float>(work.bottom - work.top);
            while (s > 1.0f && (logicalWidth * s > workW * 0.95f || logicalHeight * s > workH * 0.95f))
                s -= 0.25f;
        }
        return s;
    }
}

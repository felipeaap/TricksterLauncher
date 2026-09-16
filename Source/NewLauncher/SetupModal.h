#pragma once

#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>
#include <unordered_map>
#include "imgui.h"
#include "GameSettings.h"

class SetupModal
{
public:
    SetupModal() = default;
    ~SetupModal() = default;

    void Open() noexcept;
    void Close() noexcept;
    bool IsOpen() const noexcept { return isOpen_; }

    void SaveAndClose() noexcept;
    void ResetToDefaults() noexcept;
    void SetSuggestedResolution() noexcept;

    // Renders the modal window without any background darkening or stray lines on the launcher.
    void Render(ImFont* fontRegular, ImFont* fontBold, ImFont* fontSmall, const ImVec2& parentSize) noexcept;

    const GameConfig& GetPendingConfig() const noexcept { return pendingConfig_; }

private:
    bool SetupButton(
        const char* id,
        const char* label,
        const ImVec2& size,
        ImU32 accentColor,
        bool isPrimaryCTA = false,
        bool isCheckIcon = false,
        bool isExitIcon = false) noexcept;

    bool YellowPillButton(
        const char* id,
        const char* label,
        const ImVec2& size) noexcept;

    bool isOpen_ = false;
    int activeTab_ = 0; // 0: Video & Display, 1: Audio, 2: Graphics & Capture
    GameConfig pendingConfig_;
    std::unordered_map<std::string, float> buttonHover_;
};

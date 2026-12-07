#pragma once

#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>
#include <unordered_map>
#include "imgui.h"
#include "GameSettings.h"

/// "Options" dialog: edits the game's registry settings (HKCU\SOFTWARE\Ntreev\Trickster_NT\Setup)
/// and the launcher language. Drawn with the same theme:: tokens as LauncherView.
class SetupModal
{
public:
    /// Fonts shared with LauncherView so the dialog matches the main window.
    struct Fonts
    {
        ImFont* body = nullptr;     ///< Regular: inputs, toggle labels.
        ImFont* label = nullptr;    ///< Bold 14px: buttons, section labels.
        ImFont* caption = nullptr;  ///< Regular 12.5px: hints.
        ImFont* title = nullptr;    ///< Bold 21px: dialog title.
    };

    SetupModal() = default;
    ~SetupModal() = default;

    void Open() noexcept;
    void Close() noexcept;
    bool IsOpen() const noexcept { return isOpen_; }

    void SaveAndClose() noexcept;
    void ResetToDefaults() noexcept;
    void SetSuggestedResolution() noexcept;

    /// Renders the dialog over a dimmed launcher. The overlay window covers parentSize, so the
    /// launcher behind it gets no hover or clicks while the dialog is open.
    void Render(const Fonts& fonts, const ImVec2& parentSize) noexcept;

    const GameConfig& GetPendingConfig() const noexcept { return pendingConfig_; }

private:
    enum class ButtonKind { Primary, Secondary, Ghost, Chrome };

    bool Button(const char* id, const char* label, const ImVec2& pos, const ImVec2& size,
                ButtonKind kind, ImFont* font) noexcept;
    bool CloseButton(const ImVec2& pos, float size) noexcept;
    void Tabs(const ImVec2& pos, float width, ImFont* font) noexcept;
    /// One row of a settings list: label + optional hint on the left, switch on the right.
    bool ToggleRow(const char* id, const char* label, const char* hint, bool* value,
                   const ImVec2& pos, float width, float height, const Fonts& fonts) noexcept;
    float Animate(const std::string& key, bool on, float speed = 14.0f) noexcept;

    void RenderVideoTab(const ImVec2& origin, float width, const Fonts& fonts) noexcept;
    void RenderAudioTab(const ImVec2& origin, float width, const Fonts& fonts) noexcept;
    void RenderGraphicsTab(const ImVec2& origin, float width, const Fonts& fonts) noexcept;
    void RenderLanguageTab(const ImVec2& origin, float width, const Fonts& fonts) noexcept;

    bool isOpen_ = false;
    int activeTab_ = 0; // 0: Video & Display, 1: Audio, 2: Graphics & Capture, 3: Language
    GameConfig pendingConfig_;
    std::unordered_map<std::string, float> anim_;
};

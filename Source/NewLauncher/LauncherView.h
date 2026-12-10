#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include <thread>
#include "GameSettings.h"
#include "SetupModal.h"
#include "LauncherState.h"
#include "imgui.h"
#include "Theme.h"

enum class ButtonIcon
{
    None,
    Play,
    Check,
    Settings,
    Exit
};

enum class FlatButtonKind
{
    Primary,    ///< Filled accent (main call to action)
    Secondary,  ///< White with border
    Ghost,      ///< Text only, soft fill on hover
    Chrome      ///< Window chrome (minimize)
};

struct LauncherViewEvents
{
    std::function<void()> onPlayClicked;
    std::function<void()> onCheckClicked;
    std::function<void()> onOptionClicked;
    std::function<void()> onExitClicked;
    std::function<void()> onMinimizeClicked;
    std::function<void(const std::string& url)> onLinkClicked;
    std::function<void(const std::string& account, const std::string& password, bool saveAccount, bool savePassword, bool multiClient)> onConnectClicked;
    std::function<void(const std::string& account)> onQuickLogin;     ///< Login with the saved (DPAPI) password.
    std::function<void(const std::string& account)> onForgetPassword;
    std::function<void(const std::string& account)> onAccountRemoved;
    std::function<void(bool multiClient)> onMultiClientToggled;
    std::function<void()> onPauseClicked;
    std::function<void()> onResumeClicked;
    std::function<void()> onCancelClicked;
    std::function<void()> onRetryClicked;   ///< Retry a failed update check right away.
};

class LauncherView
{
public:
    LauncherView() = default;
    ~LauncherView();

    static constexpr int kWidth = 960;
    static constexpr int kHeight = 600;

    void Initialize() noexcept;
    void Render(
        const LauncherViewState& state,
        const LauncherViewEvents& events) noexcept;

    bool ShouldClose() const noexcept { return shouldClose_; }
    void RequestClose() noexcept { shouldClose_ = true; }

    void SetSavedAccount(const std::string& account, bool remember = true) noexcept;
    void SetSavedAccounts(const std::string& activeAccount, const std::vector<std::string>& accounts, bool remember = true, bool multiClient = false) noexcept;
    void RemoveSavedAccountLocally(const std::string& account) noexcept;
    void SetAuthError(const std::string& error) noexcept { authErrorText_ = error; }
    void OpenSettings() noexcept { setupModal_.Open(); }
    void CloseSettings() noexcept { setupModal_.Close(); }
    bool IsSettingsOpen() const noexcept { return setupModal_.IsOpen(); }

    void LoadHeroTexture(struct IDirect3DDevice9* device, const std::wstring& exeDir = L"") noexcept;
    void UnloadHeroTexture() noexcept;
    void LoadDrillTexture(struct IDirect3DDevice9* device, const std::wstring& exeDir = L"") noexcept;
    void UnloadDrillTexture() noexcept;

private:
    bool ModernButton(
        const char* id,
        const char* label,
        const ImVec2& size,
        bool isLocked,
        ButtonIcon icon = ButtonIcon::None,
        ImU32 accentColor = IM_COL32(0, 162, 237, 255),
        bool pulseGlow = false) noexcept;

    static void RenderButtonIcon(
        ButtonIcon icon,
        const ImVec2& center,
        float size,
        ImU32 color,
        ImDrawList* dl) noexcept;

    static void RenderLink(
        const char* label,
        const char* url,
        const std::function<void(const std::string&)>& onClick) noexcept;

    void RenderBeveledProgressBar(
        float fraction,
        const ImVec2& size,
        ImU32 colTop,
        ImU32 colBottom,
        ImU32 colHighlight,
        ImU32 colShadow,
        ImU32 colBorder,
        float rounding = 4.0f,
        bool showPercentage = false) noexcept;

    void RenderTricksterProgressBar(
        float fraction,
        const ImVec2& size,
        bool showGears = true,
        bool showDrill = true,
        bool showRulerNumbers = true,
        ImFont* fontSmall = nullptr) noexcept;

    bool FlatButton(
        const char* id,
        const char* label,
        const ImVec2& pos,
        const ImVec2& size,
        FlatButtonKind kind,
        bool disabled,
        ImFont* font) noexcept;

    void SyncAccounts(const LauncherViewState& state) noexcept;
    void BeginLoginForm(const std::string& account) noexcept;
    void StartPlay(const std::string& account, const LauncherViewState& state, const LauncherViewEvents& events) noexcept;
    void SubmitLogin(const LauncherViewEvents& events) noexcept;

    void RenderTopBar(const LauncherViewState& state, const LauncherViewEvents& events, bool modalActive) noexcept;
    void RenderBanner(const ImVec2& p0, const ImVec2& p1) noexcept;
    void RenderProgressCard(const ImVec2& p0, const ImVec2& p1, const LauncherViewState& state,
                            const LauncherViewEvents& events, bool modalActive) noexcept;
    void RenderAccountsPanel(const ImVec2& p0, const ImVec2& p1, const LauncherViewState& state,
                             const LauncherViewEvents& events, bool modalActive) noexcept;
    void RenderAccountList(const ImVec2& p0, const ImVec2& size, const LauncherViewState& state,
                           const LauncherViewEvents& events, bool modalActive) noexcept;
    bool RenderLoginFields(const ImVec2& p0, float width, const LauncherViewState& state,
                           const LauncherViewEvents& events) noexcept;

    bool shouldClose_ = false;
    bool showLoginForm_ = false;
    float loginFormAnim_ = 0.0f;
    char accountBuffer_[64] = { 0 };
    char passwordBuffer_[64] = { 0 };
    bool rememberAccount_ = true;
    bool savePassword_ = true;
    bool multiClient_ = true;
    std::vector<std::string> savedAccounts_;
    std::vector<SavedAccountInfo> accountInfos_;
    int accountsRevisionSeen_ = -1;
    bool HasSavedPassword(const std::string& account) const noexcept;
    std::string authErrorText_;
    std::string selectedAccount_;
    bool focusAccountNext_ = false;
    bool focusPasswordNext_ = false;
    bool wasAuthenticating_ = false;

    SetupModal setupModal_;

    ImFont* fontSmall_ = nullptr;
    ImFont* fontRegular_ = nullptr;
    ImFont* fontBold_ = nullptr;
    ImFont* fontLarge_ = nullptr;
    ImFont* fontDisplay_ = nullptr;  ///< Bold 21px: logo, panel titles, Play button.
    ImFont* fontLabel_ = nullptr;    ///< Bold 14px: buttons, names.
    ImFont* fontCaption_ = nullptr;  ///< Regular 12.5px: secondary text.
    float animFileProgress_ = 0.0f;
    float animTotalProgress_ = 0.0f;
    float gameStartUnlockSweep_ = 0.0f;
    bool wasGameEnabled_ = false;
    std::unordered_map<std::string, float> buttonHover_;
    struct IDirect3DTexture9* heroTexture_ = nullptr;
    ImVec2 heroTexUvMin_{ 0.0f, 0.0f };
    ImVec2 heroTexUvMax_{ 1.0f, 1.0f };
    struct IDirect3DTexture9* drillTexture_ = nullptr;
    unsigned int drillTexW_ = 0;
    unsigned int drillTexH_ = 0;
    float drillCellW_ = 49.0f;
    float drillCellH_ = 86.0f;
    int drillFrameCount_ = 6;
    std::wstring selectedDrillDir_;
    std::wstring heroExeDir_;

    struct IDirect3DDevice9* d3dDevice_ = nullptr;

    struct DecodedHeroData {
        std::vector<unsigned char> pixels;
        int width = 0;
        int height = 0;
        std::string loadedPath;
    };
    std::mutex heroMutex_;
    std::unique_ptr<DecodedHeroData> pendingHero_;
    std::atomic<bool> heroLoading_{ false };

    struct DecodedDrillData {
        std::vector<unsigned char> stitched;
        int totalW = 0;
        int totalH = 0;
        int maxW = 0;
        int maxH = 0;
        int frameCount = 0;
        std::wstring selectedDir;
    };
    std::mutex drillMutex_;
    std::unique_ptr<DecodedDrillData> pendingDrill_;
    std::atomic<bool> drillLoading_{ false };

    std::thread heroLoaderThread_;
    std::thread drillLoaderThread_;
    std::atomic<bool> abortTextureLoading_{ false };

    void ProcessPendingTextureUploads() noexcept;
};

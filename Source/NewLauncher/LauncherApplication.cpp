#include "LauncherApplication.h"

#include <chrono>
#include <filesystem>
#include <shellapi.h>
#include <shlwapi.h>
#include <thread>

#include "Config.h"
#include "Language.h"
#include "LauncherPresenter.h"
#include "LauncherState.h"
#include "LauncherUpdater.h"
#include "LauncherView.h"
#include "LauncherWindow.h"
#include "Logger.h"
#include "RendererD3D9.h"
#include "imgui.h"
#include "imgui_impl_dx9.h"
#include "imgui_impl_win32.h"
#include "imgui_internal.h"
#include "UiScale.h"

namespace
{
std::wstring Utf8ToWide(const std::string& text)
{
    if (text.empty())
        return {};
    const int len = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(len > 0 ? len : 0), L'\0');
    if (len > 0)
        MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), len);
    return out;
}
}
 
namespace
{
// The UI works in logical 960x600 units. Win32 reports the window size and mouse in
// physical pixels: convert them to logical before ImGui::NewFrame...
void ScaleInputToLogical() noexcept
{
    const float s = ui::Scale();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(io.DisplaySize.x / s, io.DisplaySize.y / s);
    if (s == 1.0f)
        return;
    // With input trickling on (needed so a fast click's down+up spread over two frames
    // and are not lost), events can stay queued across frames: scale each one only once.
    static unsigned int lastScaledEventId = 0;
    for (ImGuiInputEvent& e : GImGui->InputEventsQueue)
    {
        if (e.EventId <= lastScaledEventId)
            continue;
        lastScaledEventId = e.EventId;
        if (e.Type == ImGuiInputEventType_MousePos && e.MousePos.PosX != -FLT_MAX)
        {
            e.MousePos.PosX /= s;
            e.MousePos.PosY /= s;
        }
    }
}

// ...and scale the finished geometry back to physical pixels for the back buffer.
void ScaleDrawDataToPhysical(ImDrawData* drawData) noexcept
{
    const float s = ui::Scale();
    if (!drawData || s == 1.0f)
        return;
    for (ImDrawList* list : drawData->CmdLists)
        for (ImDrawVert& v : list->VtxBuffer)
        {
            v.pos.x *= s;
            v.pos.y *= s;
        }
    drawData->ScaleClipRects(ImVec2(s, s));
    drawData->DisplayPos = ImVec2(drawData->DisplayPos.x * s, drawData->DisplayPos.y * s);
    drawData->DisplaySize = ImVec2(drawData->DisplaySize.x * s, drawData->DisplaySize.y * s);
}
}

bool LauncherApplication::IsFolderWritable(const wchar_t* folderPath)
{
    if (!folderPath || !*folderPath)
        return true;

    const std::wstring testFile = std::wstring(folderPath) + L"\\perm_test.tmp";
    HANDLE file = CreateFileW(
        testFile.c_str(),
        GENERIC_WRITE, 0, nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE,
        nullptr);

    if (file == INVALID_HANDLE_VALUE)
        return GetLastError() != ERROR_ACCESS_DENIED;

    CloseHandle(file);
    return true;
}

int LauncherApplication::Run(HINSTANCE instance, int commandShow) const
{
    (void)commandShow;

    // ── Resolve exe path & directory ────────────────────────────────────────
    wchar_t exePath[MAX_PATH]{};
    if (!GetModuleFileNameW(instance, exePath, MAX_PATH))
        return EXIT_FAILURE;

    wchar_t folderPath[MAX_PATH]{};
    wcscpy_s(folderPath, exePath);
    PathRemoveFileSpecW(folderPath);
    SetCurrentDirectoryW(folderPath);

    // ── Logger ──────────────────────────────────────────────────────────────
    {
        const std::filesystem::path logPath =
            std::filesystem::path(folderPath) / L"LauncherData" / L"logs" / L"launcher_error.log";
        Logger::Init(logPath.string());
    }
    Logger::Log("LauncherApplication::Run started");

    // ── Finish a self-update: wait for the replaced process, delete <exe>.old ─
    {
        unsigned long previousPid = 0;
        int argc = 0;
        if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc))
        {
            for (int i = 1; i + 1 < argc; ++i)
                if (wcscmp(argv[i], L"--updated-from") == 0)
                    previousPid = wcstoul(argv[i + 1], nullptr, 10);
            LocalFree(argv);
        }
        LauncherUpdater::CleanupAfterSelfUpdate(exePath, previousPid);
        if (previousPid != 0)
            Logger::Log("Self-update finished (replaced pid " + std::to_string(previousPid) + ")");
    }

    // ── Config.json ─────────────────────────────────────────────────────────
    config::Load(folderPath);
    Logger::Log("Config loaded (cdn=" + config::LauncherCDN + ", lang=" + config::Language + ")");

    // ── Language (i18n) ──────────────────────────────────────────────────────
    lang::Load(folderPath, config::Language);

    // ── Write-permission check ──────────────────────────────────────────────
    // The launcher never self-elevates (silent "runas" relaunches are a strong
    // antivirus heuristic). If the folder is read-only (e.g. Program Files) we
    // tell the user to move the game to a user-writable folder instead.
    if (!IsFolderWritable(folderPath))
    {
        Logger::LogError("Launcher folder is not writable; updates will fail.");
        const std::wstring msg = Utf8ToWide(lang::GetString("launcher_folder_not_writable"));
        MessageBoxW(nullptr, msg.c_str(), config::WindowTitle.c_str(), MB_ICONWARNING | MB_OK);
    }

    // ── COM init ─────────────────────────────────────────────────────────────
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hr))
    {
        Logger::LogError("CoInitializeEx failed hr=" + std::to_string(hr));
        Logger::Shutdown();
        return EXIT_FAILURE;
    }

    // ── Application objects ──────────────────────────────────────────────────
    LauncherWindow   launcherWindow;
    RendererD3D9     renderer;
    LauncherView     launcherView;
    LauncherPresenter presenter;

    // ── Window resize callback ────────────────────────────────────────
    launcherWindow.SetResizeCallback([&renderer](UINT width, UINT height)
    {
        if (renderer.Device())
        {
            renderer.SetBackBufferSize(width, height);
            renderer.Reset();
        }
    });

    // ── Display scale (125%/150%/... monitors) ───────────────────────────────
    ui::ScaleRef() = config::UiScaleOverride >= 1.0f && config::UiScaleOverride <= 3.0f
        ? config::UiScaleOverride
        : ui::ComputeScale(LauncherWindow::kDefaultWidth, LauncherWindow::kDefaultHeight);
    Logger::Log("UI scale " + std::to_string(ui::Scale()));

    // ── Create window ────────────────────────────────────────────────────────
    if (!launcherWindow.Create(config::WindowTitle.c_str()))
    {
        Logger::LogError("LauncherWindow::Create failed");
        CoUninitialize();
        Logger::Shutdown();
        return EXIT_FAILURE;
    }
    Logger::Log("LauncherWindow created");

    // ── Create D3D9 device ───────────────────────────────────────────────────
    if (!renderer.Create(launcherWindow.Handle()))
    {
        Logger::LogError("RendererD3D9::Create failed");
        launcherWindow.Destroy();
        CoUninitialize();
        Logger::Shutdown();
        return EXIT_FAILURE;
    }
    Logger::Log("D3D9 device created");

    // ── ImGui ────────────────────────────────────────────────────────────────
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    launcherView.Initialize();
    launcherView.SetSavedAccounts(config::SavedAccount, config::SavedAccounts, config::RememberAccount, config::MultiClient);

    ImGui_ImplWin32_Init(launcherWindow.Handle());
    ImGui_ImplDX9_Init(renderer.Device());
    Logger::Log("ImGui initialised");

    // ── Textures (Hero Banner & Drill Mascot) ────────────────────────────────
    launcherView.LoadHeroTexture(renderer.Device(), folderPath);
    launcherView.LoadDrillTexture(renderer.Device(), folderPath);

    renderer.SetDeviceResetCallbacks(
        [&launcherView]()
        {
            launcherView.UnloadHeroTexture();
            launcherView.UnloadDrillTexture();
        },
        [&launcherView, &renderer, folderPath]()
        {
            launcherView.LoadHeroTexture(renderer.Device(), folderPath);
            launcherView.LoadDrillTexture(renderer.Device(), folderPath);
        });

    // ── Presenter ────────────────────────────────────────────────────────────
    presenter.Initialize();
    Logger::Log("Presenter initialised");

    LauncherViewEvents viewEvents = presenter.CreateViewEvents();
    viewEvents.onMinimizeClicked = [&launcherWindow]()
    {
        launcherWindow.Minimize();
    };

    // ── Main render loop ─────────────────────────────────────────────────────
    Logger::Log("Entering render loop");
    while (launcherWindow.PumpMessages() &&
           !presenter.ShouldClose()       &&
           !launcherView.ShouldClose())
    {
        presenter.Update();

        if (IsIconic(launcherWindow.Handle()))
        {
            // Window is minimized - pause GPU rendering and sleep 50ms to eliminate CPU load
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            continue;
        }

        ImGui_ImplDX9_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ScaleInputToLogical();
        ImGui::NewFrame();

        const LauncherViewState state = LauncherState::GetSnapshot();
        launcherView.Render(state, viewEvents);

        ImGui::EndFrame();
        ImGui::Render();

        if (renderer.BeginFrame())
        {
            ScaleDrawDataToPhysical(ImGui::GetDrawData());
            ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
            renderer.EndFrame();
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    Logger::Log("Render loop exited");

    // ── Teardown ─────────────────────────────────────────────────────────────
    launcherView.UnloadHeroTexture();
    launcherView.UnloadDrillTexture();
    presenter.Shutdown();

    ImGui_ImplDX9_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();

    renderer.Destroy();
    launcherWindow.Destroy();
    CoUninitialize();

    Logger::Log("LauncherApplication::Run finished");
    Logger::Shutdown();
    return EXIT_SUCCESS;
}

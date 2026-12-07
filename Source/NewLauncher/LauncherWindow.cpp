#include "LauncherWindow.h"

#include "imgui_impl_win32.h"
#include "UiScale.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

LauncherWindow::~LauncherWindow()
{
    Destroy();
}

bool LauncherWindow::Create(const wchar_t* title) noexcept
{
    if (!title || window_)
        return false;

    instance_ = GetModuleHandleW(nullptr);

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_CLASSDC;
    windowClass.lpfnWndProc = &LauncherWindow::WindowProcess;
    windowClass.hInstance = instance_;
    windowClass.lpszClassName = kWindowClassName;

    if (!RegisterClassExW(&windowClass))
    {
        if (GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return false;
    }
    else
    {
        classRegistered_ = true;
    }

    // Physical size = logical 960x600 * display scale, centred on the work area.
    const int width = ui::Px(kDefaultWidth);
    const int height = ui::Px(kDefaultHeight);
    RECT work{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int x = work.left + (std::max)(0, static_cast<int>((work.right - work.left - width) / 2));
    const int y = work.top + (std::max)(0, static_cast<int>((work.bottom - work.top - height) / 2));

    window_ = CreateWindowExW(
        0,
        kWindowClassName,
        title,
        WS_POPUP,
        x,
        y,
        width,
        height,
        nullptr,
        nullptr,
        instance_,
        this);

    if (!window_)
    {
        if (classRegistered_)
        {
            UnregisterClassW(kWindowClassName, instance_);
            classRegistered_ = false;
        }
        return false;
    }

    // Apply smooth rounded window corners
    HRGN windowRgn = CreateRoundRectRgn(0, 0, width + 1, height + 1, ui::Px(16), ui::Px(16));
    if (windowRgn)
    {
        SetWindowRgn(window_, windowRgn, TRUE);
    }

    running_ = true;
    ShowWindow(window_, SW_SHOWDEFAULT);
    UpdateWindow(window_);

    return true;
}

void LauncherWindow::Destroy() noexcept
{
    if (window_)
    {
        DestroyWindow(window_);
        window_ = nullptr;
    }

    if (classRegistered_ && instance_)
    {
        UnregisterClassW(kWindowClassName, instance_);
        classRegistered_ = false;
    }

    instance_ = nullptr;
    running_ = false;
}

void LauncherWindow::Minimize() noexcept
{
    if (window_)
        ShowWindow(window_, SW_MINIMIZE);
}

bool LauncherWindow::PumpMessages() noexcept
{
    MSG message{};
    while (PeekMessage(&message, nullptr, 0, 0, PM_REMOVE))
    {
        if (message.message == WM_QUIT)
        {
            running_ = false;
            return false;
        }

        TranslateMessage(&message);
        DispatchMessage(&message);
    }

    return running_;
}

LRESULT CALLBACK LauncherWindow::WindowProcess(
    HWND window,
    UINT message,
    WPARAM wideParameter,
    LPARAM longParameter)
{
    auto* self = reinterpret_cast<LauncherWindow*>(
        GetWindowLongPtrW(window, GWLP_USERDATA));

    if (message == WM_NCCREATE)
    {
        const auto* createStruct = reinterpret_cast<CREATESTRUCTW*>(longParameter);
        self = static_cast<LauncherWindow*>(createStruct->lpCreateParams);
        if (self)
            self->window_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }

    if (ImGui_ImplWin32_WndProcHandler(window, message, wideParameter, longParameter))
        return TRUE;

    if (self)
        return self->HandleMessage(window, message, wideParameter, longParameter);

    return DefWindowProcW(window, message, wideParameter, longParameter);
}

LRESULT LauncherWindow::HandleMessage(HWND window, UINT message, WPARAM wideParameter, LPARAM longParameter) noexcept
{
    switch (message)
    {
    case WM_SIZE:
        if (wideParameter != SIZE_MINIMIZED && resizeCallback_)
            resizeCallback_(LOWORD(longParameter), HIWORD(longParameter));
        return 0;

    case WM_MOVE:
        if (moveCallback_)
            moveCallback_();
        break;

    case WM_SYSCOMMAND:
        if ((wideParameter & 0xfff0) == SC_KEYMENU)
            return 0;
        break;

    case WM_DESTROY:
        running_ = false;
        PostQuitMessage(0);
        return 0;

    case WM_LBUTTONDOWN:
        dragOrigin_ = MAKEPOINTS(longParameter);
        return 0;

    case WM_MOUSEMOVE:
        if (wideParameter == MK_LBUTTON)
        {
            const POINTS points = MAKEPOINTS(longParameter);
            RECT rect{};
            GetWindowRect(window, &rect);
            rect.left += points.x - dragOrigin_.x;
            rect.top += points.y - dragOrigin_.y;

            if (dragOrigin_.x >= 0 && dragOrigin_.x <= ui::Px(kDefaultWidth - 300) &&
                dragOrigin_.y >= 0 && dragOrigin_.y <= ui::Px(52))
            {
                SetWindowPos(
                    window,
                    HWND_TOPMOST,
                    rect.left,
                    rect.top,
                    0,
                    0,
                    SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOZORDER);
            }
        }
        return 0;
    }

    return DefWindowProcW(window, message, wideParameter, longParameter);
}

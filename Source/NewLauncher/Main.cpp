#define MI_MALLOC_OVERRIDE
#include <mimalloc-new-delete.h>
#define NOMINMAX
#include <windows.h>

#include "LauncherApplication.h"

int __stdcall wWinMain(HINSTANCE instance, HINSTANCE previousInstance, PWSTR arguments, int commandShow)
{
    (void)previousInstance;
    (void)arguments;

    // Enable modern per-monitor DPI scaling if supported by the OS
    typedef BOOL(WINAPI* SetProcessDpiAwarenessContextProc)(DPI_AWARENESS_CONTEXT);
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32)
    {
        auto setDpiContext = reinterpret_cast<SetProcessDpiAwarenessContextProc>(
            GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        if (setDpiContext)
        {
            setDpiContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        }
    }

    LauncherApplication application;
    return application.Run(instance, commandShow);
}

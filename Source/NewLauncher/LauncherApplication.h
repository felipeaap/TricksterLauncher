#pragma once

#include <windows.h>

class LauncherApplication
{
public:
    int Run(HINSTANCE instance, int commandShow) const;

private:
    static bool IsFolderWritable(const wchar_t* folderPath);
};

#pragma once

// Single source of truth for the launcher/updater binary version.
// CI overwrites LAUNCHER_VER_BUILD (and the string) with the workflow run number
// so every published binary carries a distinct, increasing version - antivirus
// reputation systems treat "same version, different bytes" as suspicious.
#define LAUNCHER_VER_MAJOR 2
#define LAUNCHER_VER_MINOR 0
#define LAUNCHER_VER_PATCH 0
#define LAUNCHER_VER_BUILD 0
#define LAUNCHER_VER_STR   "2.0.0.0"

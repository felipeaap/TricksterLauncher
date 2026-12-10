# Trickster Online - Game Launcher

High-performance, modern game launcher and patch client for Trickster Online built with C++20, Direct3D 9, and Dear ImGui.

---

## 🚀 Key Features

- **Modern Vector UI**: Fluid animations, reactive status indicators, and integrated in-launcher login flow built with Dear ImGui and Direct3D 9.
- **Integrated Game Configuration**: Native in-launcher graphics and audio settings modal saving directly to the registry (`HKCU\SOFTWARE\Ntreev\Trickster_NT\Setup`) without needing an external setup app.
- **Fast Integrity Verification**: Multi-threaded SHA-256 verification and atomic delta updates.
- **Robust CDN & Mirror Failover**: Automatic retry policies, download telemetry, and host rotation.
- **Secure Self-Updating**: Standalone self-updater (`LauncherUpdater.exe`) with binary swap verification.
- **Zero External Runtimes**: Self-contained C++ native stack without WebView or .NET dependencies.

---

## 🛠️ How to Build

1. Install **Visual Studio 2022** with the **Desktop development with C++** workload.
2. Clone this repository:
   ```bash
   git clone https://github.com/felipeaap/TricksterLauncher.git
   ```
3. Open `Trickster Launcher.sln`.
4. Select `Release` configuration and `x86` platform.
5. Build the solution (`Ctrl+Shift+B` or via MSBuild).

Build outputs are generated in the `Output/` directory:
- `Output/Trickster Launcher/Splash.exe` (Main launcher application)
- `Output/Trickster Launcher/LauncherUpdater.exe` (Self-updater helper)
- `Output/FileListGen/FileListGen.exe` (Manifest and patch generator utility)
- `Output/Tests/TricksterLauncherTests.exe` (Unit test suite)

---

## 🧪 Running Unit Tests

Run the test suite from the root directory:
```powershell
.\Output\Tests\TricksterLauncherTests.exe
```

---

## 📦 Distribution Packages & Patch Server

Build artifacts and distribution packages are generated automatically as `.zip` files:

- **`TricksterLauncher-win32.zip`**: Client package (`Splash.exe`, `LauncherUpdater.exe`, `config.example.json`)
- **`FileListGen-win32.zip`**: Manifest generator tool (`FileListGen.exe`)
- **`PatchServer-deploy.zip`**: Ready-to-deploy patch server package (`Splash.exe`, `FileListGen.exe`, `server/auth.php`, `manifest.json`)
- **`SHA256SUMS.txt`**: Cryptographic integrity checksums for all release packages

To update client files on the CDN/Patch Server, place game update files inside the patch folder, and run:
```powershell
.\FileListGen.exe
```

For the production release process (game patches and launcher updates), see [docs/publishing.md](docs/publishing.md).

---

## ⚙️ Client Configuration (`LauncherData/config.json`)

```json
{
  "window_title": "Trickster Online",
  "subtitle": "Game Launcher",
  "cdn": "127.0.0.1/patch",
  "use_ssl": false,
  "game_exec": "Trickster/trickster.bin"
}
```

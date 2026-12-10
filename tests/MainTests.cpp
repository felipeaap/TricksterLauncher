#include <iostream>
#include <string>
#include <crtdbg.h>
#include <stdlib.h>

void RunDownloadPolicyTests();
void RunManifestSecurityTests();
void RunDownloadManagerTests();
void RunLauncherStateTests();
void RunConfigTests();
void RunAuthClientTests();
void RunIntegrityTests();
void RunFileVerifierTests();
void RunGameLauncherTests();
void RunManifestManagerTests();
void RunUpdateInstallerTests();
void RunAccountStoreTests();
void RunPreflightTests();
void RunNetworkResilienceTests();
int RunPreflightBench(const std::wstring& clientDir, int runs);

int wmain(int argc, wchar_t** argv)
{
    if (argc >= 3 && std::wstring(argv[1]) == L"--preflight-bench")
        return RunPreflightBench(argv[2], argc >= 4 ? _wtoi(argv[3]) : 5);

    _set_error_mode(_OUT_TO_STDERR);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);

    std::cout << "========================================" << std::endl;
    std::cout << " TricksterLauncher Test Suite" << std::endl;
    std::cout << "========================================" << std::endl;

    try
    {
        RunDownloadPolicyTests();
        RunManifestSecurityTests();
        RunDownloadManagerTests();
        RunLauncherStateTests();
        RunConfigTests();
        RunAuthClientTests();
        RunIntegrityTests();
        RunFileVerifierTests();
        RunGameLauncherTests();
        RunManifestManagerTests();
        RunUpdateInstallerTests();
        RunAccountStoreTests();
        RunPreflightTests();
        RunNetworkResilienceTests();

        std::cout << "========================================" << std::endl;
        std::cout << " ALL TESTS PASSED SUCCESSFULLY! (14/14 suites)" << std::endl;
        std::cout << "========================================" << std::endl;
        return 0;
    }
    catch (const std::exception& ex)
    {
        std::cerr << "[FAIL] Unhandled exception in tests: " << ex.what() << std::endl;
        return 1;
    }
    catch (...)
    {
        std::cerr << "[FAIL] Unknown exception in tests." << std::endl;
        return 1;
    }
}

#include <iostream>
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

int main()
{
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

        std::cout << "========================================" << std::endl;
        std::cout << " ALL TESTS PASSED SUCCESSFULLY! (12/12 suites)" << std::endl;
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

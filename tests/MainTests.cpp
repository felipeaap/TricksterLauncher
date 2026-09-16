#include <iostream>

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

int main()
{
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

        std::cout << "========================================" << std::endl;
        std::cout << " ALL TESTS PASSED SUCCESSFULLY! (11/11 suites)" << std::endl;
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

#pragma once
// Production defaults compiled into the launcher, so players only need the exe.
// A config.json next to the exe (or in LauncherData\) can still override any of
// these for test environments; see config::Load.
//
// The private key that matches ProductionPublicKeyPem is NOT in this repository.
// Regenerate this header with tools\embed-public-key.ps1 if the key is rotated.

namespace config::production
{
    inline constexpr wchar_t WindowTitle[]  = L"Trickster Classic Origin";
    inline constexpr char    SubTitle[]     = "Launcher";
    inline constexpr char    Cdn[]          = "l.tricksterclassic.com/v2";
    // Mirrors tried, in order, when Cdn cannot be reached (for example a host that
    // is not behind Cloudflare). They must serve the same files as Cdn; the signed
    // manifest and the per-file hashes make any mirror safe. Empty entries are ignored.
    inline constexpr const char* CdnBackups[] = { "" };
    inline constexpr bool    UseSsl         = true;
    inline constexpr char    AuthEndpoint[] = "https://tricksterclassic.com/endpoints/launcher_auth.php";
    inline constexpr char    GameExec[]     = "trickster.bin";

    inline constexpr char PublicKeyPem[] =
        "-----BEGIN PUBLIC KEY-----\n"
        "MIIBojANBgkqhkiG9w0BAQEFAAOCAY8AMIIBigKCAYEAnTm4kI5QzkbESX81UyIY\n"
        "C5joL6/Z77k8QHLvNoB0DYvYwpENKXWVvI9n7NGnQD0n5Ar4eKEgGTaplMR597r0\n"
        "5Y2XYvOfH2kIHqVNsWgvBI2AIAJyEEzoHi6Mt7R8iQTQpr529T9zWPClYlaeknt5\n"
        "p632Rgm8sYIBc/zkltXCo2iFZ0XVBYMPDbzUNhyd+ZzS6LhJ7t/q/DIBbTeOEDw4\n"
        "6A6mOBot7FjZG6ogI6MMycBrTOXgjTlZ4Ne4+S7nB+iami0xV/VGBhYNd2jEgH77\n"
        "wC/JeUP5QODMNQMXUv7jay9DDU8KqRB0s85hoKknYC/PjmKoqF/X98RdjFFlrL4I\n"
        "2jK2RIusR67+eTKZFXcGsL/q7jfHTK+H7HP33fTIUctxMeqo3jH7HOUR4WZ8Jktw\n"
        "DuCqlcwp3sDSCY/bkUAEQ/gP7HVPTfe4U87PjkdwvwGpKKVlRQjxVHzjXCVIrKn9\n"
        "NcKp5Ps2ObaltFJe/SSV7HQVet7aVEIiMQfp979Wx2O3AgMBAAE=\n"
        "-----END PUBLIC KEY-----\n"
        ;
}

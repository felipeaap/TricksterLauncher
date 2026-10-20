#pragma once

#define NOMINMAX
#include <windows.h>
#include <wincrypt.h>
#pragma comment(lib, "crypt32.lib")

#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#define CPPHTTPLIB_OPENSSL_SUPPORT
#include "httplib.h"
#include <mutex>
#include <string>
#include <vector>
#include "Config.h"
#include "Logger.h"

namespace ssl_utils
{

inline X509_STORE* GetWindowsSystemCertStore() noexcept
{
    static std::once_flag initFlag;
    static X509_STORE* s_store = nullptr;

    std::call_once(initFlag, []()
    {
        s_store = X509_STORE_new();
        if (!s_store) return;

        const LPCWSTR storeNames[] = { L"ROOT", L"CA" };
        for (const auto storeName : storeNames)
        {
            HCERTSTORE hStore = CertOpenSystemStoreW(0, storeName);
            if (!hStore) continue;

            PCCERT_CONTEXT pContext = nullptr;
            while ((pContext = CertEnumCertificatesInStore(hStore, pContext)) != nullptr)
            {
                const unsigned char* pData = pContext->pbCertEncoded;
                X509* cert = d2i_X509(nullptr, &pData, pContext->cbCertEncoded);
                if (cert)
                {
                    X509_STORE_add_cert(s_store, cert);
                    X509_free(cert);
                }
            }
            CertCloseStore(hStore, 0);
        }
    });

    return s_store;
}

inline void ConfigureSslClient(httplib::SSLClient& client,
                               const std::vector<std::string>& pinnedHashes = config::PinnedCertificateHashes) noexcept
{
    client.enable_server_certificate_verification(true);
    client.enable_server_hostname_verification(true);

    X509_STORE* rootStore = GetWindowsSystemCertStore();
    if (rootStore)
    {
        client.set_ca_cert_store(rootStore);
    }

    if (!pinnedHashes.empty())
    {
        client.set_server_certificate_verifier(
            [pinnedHashes](SSL* ssl) -> httplib::SSLVerifierResponse
            {
                X509* cert = SSL_get_peer_certificate(ssl);
                if (!cert)
                {
                    Logger::LogError("SSL Verification: Peer presented no certificate.");
                    return httplib::SSLVerifierResponse::CertificateRejected;
                }

                unsigned char digest[EVP_MAX_MD_SIZE]{};
                unsigned int digestLen = 0;
                if (X509_digest(cert, EVP_sha256(), digest, &digestLen) != 1)
                {
                    X509_free(cert);
                    Logger::LogError("SSL Verification: Failed to compute certificate digest.");
                    return httplib::SSLVerifierResponse::CertificateRejected;
                }
                X509_free(cert);

                char hex[EVP_MAX_MD_SIZE * 2 + 1]{};
                for (unsigned int i = 0; i < digestLen; ++i)
                {
                    sprintf_s(hex + i * 2, 3, "%02x", digest[i]);
                }

                for (const auto& pin : pinnedHashes)
                {
                    if (_stricmp(pin.c_str(), hex) == 0)
                    {
                        return httplib::SSLVerifierResponse::CertificateAccepted;
                    }
                }

                Logger::LogError(std::string("SSL Verification: Certificate pin mismatch! Seen: ") + hex);
                return httplib::SSLVerifierResponse::CertificateRejected;
            });
    }
}

} // namespace ssl_utils

#pragma once

#define NOMINMAX
#include <windows.h>
#include <wincrypt.h>
#pragma comment(lib, "crypt32.lib")

#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>
#include <openssl/x509_vfy.h>
#include <openssl/err.h>

#define CPPHTTPLIB_OPENSSL_SUPPORT
#include "httplib.h"
#include <mutex>
#include <string>
#include <vector>
#include "Config.h"
#include "Logger.h"

namespace ssl_utils
{

inline const std::vector<std::string>& GetWindowsCertDers() noexcept
{
    static std::vector<std::string> s_ders;
    static std::once_flag s_flag;
    std::call_once(s_flag, []()
    {
        const LPCWSTR storeNames[] = { L"ROOT", L"CA" };
        for (const auto storeName : storeNames)
        {
            HCERTSTORE hStore = CertOpenSystemStoreW(0, storeName);
            if (!hStore) continue;

            PCCERT_CONTEXT pContext = nullptr;
            while ((pContext = CertEnumCertificatesInStore(hStore, pContext)) != nullptr)
            {
                if (pContext->pbCertEncoded && pContext->cbCertEncoded > 0)
                {
                    s_ders.emplace_back(
                        reinterpret_cast<const char*>(pContext->pbCertEncoded),
                        pContext->cbCertEncoded);
                }
            }
            CertCloseStore(hStore, 0);
        }
    });
    return s_ders;
}

inline X509_STORE* CreateFreshSystemStore() noexcept
{
    X509_STORE* store = X509_STORE_new();
    if (!store) return nullptr;

    const auto& ders = GetWindowsCertDers();
    for (const auto& der : ders)
    {
        const unsigned char* pData = reinterpret_cast<const unsigned char*>(der.data());
        X509* cert = d2i_X509(nullptr, &pData, static_cast<long>(der.size()));
        if (cert)
        {
            X509_STORE_add_cert(store, cert);
            X509_free(cert);
        }
    }
    ERR_clear_error();
    return store;
}

inline void ConfigureSslClient(httplib::SSLClient& client,
                               const std::vector<std::string>& pinnedHashes = config::PinnedCertificateHashes) noexcept
{
    if (!pinnedHashes.empty())
    {
        client.enable_server_certificate_verification(false);
        client.enable_server_hostname_verification(false);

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
    else
    {
        client.enable_server_certificate_verification(true);
        client.enable_server_hostname_verification(true);

        X509_STORE* freshStore = CreateFreshSystemStore();
        if (freshStore)
        {
            client.set_ca_cert_store(freshStore);
        }
    }
}

} // namespace ssl_utils

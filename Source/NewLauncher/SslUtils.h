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

/// Why the last Windows chain check on this thread failed (empty when it passed).
inline std::string& LastWindowsVerifyError() noexcept
{
    thread_local std::string s_error;
    return s_error;
}

/// Validates a server chain (leaf first, DER encoded) with the Windows chain engine,
/// including the host name. Unlike the snapshot of the ROOT store handed to OpenSSL,
/// Windows downloads missing trusted roots on demand (Automatic Root Certificates
/// Update) and honours roots added by the user's security software.
inline bool VerifyChainWithWindows(const std::vector<std::string>& derChain,
                                   const std::string& hostName,
                                   DWORD* outError = nullptr) noexcept
{
    DWORD error = static_cast<DWORD>(CERT_E_UNTRUSTEDROOT);
    if (outError) *outError = error;
    if (derChain.empty() || hostName.empty())
        return false;

    HCERTSTORE memStore = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, CERT_STORE_CREATE_NEW_FLAG, nullptr);
    if (!memStore)
        return false;

    PCCERT_CONTEXT leaf = nullptr;
    for (size_t i = 0; i < derChain.size(); ++i)
    {
        PCCERT_CONTEXT added = nullptr;
        if (!CertAddEncodedCertificateToStore(memStore, X509_ASN_ENCODING,
                reinterpret_cast<const BYTE*>(derChain[i].data()), static_cast<DWORD>(derChain[i].size()),
                CERT_STORE_ADD_ALWAYS, i == 0 ? &added : nullptr))
        {
            continue;
        }
        if (i == 0)
            leaf = added;
    }

    bool ok = false;
    if (leaf)
    {
        LPSTR usages[] = { const_cast<LPSTR>(szOID_PKIX_KP_SERVER_AUTH) };
        CERT_CHAIN_PARA chainPara{};
        chainPara.cbSize = sizeof(chainPara);
        chainPara.RequestedUsage.dwType = USAGE_MATCH_TYPE_OR;
        chainPara.RequestedUsage.Usage.cUsageIdentifier = 1;
        chainPara.RequestedUsage.Usage.rgpszUsageIdentifier = usages;

        PCCERT_CHAIN_CONTEXT chain = nullptr;
        if (CertGetCertificateChain(nullptr, leaf, nullptr, memStore, &chainPara, 0, nullptr, &chain) && chain)
        {
            const int wideLen = MultiByteToWideChar(CP_UTF8, 0, hostName.c_str(), -1, nullptr, 0);
            std::wstring wideHost(wideLen > 0 ? wideLen : 0, L'\0');
            if (wideLen > 0)
                MultiByteToWideChar(CP_UTF8, 0, hostName.c_str(), -1, wideHost.data(), wideLen);

            SSL_EXTRA_CERT_CHAIN_POLICY_PARA sslPara{};
            sslPara.cbSize = sizeof(sslPara);
            sslPara.dwAuthType = AUTHTYPE_SERVER;
            sslPara.pwszServerName = wideHost.data();

            CERT_CHAIN_POLICY_PARA policyPara{};
            policyPara.cbSize = sizeof(policyPara);
            policyPara.pvExtraPolicyPara = &sslPara;

            CERT_CHAIN_POLICY_STATUS policyStatus{};
            policyStatus.cbSize = sizeof(policyStatus);
            if (CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL, chain, &policyPara, &policyStatus))
            {
                error = policyStatus.dwError;
                ok = (policyStatus.dwError == 0);
            }
            CertFreeCertificateChain(chain);
        }
        else
        {
            error = GetLastError();
        }
        CertFreeCertificateContext(leaf);
    }
    CertCloseStore(memStore, 0);

    if (outError) *outError = ok ? 0 : error;
    return ok;
}

inline std::string DescribeWindowsCertError(DWORD error)
{
    switch (static_cast<HRESULT>(error))
    {
    case CERT_E_EXPIRED:        return "certificate expired or not yet valid (check the PC date and time)";
    case CERT_E_UNTRUSTEDROOT:  return "untrusted root certificate";
    case CERT_E_CHAINING:       return "incomplete certificate chain";
    case CERT_E_CN_NO_MATCH:    return "certificate does not match the host name";
    case CERT_E_WRONG_USAGE:    return "certificate not valid for servers";
    case TRUST_E_CERT_SIGNATURE:return "bad certificate signature";
    case CRYPT_E_REVOKED:       return "certificate revoked";
    default: break;
    }
    char buffer[32]{};
    sprintf_s(buffer, "0x%08lX", static_cast<unsigned long>(error));
    return std::string("Windows error ") + buffer;
}

/// Second opinion when OpenSSL rejects the chain: asks Windows, which can fetch a
/// trusted root this PC never downloaded. Accepts only a chain Windows fully trusts
/// for this host; otherwise leaves the OpenSSL verdict (rejection) in place.
inline httplib::SSLVerifierResponse WindowsFallbackVerifier(SSL* ssl) noexcept
{
    LastWindowsVerifyError().clear();
    if (SSL_get_verify_result(ssl) == X509_V_OK)
        return httplib::SSLVerifierResponse::NoDecisionMade; // httplib checks the host name

    const char* serverName = SSL_get_servername(ssl, TLSEXT_NAMETYPE_host_name);
    STACK_OF(X509)* peerChain = SSL_get_peer_cert_chain(ssl);
    X509* leafCert = SSL_get1_peer_certificate(ssl);
    if (!serverName || !leafCert)
    {
        if (leafCert) X509_free(leafCert);
        return httplib::SSLVerifierResponse::NoDecisionMade;
    }

    auto toDer = [](X509* cert)
    {
        std::string der;
        const int len = i2d_X509(cert, nullptr);
        if (len > 0)
        {
            der.resize(static_cast<size_t>(len));
            unsigned char* out = reinterpret_cast<unsigned char*>(der.data());
            i2d_X509(cert, &out);
        }
        return der;
    };

    std::vector<std::string> ders;
    ders.push_back(toDer(leafCert));
    X509_free(leafCert);
    if (peerChain)
    {
        for (int i = 0; i < sk_X509_num(peerChain); ++i)
        {
            std::string der = toDer(sk_X509_value(peerChain, i));
            if (!der.empty() && der != ders.front())
                ders.push_back(std::move(der));
        }
    }

    DWORD winError = 0;
    if (VerifyChainWithWindows(ders, serverName, &winError))
    {
        Logger::LogError(std::string("SSL: certificate for ") + serverName + " trusted by Windows (OpenSSL said: " +
                         X509_verify_cert_error_string(SSL_get_verify_result(ssl)) + ").");
        return httplib::SSLVerifierResponse::CertificateAccepted;
    }
    LastWindowsVerifyError() = DescribeWindowsCertError(winError);
    return httplib::SSLVerifierResponse::NoDecisionMade;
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
        client.set_server_certificate_verifier(&WindowsFallbackVerifier);
    }
}

} // namespace ssl_utils

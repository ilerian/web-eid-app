/*
 * Copyright (c) 2020-2025 Estonian Information System Authority
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#include "hashsigner.hpp"

#include "pcsc-cpp/pcsc-cpp-utils.hpp"

#include <QScopeGuard>

#include <optional>

#include <openssl/bn.h>
#include <openssl/crypto.h>
#include <openssl/ecdsa.h>
#include <openssl/evp.h>
#include <openssl/x509.h>

using namespace electronic_id;
using pcsc_cpp::byte_vector;

SignatureFormat::SignatureFormat(const QByteArray& certificate)
{
    auto data = reinterpret_cast<const unsigned char*>(certificate.constData());
    const std::unique_ptr<X509, decltype(&X509_free)> x509(
        d2i_X509(nullptr, &data, long(certificate.size())), X509_free);
    const EVP_PKEY* key = x509 ? X509_get0_pubkey(x509.get()) : nullptr;
    if (!key) {
        THROW(ArgumentFatalError, "The signing certificate cannot be read");
    }

    // For an EC key this is the bit length of the order of the curve.
    const auto numberLength = size_t(EVP_PKEY_get_bits(key) + 7) / 8;
    switch (EVP_PKEY_get_base_id(key)) {
    case EVP_PKEY_RSA:
        signatureLength = numberLength;
        break;
    case EVP_PKEY_EC:
        isEC = true;
        signatureLength = 2 * numberLength;
        break;
    default:
        THROW(ArgumentFatalError, "The key type of the signing certificate is not supported");
    }
}

byte_vector SignatureFormat::normalized(byte_vector signature) const
{
    if (signature.size() == signatureLength) {
        return signature;
    }

    if (!isEC && !signature.empty() && signature.size() < signatureLength) {
        signature.insert(signature.begin(), signatureLength - signature.size(), 0);
        return signature;
    }

    if (isEC) {
        const unsigned char* data = signature.data();
        const std::unique_ptr<ECDSA_SIG, decltype(&ECDSA_SIG_free)> der(
            d2i_ECDSA_SIG(nullptr, &data, long(signature.size())), ECDSA_SIG_free);
        const auto half = int(signatureLength / 2);
        byte_vector raw(signatureLength);
        if (der && data == signature.data() + signature.size()
            && BN_bn2binpad(ECDSA_SIG_get0_r(der.get()), raw.data(), half) == half
            && BN_bn2binpad(ECDSA_SIG_get0_s(der.get()), raw.data() + half, half) == half) {
            return raw;
        }
    }

    THROW(SmartCardError,
          "The card returned a signature of " + std::to_string(signature.size())
              + " bytes, expected " + std::to_string(signatureLength));
}

HashAlgorithm hashAlgorithmOfEach(const HashAlgorithm declared, const qsizetype totalLength)
{
    if (declared == HashAlgorithm::SHA512
        && totalLength == qsizetype(declared.hashByteLength())) {
        return HashAlgorithm::SHA256;
    }
    return declared;
}

std::pair<QByteArray, SignatureAlgorithm> signHashes(const ElectronicID& eid, byte_vector&& pin,
                                                     const QByteArray& hashes,
                                                     const HashAlgorithm hashAlgo,
                                                     const QByteArray& certificate)
{
    const auto erasePin = qScopeGuard([&pin] { OPENSSL_cleanse(pin.data(), pin.size()); });

    const auto hashLength = qsizetype(hashAlgo.hashByteLength());
    if (hashes.isEmpty() || hashes.size() % hashLength != 0) {
        THROW(ArgumentFatalError, "The value to sign is not a list of whole hashes");
    }

    // Read before the card is used: a certificate that cannot be handled costs no signature.
    const SignatureFormat format(certificate);

    QByteArray signatures;
    signatures.reserve(hashes.size() / hashLength * qsizetype(format.length()));
    std::optional<SignatureAlgorithm> algorithm;

    for (qsizetype start = 0; start < hashes.size(); start += hashLength) {
        const byte_vector hash(hashes.cbegin() + start, hashes.cbegin() + start + hashLength);

        // Signing consumes the PIN it is given, so each signature needs its own copy; sent again
        // after being consumed, it would be a wrong PIN and cost a try. The copy keeps the
        // capacity, which the card implementations need for padding.
        byte_vector pinCopy;
        pinCopy.reserve(pin.capacity());
        pinCopy.assign(pin.cbegin(), pin.cend());

        auto [signature, signatureAlgorithm] =
            eid.signWithSigningKey(std::move(pinCopy), hash, hashAlgo);
        OPENSSL_cleanse(pinCopy.data(), pinCopy.size());

        const auto value = format.normalized(std::move(signature));
        signatures.append(reinterpret_cast<const char*>(value.data()), qsizetype(value.size()));
        algorithm = signatureAlgorithm;
    }

    return {signatures, *algorithm};
}

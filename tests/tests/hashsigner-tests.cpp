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

// https://bugreports.qt.io/browse/QTBUG-72073
#define QT_NO_FLOAT16_OPERATORS
#include "command-handlers/hashsigner.hpp"
#include "command-handlers/sign.hpp"

QT_WARNING_PUSH
QT_WARNING_DISABLE_MSVC(4127)
QT_WARNING_DISABLE_MSVC(4702)
#include <QtTest>
QT_WARNING_POP

#include <openssl/ec.h>
#include <openssl/ecdsa.h>
#include <openssl/evp.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>

using namespace electronic_id;
using pcsc_cpp::byte_vector;

// getcommandhandler-mock.cpp is not linked here; the controller library refers to this function.
CommandHandler::ptr getCommandHandler(const CommandWithArguments&)
{
    throw std::logic_error("not used in these tests");
}

namespace
{

using Key = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;

const byte_vector PIN {'1', '2', '3', '4', '5'};
constexpr size_t PIN_CAPACITY = 21;

Key generateKey(const QByteArray& type, const QByteArray& size)
{
    EVP_PKEY* key = type == "RSA" ? EVP_RSA_gen(size.toUInt()) : EVP_EC_gen(size.constData());
    if (!key) {
        throw std::runtime_error("key generation failed");
    }
    return {key, EVP_PKEY_free};
}

QByteArray certificateFor(EVP_PKEY* key)
{
    const std::unique_ptr<X509, decltype(&X509_free)> cert(X509_new(), X509_free);
    ASN1_INTEGER_set(X509_get_serialNumber(cert.get()), 1);
    X509_gmtime_adj(X509_getm_notBefore(cert.get()), 0);
    X509_gmtime_adj(X509_getm_notAfter(cert.get()), 3600);
    X509_set_pubkey(cert.get(), key);
    X509_sign(cert.get(), key, EVP_sha256());
    unsigned char* der = nullptr;
    const int length = i2d_X509(cert.get(), &der);
    const QByteArray result(reinterpret_cast<const char*>(der), length);
    OPENSSL_free(der);
    return result;
}

byte_vector rawToDer(const byte_vector& raw)
{
    const int half = int(raw.size() / 2);
    const std::unique_ptr<ECDSA_SIG, decltype(&ECDSA_SIG_free)> sig(ECDSA_SIG_new(),
                                                                    ECDSA_SIG_free);
    ECDSA_SIG_set0(sig.get(), BN_bin2bn(raw.data(), half, nullptr),
                   BN_bin2bn(raw.data() + half, half, nullptr));
    unsigned char* der = nullptr;
    const int length = i2d_ECDSA_SIG(sig.get(), &der);
    const byte_vector result(der, der + length);
    OPENSSL_free(der);
    return result;
}

byte_vector derToRaw(const byte_vector& der, size_t length)
{
    const unsigned char* data = der.data();
    const std::unique_ptr<ECDSA_SIG, decltype(&ECDSA_SIG_free)> sig(
        d2i_ECDSA_SIG(nullptr, &data, long(der.size())), ECDSA_SIG_free);
    byte_vector raw(length);
    const int half = int(length / 2);
    BN_bn2binpad(ECDSA_SIG_get0_r(sig.get()), raw.data(), half);
    BN_bn2binpad(ECDSA_SIG_get0_s(sig.get()), raw.data() + half, half);
    return raw;
}

/** Signs with a key in memory. Like the real cards it consumes the PIN, and refuses a wrong one. */
class FakeCard : public ElectronicID
{
public:
    enum Output { RAW, DER, TRUNCATED };

    FakeCard(EVP_PKEY* _key, Output _output) :
        ElectronicID(std::make_unique<pcsc_cpp::SmartCard>()), key(_key), output(_output)
    {
    }

    Signature signWithSigningKey(byte_vector&& pin, const byte_vector& hash,
                                 const HashAlgorithm hashAlgo) const override
    {
        const byte_vector consumed = std::move(pin);
        if (consumed != PIN || consumed.empty()) {
            throw VerifyPinFailed(VerifyPinFailed::Status::RETRY_ALLOWED, nullptr, 2);
        }
        const std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> ctx(
            EVP_PKEY_CTX_new(key, nullptr), EVP_PKEY_CTX_free);
        EVP_PKEY_sign_init(ctx.get());
        EVP_PKEY_CTX_set_signature_md(
            ctx.get(), hashAlgo == HashAlgorithm::SHA512 ? EVP_sha512() : EVP_sha256());
        size_t length = 0;
        EVP_PKEY_sign(ctx.get(), nullptr, &length, hash.data(), hash.size());
        byte_vector signature(length);
        EVP_PKEY_sign(ctx.get(), signature.data(), &length, hash.data(), hash.size());
        signature.resize(length);

        ++signatureCount;
        const bool isEC = EVP_PKEY_get_base_id(key) == EVP_PKEY_EC;
        if (isEC && output != DER) {
            signature = derToRaw(signature, size_t(EVP_PKEY_get_bits(key) + 7) / 8 * 2);
        }
        if (output == TRUNCATED) {
            signature.pop_back();
        }
        return {signature, {isEC ? SignatureAlgorithm::ES : SignatureAlgorithm::RS, hashAlgo}};
    }

    byte_vector getCertificate(const CertificateType) const override { return {}; }
    JsonWebSignatureAlgorithm authSignatureAlgorithm() const override
    {
        return JsonWebSignatureAlgorithm::ES256;
    }
    PinMinMaxLength authPinMinMaxLength() const override { return {4, 12}; }
    PinRetriesRemainingAndMax authPinRetriesLeft() const override { return {3, 3}; }
    byte_vector signWithAuthKey(byte_vector&&, const byte_vector&) const override { return {}; }
    const std::set<SignatureAlgorithm>& supportedSigningAlgorithms() const override
    {
        static const std::set<SignatureAlgorithm> algorithms;
        return algorithms;
    }
    PinMinMaxLength signingPinMinMaxLength() const override { return {5, 12}; }
    PinRetriesRemainingAndMax signingPinRetriesLeft() const override { return {3, 3}; }
    std::string name() const override { return "fake card"; }
    Type type() const override { return EstEID; }

    mutable int signatureCount = 0;

private:
    EVP_PKEY* key;
    Output output;
};

byte_vector pinWithCapacity()
{
    byte_vector pin;
    pin.reserve(PIN_CAPACITY);
    pin.assign(PIN.cbegin(), PIN.cend());
    return pin;
}

bool verifies(EVP_PKEY* key, const QByteArray& signature, const QByteArray& hash)
{
    byte_vector value(signature.cbegin(), signature.cend());
    if (EVP_PKEY_get_base_id(key) == EVP_PKEY_EC) {
        value = rawToDer(value);
    }
    const std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> ctx(
        EVP_PKEY_CTX_new(key, nullptr), EVP_PKEY_CTX_free);
    EVP_PKEY_verify_init(ctx.get());
    EVP_PKEY_CTX_set_signature_md(ctx.get(), EVP_sha256());
    return EVP_PKEY_verify(ctx.get(), value.data(), value.size(),
                           reinterpret_cast<const unsigned char*>(hash.constData()),
                           size_t(hash.size()))
        == 1;
}

QByteArray hashOf(int document)
{
    return QCryptographicHash::hash(QByteArray::number(document), QCryptographicHash::Sha256);
}

} // namespace

class HashSignerTests : public QObject
{
    Q_OBJECT

private slots:
    void everySignatureHasTheLengthOfTheKeyAndBelongsToItsHash_data();
    void everySignatureHasTheLengthOfTheKeyAndBelongsToItsHash();
    void signatureOfWrongLengthStopsTheWholeCall();
    void shortRsaSignatureIsPadded();
    void wrongPinIsNotSentAgain();
    void unusableCertificateCostsNoSignature();
    void partOfAHashIsRefused();
    void sixtyFourBytesAreTwoSha256Hashes();
    void signCommandAcceptsJoinedHashesOnly();
};

void HashSignerTests::everySignatureHasTheLengthOfTheKeyAndBelongsToItsHash_data()
{
    QTest::addColumn<QByteArray>("type");
    QTest::addColumn<QByteArray>("size");
    QTest::addColumn<int>("length");
    QTest::addColumn<bool>("der");

    QTest::newRow("RSA-2048") << QByteArray("RSA") << QByteArray("2048") << 256 << false;
    QTest::newRow("RSA-3072") << QByteArray("RSA") << QByteArray("3072") << 384 << false;
    QTest::newRow("RSA-4096") << QByteArray("RSA") << QByteArray("4096") << 512 << false;
    QTest::newRow("P-256") << QByteArray("EC") << QByteArray("P-256") << 64 << false;
    QTest::newRow("P-384") << QByteArray("EC") << QByteArray("P-384") << 96 << false;
    QTest::newRow("P-521") << QByteArray("EC") << QByteArray("P-521") << 132 << false;
    QTest::newRow("P-256 in DER") << QByteArray("EC") << QByteArray("P-256") << 64 << true;
    QTest::newRow("P-521 in DER") << QByteArray("EC") << QByteArray("P-521") << 132 << true;
}

void HashSignerTests::everySignatureHasTheLengthOfTheKeyAndBelongsToItsHash()
{
    QFETCH(QByteArray, type);
    QFETCH(QByteArray, size);
    QFETCH(int, length);
    QFETCH(bool, der);

    const auto key = generateKey(type, size);
    const FakeCard card(key.get(), der ? FakeCard::DER : FakeCard::RAW);
    for (const int count : {1, 2, 5}) {
        QByteArray hashes;
        for (int i = 0; i < count; ++i) {
            hashes += hashOf(i);
        }

        const auto [signatures, algorithm] = signHashes(
            card, pinWithCapacity(), hashes, HashAlgorithm::SHA256, certificateFor(key.get()));

        QCOMPARE(int(signatures.size()), count * length);
        QVERIFY(algorithm == HashAlgorithm(HashAlgorithm::SHA256));
        for (int i = 0; i < count; ++i) {
            QVERIFY(verifies(key.get(), signatures.mid(i * length, length), hashOf(i)));
        }
    }
}

void HashSignerTests::signatureOfWrongLengthStopsTheWholeCall()
{
    const auto key = generateKey("EC", "P-256");
    const FakeCard card(key.get(), FakeCard::TRUNCATED);
    QVERIFY_THROWS_EXCEPTION(SmartCardError, signHashes(card, pinWithCapacity(), hashOf(0) + hashOf(1),
                                        HashAlgorithm::SHA256, certificateFor(key.get())));
    QCOMPARE(card.signatureCount, 1);
}

void HashSignerTests::shortRsaSignatureIsPadded()
{
    const SignatureFormat format(certificateFor(generateKey("RSA", "2048").get()));
    const auto padded = format.normalized(byte_vector(255, 7));
    QCOMPARE(padded.size(), size_t(256));
    QCOMPARE(int(padded[0]), 0);
    QCOMPARE(int(padded[1]), 7);
    QVERIFY_THROWS_EXCEPTION(SmartCardError, format.normalized(byte_vector(257, 7)));
    QVERIFY_THROWS_EXCEPTION(SmartCardError, format.normalized({}));
}

void HashSignerTests::wrongPinIsNotSentAgain()
{
    const auto key = generateKey("EC", "P-256");
    const FakeCard card(key.get(), FakeCard::RAW);
    QVERIFY_THROWS_EXCEPTION(VerifyPinFailed, signHashes(card, {'9', '9', '9', '9', '9'}, hashOf(0) + hashOf(1),
                                        HashAlgorithm::SHA256, certificateFor(key.get())));
    QCOMPARE(card.signatureCount, 0);
}

void HashSignerTests::unusableCertificateCostsNoSignature()
{
    const auto key = generateKey("EC", "P-256");
    const FakeCard card(key.get(), FakeCard::RAW);
    QVERIFY_THROWS_EXCEPTION(ArgumentFatalError, signHashes(card, pinWithCapacity(), hashOf(0), HashAlgorithm::SHA256,
                                        "not a certificate"));
    QCOMPARE(card.signatureCount, 0);
}

void HashSignerTests::partOfAHashIsRefused()
{
    const auto key = generateKey("EC", "P-256");
    const FakeCard card(key.get(), FakeCard::RAW);
    for (const auto& hashes : {QByteArray(), hashOf(0) + "x", hashOf(0).chopped(1)}) {
        QVERIFY_THROWS_EXCEPTION(ArgumentFatalError, signHashes(card, pinWithCapacity(), hashes, HashAlgorithm::SHA256,
                                            certificateFor(key.get())));
    }
    QCOMPARE(card.signatureCount, 0);
}

void HashSignerTests::sixtyFourBytesAreTwoSha256Hashes()
{
    // The extension declares two joined SHA-256 hashes as SHA-512.
    QVERIFY(hashAlgorithmOfEach(HashAlgorithm::SHA512, 64) == HashAlgorithm::SHA256);
    QVERIFY(hashAlgorithmOfEach(HashAlgorithm::SHA256, 64) == HashAlgorithm::SHA256);
    // Longer values keep what the page declared.
    QVERIFY(hashAlgorithmOfEach(HashAlgorithm::SHA512, 128) == HashAlgorithm::SHA512);
    QVERIFY(hashAlgorithmOfEach(HashAlgorithm::SHA256, 128) == HashAlgorithm::SHA256);
    QVERIFY(hashAlgorithmOfEach(HashAlgorithm::SHA384, 48) == HashAlgorithm::SHA384);
}

void HashSignerTests::signCommandAcceptsJoinedHashesOnly()
{
    const auto command = [](int bytes, const char* algorithm) {
        return CommandWithArguments {CommandType::SIGN,
                                     {{"hash", QByteArray(bytes, 'h').toBase64()},
                                      {"hashFunction", algorithm},
                                      {"certificate", "Y2VydA=="},
                                      {"origin", "https://example.org"}}};
    };
    Sign one(command(32, "SHA-256"));
    Sign two(command(64, "SHA-512"));
    Sign three(command(96, "SHA-256"));
    QVERIFY_THROWS_EXCEPTION(CommandHandlerInputDataError, Sign(command(33, "SHA-256")));
    QVERIFY_THROWS_EXCEPTION(CommandHandlerInputDataError, Sign(command(96, "SHA-512")));
}

QTEST_MAIN(HashSignerTests)

#include "hashsigner-tests.moc"

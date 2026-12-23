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

#pragma once

#include "electronic-id/electronic-id.hpp"

#include <QByteArray>

/**
 * Signing of several document hashes with one call (bulk signing).
 *
 * Hashes and signatures travel joined, with no count and no separator, because the interface
 * between the web page and the browser extension has room for one value only. The website cuts
 * the signatures by the length that follows from the certificate's key, so every signature must
 * have exactly that length:
 *  - RSA: the length of the modulus,
 *  - ECDSA: r || s, each as long as the order of the curve.
 */

/** The shape of the signature values of one certificate's key. */
class SignatureFormat
{
public:
    /** @param certificate DER encoding of the signing certificate. */
    explicit SignatureFormat(const QByteArray& certificate);

    /** Bytes of one signature. */
    size_t length() const { return signatureLength; }

    /**
     * The signature in the format above. A card or its driver should return just that, but a
     * DER-encoded ECDSA signature and an RSA signature without its leading zeros are
     * converted. Anything else throws, as it would shift the signatures that follow it.
     */
    pcsc_cpp::byte_vector normalized(pcsc_cpp::byte_vector signature) const;

private:
    bool isEC = false;
    size_t signatureLength = 0;
};

/**
 * The hash algorithm of each hash in a value of the given length.
 *
 * The extension replaces the declared algorithm with the one whose output is as long as the whole
 * value. Two joined SHA-256 hashes therefore arrive as one SHA-512 hash and nothing tells them
 * apart; they are taken as two SHA-256 hashes, which is what bulk signing uses.
 */
electronic_id::HashAlgorithm hashAlgorithmOfEach(const electronic_id::HashAlgorithm declared,
                                                 const qsizetype totalLength);

/**
 * Signs each of the joined hashes, in order.
 *
 * @return the joined signatures, all of SignatureFormat::length() bytes, and their algorithm.
 */
std::pair<QByteArray, electronic_id::SignatureAlgorithm>
signHashes(const electronic_id::ElectronicID& eid, pcsc_cpp::byte_vector&& pin,
           const QByteArray& hashes, const electronic_id::HashAlgorithm hashAlgo,
           const QByteArray& certificate);

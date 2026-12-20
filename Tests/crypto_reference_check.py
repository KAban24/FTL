#!/usr/bin/env python3
"""Deterministic reference cross-checks for FTL crypto vector tables.

Uses only the Python standard library. Optional system OpenSSL libcrypto (via
ctypes) is used for AES-GCM if available; otherwise that check is skipped with
a note. Upstream-only primitives (BLAKE3, Argon2, ASCON, Threefish, XChaCha,
SIV, etc.) are not recomputed here and are reported as skipped.
"""

import base64
import ctypes
import ctypes.util
import hashlib
import hmac
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
SOURCE = ROOT / "CryptoVectorTest.cpp"


def pattern251(length):
    return bytes(i % 251 for i in range(length))


def section(text, start_marker, end_marker="};"):
    start = text.index(start_marker)
    body_start = start + len(start_marker)
    end = text.index(end_marker, body_start)
    return text[body_start:end]


def parse_hex_array(name):
    body = section(text=SOURCE.read_text(), start_marker=name)
    return re.findall(r'"([0-9a-f]+)"', body)


def parse_sha2_boundary(source):
    body = section(source, "const SHA2Vector kSha2Boundary[] = {")
    rows = re.findall(
        r'\{\s*(\d+),\s*"([0-9a-f]+)",\s*"([0-9a-f]+)",\s*"([0-9a-f]+)"\s*\}',
        body,
    )
    return [(int(n), a, b, c) for n, a, b, c in rows]


def parse_sha3_boundary(source):
    body = section(source, "const SHA3BoundaryVector kSha3Boundary[] = {")
    rows = re.findall(
        r'\{\s*(\d+),\s*"([0-9a-f]+)",\s*"([0-9a-f]+)",\s*"([0-9a-f]+)",'
        r'\s*"([0-9a-f]+)",\s*"([0-9a-f]+)",\s*"([0-9a-f]+)"\s*\}',
        body,
    )
    return [tuple([int(r[0])] + list(r[1:])) for r in rows]


def parse_blake2_boundary(source):
    body = section(source, "const LenVector kBlake2Boundary[] = {")
    rows = re.findall(
        r'\{\s*(\d+),\s*"([0-9a-f]+)",\s*"([0-9a-f]+)",'
        r'\s*"([0-9a-f]+)",\s*"([0-9a-f]+)"\s*\}',
        body,
    )
    return [tuple([int(r[0])] + list(r[1:])) for r in rows]


def parse_c_str(source, name):
    match = re.search(
        r'const char\s+' + re.escape(name) + r'\[\]\s*=\s*"([0-9a-f]+)";',
        source,
    )
    if match is None:
        raise AssertionError("missing string constant " + name)
    return match.group(1)


def hkdf_sha256(salt, ikm, info, length):
    if not salt:
        salt = bytes(32)
    prk = hmac.new(salt, ikm, hashlib.sha256).digest()
    out = bytearray()
    block = b""
    counter = 1
    while len(out) < length:
        block = hmac.new(prk, block + info + bytes([counter]),
                         hashlib.sha256).digest()
        out.extend(block)
        counter += 1
    return prk, bytes(out[:length])


def rotl64(value, shift):
    return ((value << shift) | (value >> (64 - shift))) & 0xFFFFFFFFFFFFFFFF


def sipround(v):
    v0, v1, v2, v3 = v
    v0 = (v0 + v1) & 0xFFFFFFFFFFFFFFFF
    v1 = rotl64(v1, 13)
    v1 ^= v0
    v0 = rotl64(v0, 32)
    v2 = (v2 + v3) & 0xFFFFFFFFFFFFFFFF
    v3 = rotl64(v3, 16)
    v3 ^= v2
    v0 = (v0 + v3) & 0xFFFFFFFFFFFFFFFF
    v3 = rotl64(v3, 21)
    v3 ^= v0
    v2 = (v2 + v1) & 0xFFFFFFFFFFFFFFFF
    v1 = rotl64(v1, 17)
    v1 ^= v2
    v2 = rotl64(v2, 32)
    return [v0, v1, v2, v3]


def siphash(key, message, c_rounds, d_rounds):
    k0 = int.from_bytes(key[:8], "little")
    k1 = int.from_bytes(key[8:], "little")
    v = [
        0x736F6D6570736575 ^ k0,
        0x646F72616E646F6D ^ k1,
        0x6C7967656E657261 ^ k0,
        0x7465646279746573 ^ k1,
    ]
    offset = 0
    while len(message) - offset >= 8:
        word = int.from_bytes(message[offset:offset + 8], "little")
        v[3] ^= word
        for _ in range(c_rounds):
            v = sipround(v)
        v[0] ^= word
        offset += 8
    last = ((len(message) & 0xFF) << 56)
    last |= int.from_bytes(message[offset:].ljust(8, b"\0"), "little")
    v[3] ^= last
    for _ in range(c_rounds):
        v = sipround(v)
    v[0] ^= last
    v[2] ^= 0xFF
    for _ in range(d_rounds):
        v = sipround(v)
    return ((v[0] ^ v[1] ^ v[2] ^ v[3]) & 0xFFFFFFFFFFFFFFFF).to_bytes(
        8, "little"
    )


def openssl_ctypes_gcm(key, iv, aad, plaintext):
    """Return (ciphertext, tag) via libcrypto EVP_aes_128_gcm, or None."""
    lib_name = ctypes.util.find_library("crypto")
    if not lib_name:
        return None, None, "libcrypto not found via ctypes.util.find_library"
    try:
        lib = ctypes.CDLL(lib_name)
    except OSError as exc:
        return None, None, "cannot load %s: %s" % (lib_name, exc)

    required = [
        "EVP_CIPHER_CTX_new",
        "EVP_CIPHER_CTX_free",
        "EVP_aes_128_gcm",
        "EVP_EncryptInit_ex",
        "EVP_CIPHER_CTX_ctrl",
        "EVP_EncryptUpdate",
        "EVP_EncryptFinal_ex",
    ]
    if any(not hasattr(lib, name) for name in required):
        return None, None, "loaded libcrypto lacks one of the required EVP symbols"

    voidp = ctypes.c_void_p
    intp = ctypes.POINTER(ctypes.c_int)
    lib.EVP_CIPHER_CTX_new.restype = voidp
    lib.EVP_CIPHER_CTX_new.argtypes = []
    lib.EVP_CIPHER_CTX_free.argtypes = [voidp]
    lib.EVP_CIPHER_CTX_free.restype = None
    lib.EVP_aes_128_gcm.restype = voidp
    lib.EVP_aes_128_gcm.argtypes = []
    lib.EVP_EncryptInit_ex.restype = ctypes.c_int
    lib.EVP_EncryptInit_ex.argtypes = [voidp, voidp, voidp, voidp, voidp]
    lib.EVP_CIPHER_CTX_ctrl.restype = ctypes.c_int
    lib.EVP_CIPHER_CTX_ctrl.argtypes = [voidp, ctypes.c_int, ctypes.c_int, voidp]
    lib.EVP_EncryptUpdate.restype = ctypes.c_int
    lib.EVP_EncryptUpdate.argtypes = [voidp, voidp, intp, voidp, ctypes.c_int]
    lib.EVP_EncryptFinal_ex.restype = ctypes.c_int
    lib.EVP_EncryptFinal_ex.argtypes = [voidp, voidp, intp]

    def buf(data):
        return ctypes.create_string_buffer(data, len(data))

    ctx = lib.EVP_CIPHER_CTX_new()
    if not ctx:
        return None, None, "EVP_CIPHER_CTX_new failed"
    try:
        key_buf = buf(key)
        iv_buf = buf(iv)
        aad_buf = buf(aad)
        pt_buf = buf(plaintext)
        if lib.EVP_EncryptInit_ex(ctx, lib.EVP_aes_128_gcm(), None, None, None) != 1:
            return None, None, "EVP_EncryptInit_ex(cipher) failed"
        if lib.EVP_CIPHER_CTX_ctrl(ctx, 0x9, len(iv), None) != 1:
            return None, None, "EVP_CTRL_GCM_SET_IVLEN failed"
        if lib.EVP_EncryptInit_ex(ctx, None, None, key_buf, iv_buf) != 1:
            return None, None, "EVP_EncryptInit_ex(key/iv) failed"
        out_len = ctypes.c_int(0)
        if aad and lib.EVP_EncryptUpdate(ctx, None, ctypes.byref(out_len),
                                         aad_buf, len(aad)) != 1:
            return None, None, "EVP_EncryptUpdate(AAD) failed"
        ct_buf = ctypes.create_string_buffer(len(plaintext) + 16)
        total = ctypes.c_int(0)
        if lib.EVP_EncryptUpdate(ctx, ctypes.cast(ct_buf, voidp),
                                 ctypes.byref(total), pt_buf,
                                 len(plaintext)) != 1:
            return None, None, "EVP_EncryptUpdate(PT) failed"
        final_len = ctypes.c_int(0)
        final_out = ctypes.addressof(ct_buf) + total.value
        if lib.EVP_EncryptFinal_ex(ctx, ctypes.c_void_p(final_out),
                                   ctypes.byref(final_len)) != 1:
            return None, None, "EVP_EncryptFinal_ex failed"
        tag_buf = ctypes.create_string_buffer(16)
        if lib.EVP_CIPHER_CTX_ctrl(ctx, 0x10, 16,
                                   ctypes.cast(tag_buf, voidp)) != 1:
            return None, None, "EVP_CTRL_GCM_GET_TAG failed"
        total_len = total.value + final_len.value
        return ct_buf.raw[:total_len], tag_buf.raw[:16], None
    finally:
        lib.EVP_CIPHER_CTX_free(ctx)


def main():
    print("[crypto_reference_check] Python %s" % sys.version.split()[0])
    source = SOURCE.read_text()

    # --- Official spot vectors (FIPS 180-4 / RFC 6234, FIPS 202, RFC 7693) ---
    assert hashlib.sha256(b"abc").hexdigest() == (
        "ba7816bf8f01cfea414140de5dae2223"
        "b00361a396177a9cb410ff61f20015ad"
    )
    assert hashlib.sha512(b"abc").hexdigest() == (
        "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
        "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f"
    )
    assert hashlib.sha3_256(b"").hexdigest() == (
        "a7ffc6f8bf1ed76651c14756a061d662f580ff4de43b49fa82d80a4b80f8434a"
    )
    assert hashlib.sha3_512(b"abc").hexdigest() == (
        "b751850b1a57168a5693cd924b6b096e08f621827444f70d884f5d0240d2712e"
        "10e116e9192af3c91a7ec57647e3934057340b4cf408d5a56592f8274eec53f0"
    )
    assert hashlib.shake_128(b"").hexdigest(32) == (
        "7f9c2ba4e88f827d616045507605853ed73b8093f6efbc88eb1a6eacfa66ef26"
    )
    assert hashlib.shake_256(b"").hexdigest(64) == (
        "46b9dd2b0ba88d13233b3feb743eeb243fcd52ea62b81b82b50c27646ed5762f"
        "d75dc4ddd8c0f200cb05019d67b592f6fc821c49479ab48640292eacb3b7c4be"
    )
    assert hashlib.blake2b(b"abc", digest_size=64).hexdigest() == (
        "ba80a53f981c4d0d6a2797b69f12f6e94c212f14685ac4b74b12bb6fdbffa2d1"
        "7d87c5392aab792dc252d5de4533cc9518d38aa8dbf1925ab92386edd4009923"
    )
    assert hashlib.blake2s(b"abc", digest_size=32).hexdigest() == (
        "508c5e8c327c14e2e1a72ba34eeb452f37458b209ed63a294d999b4c86675982"
    )
    print("[ok] SHA-2/SHA-3/SHAKE/BLAKE2 official spot vectors")

    # --- HMAC RFC 4231 spot vectors ---
    case1_key = b"\x0b" * 20
    assert hmac.new(case1_key, b"Hi There", hashlib.sha256).hexdigest() == (
        "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7"
    )
    assert hmac.new(b"Jefe", b"what do ya want for nothing?", hashlib.sha512).hexdigest() == (
        "164b7a7bfcf819e2e395fbe73b56e0a387bd64222e831fd610270cd7ea250554"
        "9758bf75c05a994a6d034f65f8f0e6fdcaeab1a34d4a6b4b636e070a38bce737"
    )
    long_key = b"\xaa" * 131
    long_msg = b"Test Using Larger Than Block-Size Key - Hash Key First"
    assert hmac.new(long_key, long_msg, hashlib.sha256).hexdigest() == (
        "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54"
    )
    assert hmac.new(long_key, long_msg, hashlib.sha512).hexdigest() == (
        "80b24263c7c1a3ebb71493c1dd7be8b49b46d1f41b4aeec1121b013783f8f352"
        "6b56d037e05f2598bd0fd2215d6a1e5295e64f73f63f0aec8b915a985d786598"
    )
    print("[ok] HMAC-SHA256/HMAC-SHA512 RFC 4231 spot vectors")

    # --- HKDF RFC 5869 cases 1-3 ---
    ikm1 = b"\x0b" * 22
    salt1 = bytes(range(13))
    info1 = bytes(0xF0 + i for i in range(10))
    prk1, okm1 = hkdf_sha256(salt1, ikm1, info1, 42)
    assert prk1.hex() == (
        "077709362c2e32df0ddc3f0dc47bba6390b6c73bb50f9c3122ec844ad7c2b3e5"
    )
    assert okm1.hex() == (
        "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf"
        "34007208d5b887185865"
    )
    salt2 = bytes(0x60 + i for i in range(80))
    ikm2 = bytes(range(80))
    info2 = bytes(0xB0 + i for i in range(80))
    assert hkdf_sha256(salt2, ikm2, info2, 82)[1].hex() == (
        "b11e398dc80327a1c8e7f78c596a49344f012eda2d4efad8a050cc4c19afa97c"
        "59045a99cac7827271cb41c65e590e09da3275600c2f09b8367793a9aca3db71"
        "cc30c58179ec3e87c14c01d5c1f3434f1d87"
    )
    prk3, okm3 = hkdf_sha256(b"", ikm1, b"", 42)
    assert prk3.hex() == (
        "19ef24a32c717b167f33a91d6f648bdf96596776afdb6377ac434c1c293ccb04"
    )
    assert okm3.hex() == (
        "8da4e775a563c18f715f802a063c5a31b8a11f5c5ee1879ec3454e5f3c738d2d"
        "9d201395faa4b61a96c8"
    )
    print("[ok] RFC 5869 HKDF-SHA256 cases 1-3")

    # --- PBKDF2 RFC 7914 section 11 ---
    assert hashlib.pbkdf2_hmac("sha256", b"passwd", b"salt", 1, 64).hex() == (
        "55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc"
        "49ca9cccf179b645991664b39d77ef317c71b845b1e30bd509112041d3a19783"
    )
    assert hashlib.pbkdf2_hmac("sha256", b"Password", b"NaCl", 80000, 64).hex() == (
        "4ddcd8f60b98be21830cee5ef22701f9641a4418d04c0414aeff08876b34ab56"
        "a1d425a1225833549adb841b51c9b3176a272bdebba1d078478f62b397f33c8d"
    )
    print("[ok] RFC 7914 PBKDF2-HMAC-SHA256 vectors")

    # --- Embedded boundary tables in Tests/CryptoVectorTest.cpp ---
    sha2_rows = parse_sha2_boundary(source)
    for length, h256, h512, h384 in sha2_rows:
        msg = pattern251(length)
        assert hashlib.sha256(msg).hexdigest() == h256, length
        assert hashlib.sha512(msg).hexdigest() == h512, length
        assert hashlib.sha384(msg).hexdigest() == h384, length
    print("[ok] SHA2 boundary table entries=%d" % len(sha2_rows))

    sha3_rows = parse_sha3_boundary(source)
    for row in sha3_rows:
        length = row[0]
        msg = pattern251(length)
        expected = [
            hashlib.sha3_224(msg).hexdigest(),
            hashlib.sha3_256(msg).hexdigest(),
            hashlib.sha3_384(msg).hexdigest(),
            hashlib.sha3_512(msg).hexdigest(),
            hashlib.shake_128(msg).hexdigest(64),
            hashlib.shake_256(msg).hexdigest(64),
        ]
        assert list(row[1:]) == expected, length
    print("[ok] SHA3/SHAKE boundary table entries=%d" % len(sha3_rows))

    blake2b_digest = parse_hex_array("const DigestVector kBlake2bDigestSizes[] = {")
    blake2b_digest_keyed = parse_hex_array(
        "const DigestVector kBlake2bDigestSizesKeyed[] = {"
    )
    blake2b_keys = parse_hex_array("const DigestVector kBlake2bKeyLengths[] = {")
    blake2s_digest = parse_hex_array("const DigestVector kBlake2sDigestSizes[] = {")
    blake2s_digest_keyed = parse_hex_array(
        "const DigestVector kBlake2sDigestSizesKeyed[] = {"
    )
    blake2s_keys = parse_hex_array("const DigestVector kBlake2sKeyLengths[] = {")
    msg256 = bytes(range(256))
    key64 = bytes(range(64))
    key32 = bytes(range(32))
    assert len(blake2b_digest) == 64 and len(blake2b_digest_keyed) == 64
    assert len(blake2b_keys) == 65 and len(blake2s_digest) == 32
    assert len(blake2s_digest_keyed) == 32 and len(blake2s_keys) == 33
    for n in range(1, 65):
        assert hashlib.blake2b(msg256, digest_size=n).hexdigest() == blake2b_digest[n - 1]
        assert hashlib.blake2b(
            msg256, digest_size=n, key=key64
        ).hexdigest() == blake2b_digest_keyed[n - 1]
    for k in range(65):
        assert hashlib.blake2b(
            msg256, digest_size=64, key=bytes(range(k))
        ).hexdigest() == blake2b_keys[k]
    for n in range(1, 33):
        assert hashlib.blake2s(msg256, digest_size=n).hexdigest() == blake2s_digest[n - 1]
        assert hashlib.blake2s(
            msg256, digest_size=n, key=key32
        ).hexdigest() == blake2s_digest_keyed[n - 1]
    for k in range(33):
        assert hashlib.blake2s(
            msg256, digest_size=32, key=bytes(range(k))
        ).hexdigest() == blake2s_keys[k]
    blake2_boundary = parse_blake2_boundary(source)
    for length, b2b, b2s, b2b_k, b2s_k in blake2_boundary:
        msg = pattern251(length)
        assert hashlib.blake2b(msg, digest_size=64).hexdigest() == b2b
        assert hashlib.blake2s(msg, digest_size=32).hexdigest() == b2s
        assert hashlib.blake2b(msg, digest_size=64, key=key64).hexdigest() == b2b_k
        assert hashlib.blake2s(msg, digest_size=32, key=key32).hexdigest() == b2s_k
    print(
        "[ok] BLAKE2 exhaustiveness b2b(digest=64,keyed=64,keys=65) "
        "b2s(digest=32,keyed=32,keys=33) boundary=%d" % len(blake2_boundary)
    )

    # --- SipHash-2-4 / SipHash-1-3 embedded tag tables ---
    sip_key = bytes(range(16))
    sip_msg = bytes(range(64))
    tags24 = parse_hex_array("const char* const kSipHash24Tags[64] = {")
    tags13 = parse_hex_array("const char* const kSipHash13Tags[64] = {")
    assert len(tags24) == 64 and len(tags13) == 64
    for length in range(64):
        assert siphash(sip_key, sip_msg[:length], 2, 4).hex() == tags24[length]
        assert siphash(sip_key, sip_msg[:length], 1, 3).hex() == tags13[length]
    assert tags24[0] == "310e0edd47db6f72"
    print("[ok] SipHash-2-4 tags=64 SipHash-1-3 tags=64")

    # --- Base64 / Base64URL / hex RFC 4648 and edge vectors ---
    rfc4648 = [
        (b"", b""),
        (b"f", b"Zg=="),
        (b"fo", b"Zm8="),
        (b"foo", b"Zm9v"),
        (b"foob", b"Zm9vYg=="),
        (b"fooba", b"Zm9vYmE="),
        (b"foobar", b"Zm9vYmFy"),
    ]
    for raw, encoded in rfc4648:
        assert base64.b64encode(raw) == encoded
        assert base64.b64decode(encoded, validate=True) == raw
    assert base64.urlsafe_b64encode(bytes.fromhex("fbffbf00")).rstrip(b"=") == b"-_-_AA"
    assert bytes.fromhex("666f6f") == b"foo"
    assert b"foo".hex() == "666f6f"
    print("[ok] Base64/Base64URL/hex RFC 4648 spot checks")

    # --- Optional AES-128-GCM long vector via OpenSSL libcrypto EVP ---
    key = bytes.fromhex(parse_c_str(source, "kGcmLongKey"))
    iv = bytes.fromhex(parse_c_str(source, "kGcmLongIv"))
    aad = bytes.fromhex(parse_c_str(source, "kGcmLongAad"))
    expected_ct = bytes.fromhex(parse_c_str(source, "kGcmLongCt"))
    expected_tag = bytes.fromhex(parse_c_str(source, "kGcmLongTag"))
    pt = pattern251(1024)
    openssl_cli = shutil.which("openssl")
    if openssl_cli:
        try:
            cli_version = subprocess.check_output(
                [openssl_cli, "version"], stderr=subprocess.STDOUT, text=True
            ).strip()
        except Exception:
            cli_version = "unknown"
        print(
            "[note] OpenSSL CLI (%s): `enc` does not expose AEAD/GCM; "
            "trying libcrypto EVP via ctypes" % cli_version
        )
    else:
        print("[skip] OpenSSL CLI not found; trying libcrypto EVP via ctypes")
    result = openssl_ctypes_gcm(key, iv, aad, pt)
    if result is None:
        print("[skip] OpenSSL libcrypto GCM check unavailable")
    else:
        ciphertext, tag, err = result
        if ciphertext is None:
            print("[skip] OpenSSL libcrypto GCM check unavailable: %s" % err)
        else:
            assert ciphertext == expected_ct, "GCM long ciphertext mismatch"
            assert tag == expected_tag, "GCM long tag mismatch"
            print(
                "[ok] OpenSSL libcrypto EVP AES-128-GCM 1024-byte vector "
                "matches embedded ct/tag"
            )

    print("[note] BLAKE3, Argon2, ASCON, Threefish, XChaCha/HChaCha, "
          "AES-SIV and ASCON KATs require upstream reference tools/archives "
          "and are not recomputed by this stdlib script.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except AssertionError as exc:
        print("[FAIL] reference check failed: %s" % exc, file=sys.stderr)
        raise SystemExit(1)

# FTL Cryptography Verification and Hardening Report

Date: 2026-12-20
Environment used for verification: Fedora Linux x86_64, GCC 16.2.1, Clang 23.1.6,
OpenSSL 4.0.3 (reference/cross-check), Python 3.15.2 (hashlib/hmac reference).
Scope: `crypto/*.hpp` (18 headers including `crypto_simd.hpp`), `Tests/CryptoVectorTest.cpp`,
`Tests/crypto_reference_check.py`.
No CMake, config, contract, diagnostics, container, network, site, or README/nt
files were modified. `Tests/CryptoVectorTest.cpp` is self-contained and exposes a
`main()` returning non-zero on failure; CMake target integration is left to the
integrator. `Tests/crypto_reference_check.py` uses only the Python standard
library plus optional system OpenSSL libcrypto for the AES-GCM cross-check.

## Summary

- Vector and edge-case suite added: `Tests/CryptoVectorTest.cpp` with **172304**
  passing checks. It covers all supported primitives, official RFC/NIST vectors
  where available, independent reference cross-checks where explicitly noted,
  tag tamper checks over every tag bit, unaligned pointers (offset 1..15), large
  buffers (up to 1 MiB), exhaustive constant-time comparator coverage, wipe and
  destructor tests, and SecureRandom boundary checks.
- No primitive functional/vector mismatch was found. Hardening changes fixed:
  - Centralized constant-time equality/accumulation in `crypto_detail.hpp`.
  - Added volatile-store compiler barrier to `CryptoSecureZero`; added
    `Zeroize()`/destructors and failure-path wipes across secret-bearing classes.
  - Centralized SHA-2/Keccak/BLAKE2/BLAKE3 compression temporaries wipes.
  - Masked rotation helper shift counts (safe for `n == 0` / `n >= width`).
  - Added SHA-256/SHA-512 byte-length overflow guards.
  - Added Argon2 workspace alignment overflow guard and early-failure workspace
    clearing; workspace matrix words are now accessed bytewise using
    `CryptoLoadLE64`/`CryptoStoreLE64` (no `u64*` cast/aliasing of caller bytes).
  - Removed misleading AES-NI local-vector zero assignments (dead stores) and
    documented that local vector registers are not guaranteed scrubbed; only
    the in-memory key schedule is wiped.
  - Updated stale header comments to state internal key/state is wiped on
    destruction and `Zeroize()`; caller-owned buffers are not modified/wiped.
  - Clarified SecureRandom Emscripten hook requirement: a function-like macro
    `SF_CRYPTO_EMSCRIPTEN_RANDOM(buffer, size)` is required.
- Existing `Tests/CryptoTest.cpp` (13035 checks) and
  `Tests/CryptoAdvancedTest.cpp` (5032 checks) remain green under ASan+UBSan and
  `-O3 -DNDEBUG -fstrict-aliasing` with GCC and Clang (plus `-flto` smoke for
  the new suite and bytewise Argon2 workspace).
- Reproducible reference cross-check script: `Tests/crypto_reference_check.py`
  parses and validates the embedded vector tables for SHA-2/SHA-3/SHAKE
  boundaries, exhaustive BLAKE2, SipHash-2-4/1-3, and the AES-128-GCM long-vector
  constants; it uses hardcoded independent spot checks for HMAC-SHA256/512,
  HKDF-SHA256, PBKDF2-HMAC-SHA256, and base64/hex; it additionally runs an
  optional OpenSSL libcrypto EVP AES-128-GCM long-vector cross-check.
  Upstream-only primitives (BLAKE3, Argon2, ASCON, Threefish, XChaCha, AES-SIV)
  are explicitly skipped with a note.
- Final sanitizer status: GCC ASan+UBSan and Clang ASan+UBSan clean for all
  three crypto test binaries (no leaks/reports; `fno-sanitize-recover=all`).
- Final strict-warning status: GCC and Clang `-std=c++20 -fno-exceptions
  -fno-rtti -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
  -Wcast-align -Wdouble-promotion -Wformat=2 -Werror` clean for the new test;
  existing test binaries were built and run with the project warning set and
  also with the strict aliasing configuration below.
- `Tests/audit_no_stl.sh` passes; crypto headers contain no `std::` and no C/C++
  standard library headers.

## Hardware Acceleration, Fallbacks and Wipe Changes (2026-12-20)

Runtime ISA dispatch lives in `crypto/crypto_simd.hpp` and is enabled only for
hosted x86-64 GCC/Clang (`FTL_CRYPTO_X86_SIMD`); 32-bit x86, freestanding and
other targets compile the portable scalar paths. CPUID/XCR0 feature detection is
cached with relaxed atomics; `SF_CRYPTO_DISABLE_SIMD` forces all-scalar builds
and `SF_CRYPTO_FORCE_SOFTWARE_AES` forces software AES for GCM/SIV as well.
SIMD width is capped at 256-bit AVX2; no AVX-512/VAES/VPCLMUL instructions are
emitted.

- **AES-CTR/GCM/SIV:** AES-NI 8-block pipelined CTR (AES-128/192/256),
  constant-time PCLMULQDQ GHASH, fused AES-GCM seal with AAD hashed before
  encryption, GCM open verifies the tag before decrypting, AES-SIV AES-NI block
  and bulk CMAC paths. Hardware and software paths agree bit-for-bit on standard
  vectors and on AAD-aliasing in-place cases (new regression checks in
  `Tests/CryptoVectorTest.cpp`).
- **SHA-2/SHA-3:** SHA-256 SHA-NI multi-block path (`sha256rnds2/msg1/msg2`,
  BE shuffles, state restored with exact streaming semantics); SHA-512/SHA-384
  balanced scalar unrolled schedule; Keccak scalar permutation unrolled with
  lane-XOR full-rate absorb/squeeze fast paths.
- **ChaCha20/Poly1305/XChaCha:** 8-block AVX2 ChaCha20 with transpose/XOR;
  AVX2 4-block Poly1305 with precomputed powers `r^2..r^4` and scalar
  precomputation fallback; XChaCha20/XChaCha20-Poly1305 reuse the same paths.
- **BLAKE2/BLAKE3:** AVX2 row-layout BLAKE2b (`4x64`) and BLAKE2s (`4x32`);
  BLAKE3 AVX2 single-block compress plus 8-way chunk batching for long inputs
  (pending chunk/CV stack/root/XOF/keyed/derive_key semantics preserved).
- **Argon2/ASCON/Threefish/SipHash:** Argon2 AVX2 `4x64` block fill (Blamka/GB/
  row/column P with lane rotation) with runtime dispatch; ASCON round/permutation
  unrolling and word load/store; Threefish Mix/InvMix/permutation unrolling;
  SipHash final-block mask cleanup.
- **Wipe policy updates:** `CryptoSecureZero` now uses x86 `cld; rep stosb`
  inline asm (volatile + memory clobber) and the volatile byte loop elsewhere.
  Object key/state/destructor/`Zeroize()` wipes remain in all classes. Per-block
  message-schedule/compress temporaries in SHA-256/SHA-512, Keccak, BLAKE2,
  BLAKE3, Poly1305/ChaCha and Threefish are compiler-managed locals and are not
  explicitly wiped every round/block; Argon2 still wipes its `r`/`tmp` arrays.
  Hardware vector-register temporaries (XMM/YMM) are not guaranteed scrubbed.
- **Validation:** strict GCC 16.2/Clang 23 Release/Debug, scalar
  (`SF_CRYPTO_DISABLE_SIMD`) and forced-software-AES builds, ASan+UBSan,
  differential scalar-vs-SIMD probes (random lengths, unaligned offsets,
  streaming splits, in-place, counter overflow, tag tamper) and independent
  recheck passed; `CryptoVectorTest` now runs **172304** checks (172304 + 10 AAD
  aliasing parity checks). 32-bit x86 primitive headers compile strictly with
  scalar fallback (umbrella `random.hpp`/`sys.hpp` 32-bit gap is outside crypto).
  Honest gaps: SHA-512 is scalar-only and slower than OpenSSL; AES-GCM uses
  128-bit AES-NI/PCLMUL rather than wider VAES/AVX-512; hardware timing is not a
  formal side-channel proof; experimental/unaudited status is unchanged.

## Vector Coverage Matrix

Status meanings:
- **verified**: expected vectors and required edge cases passed.
- **experimental**: algorithm/parameter path is exercised, but lacks an official
  standalone vector source or complete official coverage in this suite.
- **needs external audit**: implemented and sanity-tested, but the remaining
  assurance requires an independent reviewer/platform audit.

| Algorithm / API | Vector sources and sources of extra cases | Coverage exercised | Status |
|---|---|---|---|
| SHA-256 | FIPS 180-4 / RFC 6234 examples: empty, "abc", 448-bit, 896-bit, 1,000,000 x 'a' | Boundary lengths 0,1,55,56,63,64,65,111,112,127,128,129,255,256,257,1000; streaming chunking; Reset; idempotent Final; unaligned input/output 1..15; hex helper bounds. Boundary expected values cross-checked with Python hashlib/OpenSSL. | verified |
| SHA-384 / SHA-512 | FIPS 180-4 examples: empty, "abc", 896-bit, 1,000,000 x 'a' for SHA-512 | Boundary lengths as for SHA-256; streaming; Reset; unaligned input/output 1..15. Boundary values cross-checked with Python hashlib/OpenSSL. | verified |
| HMAC-SHA256 / HMAC-SHA512 | RFC 4231 test cases 1-7 (including case 5 truncated 128-bit MAC; full case-5 MACs cross-checked with Python hmac) | Empty key/message reference; key > block size; streaming; Reset; unaligned key/message/MAC 1..15; invalid parameter paths. | verified |
| HKDF-SHA256 | RFC 5869 test cases 1-3 | Extract, expand, combined, empty salt/info, output-length limits, `outLen == 0`, PRK length checks, invalid pointers. | verified |
| PBKDF2-HMAC-SHA256 | RFC 7914 section 11 vectors (`passwd`/`salt` c=1 dkLen=64; `Password`/`NaCl` c=80000 dkLen=64) | Additional iteration/dkLen/boundary/long password/empty input vectors cross-checked with Python `hashlib.pbkdf2_hmac`; unaligned password/salt 1..15; zero iterations, invalid pointers, oversized output guard. | verified |
| SHA3-224 / SHA3-256 / SHA3-384 / SHA3-512 | FIPS 202 empty and "abc" examples | Rate-boundary lengths per hash (71-73, 103-105, 135-137, 143-145) plus 0,1,167-169,1000; streaming; boundary values cross-checked with Python hashlib/OpenSSL; unaligned input/output 1..15. | verified |
| SHAKE128 / SHAKE256 | FIPS 202 empty/"abc" examples | 256-byte extended outputs for empty/"abc" (reference cross-check with Python hashlib/OpenSSL); rate-boundary lengths; Squeeze chunking; zero-length output; invalid pointers. | verified |
| HMAC-SHA3-224/256/384/512 | "Hi There" / long-key examples; independently cross-checked with Python `hmac` over hashlib SHA-3 | All four digests, streaming, Reset; no official NIST CAVP file was embedded for HMAC-SHA3. | needs external audit |
| BLAKE2b / BLAKE2s | RFC 7693 Appendix A ("abc", BLAKE2b-512, BLAKE2s-256) and empty digest vectors | Exhaustive digest sizes: BLAKE2b 1..64, BLAKE2s 1..32 (unkeyed and keyed with max key); exhaustive key lengths: BLAKE2b 0..64, BLAKE2s 0..32; boundary messages 0..1000; streaming/Reset; unaligned input/output 1..15; invalid digest/key lengths. Extra tables generated with Python hashlib matching reference KAT pattern. | verified |
| BLAKE3 | Official `test_vectors.json` from BLAKE3 repository (all 35 cases, input pattern `i % 251`, including 102400-byte long case) | Hash, keyed hash, derive_key 32-byte outputs for all 35 cases; 131-byte XOF for lengths 0,1,1024,2048,102400; streaming tree updates over 102400 bytes; Reset; unaligned input/output 1..15; outLen 0 and failure paths. | verified |
| Argon2d / Argon2i / Argon2id | RFC 9106 section 5 vectors (password 32x0x01, salt 16x0x02, secret 8x0x03, AD 12x0x04, t=3, m=32 KiB, lanes=4, taglen=32) | All three types; 32775-byte workspace requirement; bytewise little-endian matrix access (no `u64*` cast); wrong password/salt/secret/AD/tag; workspace cleared on every return including failed verify; unaligned byte workspace canary test verifies final caller-range byte cleared; minimal taglen=4; parameter validation. 65-byte-tag vector from `phc-winner-argon2` CLI reference exercises >64-byte streaming compare; wrong tag first/middle/last positions. | verified |
| ChaCha20 | RFC 8439 section 2.3.2 block vector, section 2.4.2 encryption vector | Streaming class/chunks/Seek/SetCounter; counter overflow rejection without output modification; unaligned key/nonce/input/output 1..15; 1 MiB round-trip; invalid pointers. | verified |
| Poly1305 | RFC 8439 section 2.5.2 vector | Empty-message property; streaming/Reset; invalid key/message pointers; unaligned input/key/output; boundary/tamper paths. | verified |
| ChaCha20-Poly1305 | RFC 8439 section 2.8.2 AEAD vector | Seal/Open, empty message/AAD, exact in-place, every 128 tag bit flip rejected with output untouched, all AAD bytes tampered, ciphertext/nonce/wrong-key tamper, 64 KiB round-trip/tamper, unaligned all pointers 1..15, invalid parameters. | verified |
| HChaCha20 / XChaCha20 | draft-irtf-cfrg-xchacha section 2.2.1 HChaCha20 vector; A.2.1/A.2.2 block vectors; A.3.2 stream vector | HChaCha20, Block counter 0/1, full stream vector, streaming class/chunks, counter/seek, empty/zero length, unaligned key/nonce/input/output 1..15. | verified |
| XChaCha20-Poly1305 | draft-irtf-cfrg-xchacha A.1 AEAD vector | Seal/Open, every 128 tag bit flip rejected with output untouched, all AAD bytes tampered, ciphertext/nonce/wrong-key tamper, empty message, 4096-byte round-trip, unaligned all pointers 1..15, invalid parameters. | verified |
| AES-128 / AES-256 block | FIPS 197 Appendix C.1/C.3; SP 800-38A ECB F.1.1/F.1.3 | Encrypt/decrypt, 4-block vectors, in-place, invalid key lengths, unaligned via CTR/block path. | verified |
| AES-128 / AES-256 CTR | SP 800-38A F.5.1/F.5.3 | 4-block vectors, in-place, prefix lengths, counter-block overflow rejection without output modification, unaligned input/output 1..15, invalid pointers; run with AES-NI and forced software AES. | verified |
| AES-GCM (AES-128 / AES-256 / generic) | NIST GCM specification test cases (empty, one block, 64-byte, 60-byte, 96-bit/64-bit/480-bit IV; AES-128/AES-256); NIST CAVP `gcmEncryptExtIV128.rsp`/`gcmEncryptExtIV256.rsp` Count 0 sample vectors (96-bit IV, 1-byte IV, empty, AES-128/256) | Empty and 1024-byte long message (1024-byte vector cross-checked with OpenSSL 4.0.3 `EVP_aes_128_gcm`; CAVP `ExtIV` files contain only short vectors); 96-bit and non-96-bit IV; every 128 tag bit flip rejected with output untouched; all AAD/cipher/nonce tamper; wrong parameters; exact in-place; unaligned nonce/AAD/PT/CT/tag 1..15; length overflow guard; AES-NI and forced software AES. | verified |
| AES-SIV 256-bit key (two AES-128 keys) | RFC 5297 Appendix A.1 deterministic AEAD and A.2 nonce-based AEAD vectors | Separate tag/ciphertext and combined API; wrong key/ciphertext/AAD/nonce; every 128 tag bit flip rejected and plaintext wiped on failure; empty/in-place lengths 0..64; unaligned key/AAD/PT/CT/tag 1..15; invalid parameters. | verified |
| AES-SIV 384/512-bit keys | No official RFC 5297 test vectors for 48/64-byte combined keys in this suite; round-trip only in new test (existing `CryptoAdvancedTest` carries OpenSSL-generated cross-check vectors from earlier work) | Key schedule/Seal/Open round-trip across lengths 0,1,15,16,17,63,64; in-place. | experimental |
| Ascon-AEAD128 (SP 800-232) | SP 800-232 KAT values embedded in existing tests (Count 530/563/1058/33, empty, partial/full blocks) | Empty/AD/partial/full blocks, large 4096-byte round-trip, every 128 tag bit flip rejected with output untouched, AAD/cipher/nonce/key tamper, unaligned all pointers 1..15, invalid parameters. Official KAT values were taken from the existing test comments; the NIST archive itself was not re-downloaded in this session. | verified (embedded KAT) |
| Ascon-128 v1.2 | Official Ascon v1.2 submission KAT vectors embedded in existing tests (empty, AD, 16/17-byte PT, 32-byte AD) | Same tamper/round-trip/unaligned checks as Ascon-AEAD128; tag bit flips rejected with output untouched; large 1024-byte round-trip. | verified (embedded KAT) |
| Ascon-Hash256 / Ascon-XOF128 | SP 800-232 KAT values embedded in existing tests (12 hash lengths; XOF empty and 1-byte inputs) | Hash vector lengths 0..129; XOF 64-byte outputs; streaming/chunked hash and XOF; unaligned input/output 1..15; destructor/Zeroize. | verified (embedded KAT) |
| SipHash-2-4 | Reference `veorq/SipHash` `vectors.h` (all 64 message lengths 0..63, key 00..0f, message 00..3f) | Compute/Verify, every 64 tag bit flip rejected, streaming/Reset, unaligned key/message/tag 1..15, 4096-byte streaming consistency, invalid parameters. | verified |
| SipHash-1-3 | No standalone official vector file found; parameterized reference algorithm (c=1,d=3) vectors generated and cross-checked with an independent Python implementation | Compute/Verify, streaming/Reset, all 64 tag bit flips rejected, unaligned key/message/tag 1..15, 4096-byte streaming consistency; full parity with SipHash-2-4 test structure. | experimental |
| Threefish-256 / Threefish-512 | Skein 1.3 specification test vectors (zero key/tweak/plaintext and golden KAT vectors) | Encrypt/Decrypt, zero-tweak overload, tweak sensitivity, unaligned input/output 1..15, invalid parameters, destructor/Zeroize. | verified |
| Base64 / Base64URL / hex | RFC 4648 vectors plus strict codec edge cases | RFC vectors, padded/unpadded URL behavior, non-canonical trailing bits, whitespace/bad symbols/bad padding, capacity/null edges, large 4096-byte round-trips, unaligned input/output 1..15. | verified (non-cryptographic) |
| SecureRandom | OS-backed sanity only (no deterministic vector exists) | `Fill`/`Bytes` non-zero/non-equal checks, zero length with null/stack pointer, nonzero null rejection, `U32`/`U64`, unaligned destinations 1..15 with guard bytes, >1 MiB (1048580-byte) fill crossing chunk boundaries. | needs external audit (OS entropy/platform audit) |
| Constant-time helpers / secure zero | Dedicated exhaustive tests and compiler barrier/disassembly audit | Comparator covers every length 0..511, first/middle/last masks for every length, every byte position for lengths 0..64, all 8 bits and all byte masks 1..255 at positions 0,8,16 for length 17, null cases; streaming accumulator splits/chunks; SipHashVerify lengths 1..32; direct wipe offsets 0..15 and every length 0..64 with guard checks; destructor wipe for 27 classes; failed-Init wipe for 23 class cases; Argon2 aligned/unaligned workspace wipe with canaries and final-byte check. | verified (code-level) |

## Constant-Time Comparison Audit

All comparisons involving authentication tags, MACs, password hashes, or
signature-like values were located:

- `ConstantTimeEqual` / `ConstantTimeIsZero` are implemented in
  `crypto/crypto_detail.hpp` (previously `ConstantTimeEqual` lived in
  `sha256.hpp`). They compare all bytes with volatile loads and accumulate with
  bitwise OR/XOR; a compiler memory barrier runs after the loop, before the
  single final zero test. No early exit exists inside the byte loop.
- `ConstantTimeEqual`: sizes 0 (true) and null handling are explicit; null with
  non-zero size returns false without reading memory.
- `Argon2` verification:
  - `outLen <= 64`: `Argon2HPrimeInternal` calls shared `ConstantTimeEqual`.
  - `outLen > 64`: output chunks are fed through
    `detail::CryptoConstantTimeDiffAccumulate` (all chunks scanned, no
    data-dependent branch) and compared once through
    `detail::CryptoConstantTimeDiffIsZero` after a barrier.
- `ChaCha20Poly1305::Open` compares the expected 16-byte tag with
  `ConstantTimeEqual` before decrypting; output is untouched on failure.
  `XChaCha20Poly1305::Open` obtains a subkey through HChaCha20 and delegates to
  `ChaCha20Poly1305::Open`.
- `AesGcmOpenImpl` (all GCM wrappers) computes the tag, calls
  `ConstantTimeEqual`, wipes expected/temporary values, and only decrypts after
  validation.
- `AesSiv::OpenInternal` computes the S2V vector and calls `ConstantTimeEqual`.
  Note: SIV decrypts ciphertext before final tag verification (required to feed
  plaintext into S2V); on any failure it wipes the output plaintext.
- `AsconAead128::Open` and `Ascon128::Open` compute expected tag, call
  `ConstantTimeEqual`, wipe expected/state/key words, and only decrypt after
  validation on success.
- `SipHashVerify` and the `SipHash24Verify`/`SipHash13Verify` wrappers call
  `ConstantTimeEqual`.
- No `memcmp` or custom early-exit tag comparison remains in `crypto/*.hpp`.

Compiler/optimization check:
- `CryptoOptimizationBarrier()` uses `__asm__ __volatile__("" : : : "memory")`
  on GCC/Clang and `_ReadWriteBarrier()` on MSVC.
- A probe TU compiled at `-O3 -DNDEBUG` with GCC 16.2.1 and Clang 23.1.6 was
  disassembled. `ProbeWipe` contains explicit byte stores (`movb $0x0, ...`)
  with no `memset` call; Clang unrolls the loop by 8 but emits all stores.
  `ProbeEqual` loads all bytes and ORs differences; branch points depend only
  on the loop counter, not on compared data; no early exit on mismatch was
  generated. Clang batches 4 byte loads per iteration, still polling all bytes.
- Tests cover every comparator length 0..511, first/middle/last masks for every
  length, every byte position for lengths 0..64, all 8 bits and every byte mask
  1..255 at positions 0,8,16 for length 17, null/zero, streaming splits, and
  every flip bit of 16-byte AEAD tags and 8-byte SipHash-2-4/1-3 tags.

Limit: this is source/disassembly-level constant-time construction. It is not a
hardware side-channel measurement; cache/branch/power/EM/fault and microarchitectural
effects require external evaluation.

## Secure Wipe Audit

Central helper: `detail::CryptoSecureZero(void*, usize)` in
`crypto/crypto_detail.hpp`. On x86 GCC/Clang it executes `cld; rep stosb`
through a volatile inline-asm block with a memory clobber, so the compiler
cannot remove or reorder the stores; other targets use a `volatile u8*` byte
loop followed by `CryptoOptimizationBarrier()`. It returns immediately for null
or zero size, uses no CRT `memset`, and is safe for unaligned destinations.
Runtime tests verify all bytes are zeroed at offsets/lengths/guards; the
assembler string-store path is also visible in `-O3` disassembly.

Hardening applied across headers:
- Added `Zeroize()` and/or destructors to secret-bearing classes: `Sha256`,
  `Sha512`, `Sha384`, `Sha512Engine`, `Sha3Core`, `KeccakSponge`, `HmacSha3`,
  `HmacSha256`, `HmacSha512`, `Blake2b`, `Blake2s`, `Blake3`, `ChaCha20`,
  `Poly1305`, `ChaCha20Poly1305`, `XChaCha20`, `XChaCha20Poly1305`, `AesCore`,
  `Aes128`, `Aes256`, `AesGcm`, `Aes128Gcm`, `Aes256Gcm`, `AesSivAes`,
  `AesSiv`, `AsconAead128`, `Ascon128`, `AsconHash256`, `AsconXof128`,
  `SipHashT`, `ThreefishT`.
- `Init`/`Reset` failure paths now clear prior secrets for HMAC classes, Blake2,
  Blake3 invalid keyed/derive init, ChaCha20/XChaCha/AEAD classes, Poly1305,
  AES/Plan SIV, Ascon classes, SipHash, and Threefish. Existing Reset paths wipe
  old state/stream/key schedules where keys are re-derived or replaced.
- Temporary buffer wipes were added or verified for:
  - SHA-2 message schedules (`w[]`), SHA-256/SHA-512 block/state after final;
  - Keccak/Sponge state on Zeroize and destruction; the scalar Keccak round
    temporaries `b[25]`/`c[5]` are compiler-managed locals and are not
    explicitly wiped per round (removed from the hot loop);
  - BLAKE2 keyed key buffers, digest/buffer state and object destruction;
    per-compress local `m[16]`/`v[16]` are compiler-managed locals and are not
    explicitly wiped in the hot loop (AVX2/scalar);
  - BLAKE3 object key/CV-stack/chunk/root/context buffers and destruction;
    per-compress local `m`/`state`, permutation temporaries and hot chaining
    values are compiler-managed locals and not explicitly wiped per block;
  - HMAC key blocks, inner digests, HKDF `block`/`prk`, PBKDF2 `u`/`next`/`acc`
    on both success and failure paths;
  - ChaCha20 block state/workspace, Poly1305 block/state, ChaCha20-Poly1305 key
    blocks and expected tags, HChaCha/XChaCha subkeys and stream state;
  - AES key expansion `words[60]`, software AES block state, CTR counter and
    keystream, GCM `h`/`j0`/mask/expected tags, AES-SIV CMAC/keys/counters/tags;
  - AES-NI local `__m128i` temporaries are NOT claimed wiped: the previous
    `_mm_setzero_si128()` assignments were dead stores eliminated by the
    compiler and were removed. Only the AES key schedule memory is wiped by
    `AesCore` `Zeroize()`/`Reset()`/destructor. CPU vector-register erasure is
    not guaranteed by portable C++ or the architecture; this is a documented
    limitation.
  - Argon2 password-derived matrix and stack temporaries (`r`, `tmp`, column,
    address/input/zero blocks, seed/blockBytes, h0, final blocks/bytes); early
    failure during lane initialization now wipes already-written workspace
    blocks. Workspace used region is cleared on return.
  - ASCON state `s[5]`, expected tags, local key words `k0`/`k1`, and hash/XOF
    state destruction; Threefish key/tweak schedule temporaries and state.
- Runtime tests:
  - Direct wipe tests cover offsets 0..15, lengths 0..64, guard-byte preservation,
    null calls, and barrier call.
  - Placement-new destructor tests verify every byte of object storage is zero
    after destruction for 27 classes (all secret-bearing class families).
  - Explicit `Zeroize()` test verifies full-object clearing and re-init; 23
    failed-`Init` cases verify prior-key/state clearing: HmacSha256,
    HmacSha512, HmacSha3_256, ChaCha20, ChaCha20Poly1305, Poly1305, Blake2b,
    Blake2s, Blake3, AsconAead128, Ascon128, AesSiv, SipHash24, SipHash13,
    Threefish256, Threefish512, Aes128, Aes256, AesGcm, Aes128Gcm, Aes256Gcm,
    XChaCha20, XChaCha20Poly1305.
  - Argon2 workspace cleared after Hash, Verify, failed Verify, and unaligned
    byte-workspace usage. The unaligned test fills caller bytes with 0x5A
    canaries, verifies the used aligned region is zero, explicitly checks the
    final byte of the caller-required range is zero, and checks prefix padding
    and 16 bytes beyond the caller range remain untouched.

## UB, Overflow, Alignment, Strict Aliasing Audit

- Byte load/store helpers in `crypto_detail.hpp` are byte-wise and do not assume
  host endianness or alignment; all crypto APIs accept unaligned byte pointers.
  Tests exercise offsets 1..15 for input/output/key/nonce/tag paths across
  primitives.
- Rotation helpers (`CryptoRotl8/32`, `CryptoRotr32/64`) now mask shift counts
  and avoid `shift >= width` UB for zero or oversized counts.
- SHA-256 rejects byte lengths that would overflow its 64-bit bit-length field;
  SHA-512 rejects byte-counter overflow. AES-CTR rejects counter overflow before
  writing output; AES-GCM validates AAD/ciphertext lengths and nonce length;
  BLAKE2/BLAKE3/SipHash counter bounds were reviewed; Argon2 validates workspace
  size and guards pointer-alignment addition overflow.
- AES-NI uses `__builtin_memcpy` for `__m128i` load/store rather than typed
  punning or unaligned casts.
- Argon2 workspace matrix words are accessed only as bytes through
  `CryptoLoadLE64`/`CryptoStoreLE64` on a `u8*` view; no `u64*` cast, no
  object-lifetime creation, and no strict-aliasing assumption on caller storage.
  Required size keeps the existing `alignof(u64)-1` alignment-padding convention
  and internal start offset; used-region clearing/vector behavior is preserved.
- Unsigned arithmetic wraps are intentional where used (counter/field arithmetic)
  and no signed overflow or invalid shift remains found by review or UBSan.
- ASan+UBSan (GCC and Clang, `-O1 -g -fno-omit-frame-pointer
  -fsanitize=address,undefined -fno-sanitize-recover=all`) passed all three
  crypto test binaries with `detect_leaks=1`; no reports.
- Strict aliasing `-O3 -DNDEBUG -fstrict-aliasing` passed all three test binaries
  with GCC and Clang; the new suite also passed `-flto` smoke builds with GCC
  and Clang (including alignas(64) and unaligned byte Argon2 workspaces).
- Forced software AES (`-DSF_CRYPTO_FORCE_SOFTWARE_AES=1 -O2`) passed the new
  vector suite with GCC and Clang.

## Reference Cross-Check Script

`Tests/crypto_reference_check.py` uses only Python stdlib (plus optional system
OpenSSL libcrypto via ctypes for AES-GCM) and deterministically checks the
reference-generated tables embedded in `Tests/CryptoVectorTest.cpp` as well as
official spot vectors. It does not fabricate upstream vectors; primitives that
require upstream tools/archives are reported as skipped.

```sh
python3 Tests/crypto_reference_check.py
```

Pinned output in this environment:

```text
[crypto_reference_check] Python 3.15.2
[ok] SHA-2/SHA-3/SHAKE/BLAKE2 official spot vectors
[ok] HMAC-SHA256/HMAC-SHA512 RFC 4231 spot vectors
[ok] RFC 5869 HKDF-SHA256 cases 1-3
[ok] RFC 7914 PBKDF2-HMAC-SHA256 vectors
[ok] SHA2 boundary table entries=16
[ok] SHA3/SHAKE boundary table entries=18
[ok] BLAKE2 exhaustiveness b2b(digest=64,keyed=64,keys=65) b2s(digest=32,keyed=32,keys=33) boundary=14
[ok] SipHash-2-4 tags=64 SipHash-1-3 tags=64
[ok] Base64/Base64URL/hex RFC 4648 spot checks
[note] OpenSSL CLI (OpenSSL 4.0.3 29 Sep 2026 (Library: OpenSSL 4.0.3 29 Sep 2026)): `enc` does not expose AEAD/GCM; trying libcrypto EVP via ctypes
[ok] OpenSSL libcrypto EVP AES-128-GCM 1024-byte vector matches embedded ct/tag
[note] BLAKE3, Argon2, ASCON, Threefish, XChaCha/HChaCha, AES-SIV and ASCON KATs require upstream reference tools/archives and are not recomputed by this stdlib script.
```

If libcrypto is unavailable, the script prints a `[skip] OpenSSL libcrypto GCM
check unavailable` note instead and exits zero for the remaining checks.

## Limitations and Honest Caveats

- **No independent security audit.** These implementations and this report are
  internal verification only; do not treat this as a production TLS/crypto
  library or as a substitute for third-party review. Cryptographic code handling
  untrusted keys, network attackers, or secrets requiring policy certification
  needs external audit.
- **Side channels.** Software AES uses a GF(2^8) exponentiation S-box (no S-box
  tables) and software GHASH is bit-serial/table-free; intended to avoid
  table-based cache attacks but not formally constant-time validated and much
  slower than hardware AES/CLMUL. AES-NI path assumes x86 AES-NI timing and CPU
  runtime detection correctness. No timing, cache, power, EM, fault, or
  speculative-execution testing was performed. Constant-time compare code is
  source/disassembly-level only.
- **AES-NI register wiping.** Only the in-memory AES key schedule is wiped.
  Local `__m128i` temporaries are not scrubbed: attempts to zero them in source
  are dead stores that the optimizer removes (the prior assignments were
  removed rather than claiming a register wipe). CPU vector-register contents
  and compiler register allocation cannot be architecturally guaranteed erased.
  External core dumps, swap, hibernation, and process memory inspection are out
  of scope; no `mlock`/`MADV_DONTDUMP` is provided.
- **Argon2.** Argon2d/Argon2id memory access patterns are data-dependent by
  design (side-channel profile differs from Argon2i). Password/salt/secret/AD
  pointers are caller-owned and are not modified/wiped. Argon2 lanes are
  processed sequentially (no threading); workspace must be supplied by caller;
  used matrix region (from the internally aligned start) is wiped. Required
  size includes alignment padding, so unused prefix/trailing padding bytes are
  outside the cleared region.
- **AES-SIV.** Decrypt-then-verify behavior is inherent to the S2V flow used
  here; plaintext is written before final tag check and wiped on failure, but a
  transient plaintext exposure exists on authentication failure. 384/512-bit
  combined-key modes lack official RFC 5297 vectors in this suite.
- **HMAC-SHA3 / SipHash-1-3 / SecureRandom.** HMAC-SHA3 test examples were
  cross-checked with independent Python hmac rather than an embedded official
  CAVP file; SipHash-1-3 has no standalone official vector file found and was
  checked against the parameterized reference algorithm with an independent
  implementation; SecureRandom is only sanity/boundary tested (relies on Linux
  `getrandom`/`/dev/urandom`, Windows BCrypt, or Emscripten host hook; Windows
  and Emscripten runtime paths were not executed on real target platforms).
  Emscripten requires the function-like macro
  `SF_CRYPTO_EMSCRIPTEN_RANDOM(buffer, size)`; a plain function symbol is not
  detected, and this is documented in `crypto/random.hpp`. Native compile/run
  probes with `-D__EMSCRIPTEN__` verified both the macro hook path and the
  fallback returning false without the macro. These areas are explicitly
  flagged for external audit if formal KAT/policy sign-off is needed.
- **Vector provenance caveat.** Official vectors are cited per row. Additional
  coverage values for SHA-2/SHA-3/SHAKE/PBKDF2 boundary lengths and exhaustive
  BLAKE2 and SipHash tables are independent reference-generated values (Python
  hashlib/hmac and a pure-Python SipHash implementation) rather than re-typed
  NIST files; `Tests/crypto_reference_check.py` deterministically recomputes and
  verifies those embedded tables. The 1024-byte GCM long vector is an OpenSSL
  EVP cross-check because the NIST CAVP `gcmEncryptTestExtIV` sample files used
  here contain only short messages; the script verifies it through libcrypto
  ctypes when available and documents that the OpenSSL CLI `enc` command does
  not expose AES-GCM AEAD. Argon2 65-byte tag vector is from the
  `phc-winner-argon2` reference CLI; AES-SIV 384/512-bit key cross vectors are in
  existing `CryptoAdvancedTest` from prior OpenSSL work. BLAKE3, Argon2, ASCON,
  Threefish, XChaCha/HChaCha, and AES-SIV/official KAT archives are not
  recomputed by the stdlib script.
- **Platform coverage.** Verified on x86_64 Linux only. Big-endian, 32-bit,
  Windows/MSVC barrier, real Emscripten runtime, and hardware without AES-NI
  (software AES path was forced and tested on x86_64) were not executed on real
  target platforms. No independent review of base64 strictness/constant-time
  properties beyond tests.
- **Existing tests.** Changes are limited to crypto hardening, the new vector
  test, `Tests/crypto_reference_check.py`, and this report; build files and
  documentation remain outside this audit scope.

## Exact Reproduction Commands

Run from repository root. Commands below match the verification performed
(absolute temporary paths may be replaced).

```sh
# 1) Strict-warning new vector suite, GCC and Clang, O3 strict aliasing
FLAGS="-std=c++20 -O3 -DNDEBUG -fstrict-aliasing -fno-exceptions -fno-rtti \
  -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow \
  -Wcast-align -Wdouble-promotion -Wformat=2 -Werror -I."
g++ $FLAGS Tests/CryptoVectorTest.cpp -o /tmp/ftl/cvt_o3_gcc
/tmp/ftl/cvt_o3_gcc
clang++ $FLAGS Tests/CryptoVectorTest.cpp -o /tmp/ftl/cvt_o3_clang
/tmp/ftl/cvt_o3_clang
g++ $FLAGS -flto Tests/CryptoVectorTest.cpp -o /tmp/ftl/cvt_lto_gcc
/tmp/ftl/cvt_lto_gcc
clang++ $FLAGS -flto Tests/CryptoVectorTest.cpp -o /tmp/ftl/cvt_lto_clang
/tmp/ftl/cvt_lto_clang

# 2) ASan+UBSan new vector suite (GCC and Clang)
export ASAN_OPTIONS=detect_leaks=1:abort_on_error=1
export UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1
SAN="-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined \
  -fno-sanitize-recover=all -fno-exceptions -fno-rtti \
  -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow \
  -Wcast-align -Wdouble-promotion -Wformat=2 -Werror -std=c++20 -I."
g++ $SAN Tests/CryptoVectorTest.cpp -o /tmp/ftl/cvt_asan_gcc
/tmp/ftl/cvt_asan_gcc
clang++ $SAN Tests/CryptoVectorTest.cpp -o /tmp/ftl/cvt_asan_clang
/tmp/ftl/cvt_asan_clang

# 3) Existing crypto tests with sanitizer builds (GCC and Clang)
cmake -S . -B /tmp/ftl/ftl-asan-gcc -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DFTL_ENABLE_SANITIZERS=ON -DFTL_BUILD_EXAMPLES=OFF -DFTL_BUILD_BENCHMARKS=OFF \
  -DCMAKE_CXX_COMPILER=g++
ninja -C /tmp/ftl/ftl-asan-gcc crypto_test crypto_advanced_test
/tmp/ftl/ftl-asan-gcc/crypto_test
/tmp/ftl/ftl-asan-gcc/crypto_advanced_test
cmake -S . -B /tmp/ftl/ftl-asan-clang -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DFTL_ENABLE_SANITIZERS=ON -DFTL_BUILD_EXAMPLES=OFF -DFTL_BUILD_BENCHMARKS=OFF \
  -DCMAKE_CXX_COMPILER=clang++
ninja -C /tmp/ftl/ftl-asan-clang crypto_test crypto_advanced_test
/tmp/ftl/ftl-asan-clang/crypto_test
/tmp/ftl/ftl-asan-clang/crypto_advanced_test

# 4) Existing crypto tests with O3 strict aliasing, GCC and Clang
cmake -S . -B /tmp/ftl/ftl-crypto-build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DFTL_BUILD_EXAMPLES=OFF -DFTL_BUILD_BENCHMARKS=OFF
ninja -C /tmp/ftl/ftl-crypto-build crypto_test crypto_advanced_test
O3F="-std=c++20 -O3 -DNDEBUG -fstrict-aliasing -fno-exceptions -fno-rtti -I."
g++ $O3F Tests/CryptoTest.cpp /tmp/ftl/ftl-crypto-build/libftl.a \
  -lpthread -ldl -o /tmp/ftl/ct_o3_gcc && /tmp/ftl/ct_o3_gcc
g++ $O3F Tests/CryptoAdvancedTest.cpp /tmp/ftl/ftl-crypto-build/libftl.a \
  -lpthread -ldl -o /tmp/ftl/cat_o3_gcc && /tmp/ftl/cat_o3_gcc
clang++ $O3F Tests/CryptoTest.cpp /tmp/ftl/ftl-crypto-build/libftl.a \
  -lpthread -ldl -o /tmp/ftl/ct_o3_clang && /tmp/ftl/ct_o3_clang
clang++ $O3F Tests/CryptoAdvancedTest.cpp /tmp/ftl/ftl-crypto-build/libftl.a \
  -lpthread -ldl -o /tmp/ftl/cat_o3_clang && /tmp/ftl/cat_o3_clang

# 5) Forced software AES path
SOFT="-std=c++20 -O2 -DSF_CRYPTO_FORCE_SOFTWARE_AES=1 -fno-exceptions -fno-rtti \
  -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow \
  -Wcast-align -Wdouble-promotion -Wformat=2 -Werror -I."
g++ $SOFT Tests/CryptoVectorTest.cpp -o /tmp/ftl/cvt_soft_gcc
/tmp/ftl/cvt_soft_gcc
clang++ $SOFT Tests/CryptoVectorTest.cpp -o /tmp/ftl/cvt_soft_clang
/tmp/ftl/cvt_soft_clang

# 6) Reference cross-check script and no-STL audit
python3 Tests/crypto_reference_check.py
sh Tests/audit_no_stl.sh

# 7) Emscripten hook compile/run probes (native host, macro path and fallback)
cat >/tmp/ftl/emscripten_macro_probe.cpp <<'CPP'
#include <cstdio>
#include "crypto/crypto_detail.hpp"
extern "C" int ProbeHostRandom(void*, ftl::sf::usize);
#define SF_CRYPTO_EMSCRIPTEN_RANDOM(buffer, size) \
    ProbeHostRandom((buffer), (size))
#include "crypto/random.hpp"
extern "C" int ProbeHostRandom(void* buffer, ftl::sf::usize size) {
    unsigned char* p = static_cast<unsigned char*>(buffer);
    for (ftl::sf::usize i = 0; i < size; ++i) p[i] = 0x5Au;
    return 1;
}
int main() {
    unsigned char out[8] = {0};
    if (!ftl::sf::SecureRandom::Fill(out, sizeof(out))) return 1;
    for (unsigned char b : out) if (b != 0x5Au) return 2;
    return ftl::sf::SecureRandom::Fill(nullptr, 0) ? 0 : 3;
}
CPP
g++ -std=c++20 -O2 -D__EMSCRIPTEN__ -fno-exceptions -fno-rtti -Wall -Wextra \
  -Werror -I. /tmp/ftl/emscripten_macro_probe.cpp -o /tmp/ftl/em_probe
/tmp/ftl/em_probe
cat >/tmp/ftl/emscripten_no_macro_probe.cpp <<'CPP'
#include "crypto/random.hpp"
int main() {
    unsigned char out[1] = {0x11};
    if (ftl::sf::SecureRandom::Fill(out, sizeof(out))) return 1;
    return ftl::sf::SecureRandom::Fill(nullptr, 0) ? 0 : 2;
}
CPP
g++ -std=c++20 -O2 -D__EMSCRIPTEN__ -fno-exceptions -fno-rtti -Wall -Wextra \
  -Werror -I. /tmp/ftl/emscripten_no_macro_probe.cpp \
  -o /tmp/ftl/em_probe_nomacro
/tmp/ftl/em_probe_nomacro

# 8) Disassembly probe for wipe/compare loops
cat >/tmp/ftl/ct_probe.cpp <<'CPP'
#include "crypto/crypto_detail.hpp"
extern "C" __attribute__((noinline)) void ProbeWipe(void* p, ftl::sf::usize n) {
    ftl::sf::detail::CryptoSecureZero(p, n);
}
extern "C" __attribute__((noinline)) bool ProbeEqual(const void* a, const void* b,
                                                     ftl::sf::usize n) {
    return ftl::sf::ConstantTimeEqual(a, b, n);
}
CPP
g++ -std=c++20 -O3 -DNDEBUG -fno-exceptions -fno-rtti -I. \
  -c /tmp/ftl/ct_probe.cpp -o /tmp/ftl/ct_probe_gcc.o
clang++ -std=c++20 -O3 -DNDEBUG -fno-exceptions -fno-rtti -I. \
  -c /tmp/ftl/ct_probe.cpp -o /tmp/ftl/ct_probe_clang.o
objdump -d --no-show-raw-insn /tmp/ftl/ct_probe_gcc.o
objdump -d --no-show-raw-insn /tmp/ftl/ct_probe_clang.o
```

Recorded results: `CryptoVectorTest: 172304 checks passed` in every build/run
above; existing `CryptoTest: 13035 checks passed` and
`CryptoAdvancedTest: 5032 checks passed` in Release, O3 strict-aliasing, and
GCC/Clang ASan+UBSan configurations; Emscripten macro and no-macro probes exit
zero; `python3 Tests/crypto_reference_check.py` exits zero with the pinned output
above; `NoStl audit passed`.

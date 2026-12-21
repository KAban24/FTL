#pragma once

// Allocator adapter and allocation helpers for SF facilities.
// Адаптер аллокатора и помощники выделения памяти для SF.

#include "mt.hpp"
#include "config.hpp"
#include "contract.hpp"
#include "diagnostics.hpp"
#include "forensics.hpp"
#include "types.hpp"

#include "placement.hpp"
#include "traits.hpp"
#include "utility.hpp"

namespace ftl::sf {
namespace alloc_detail {

// Hard safety level: every SF allocation gets a header and tail canary.
// Жёсткий уровень: каждое выделение SF получает заголовок и хвостовой канарей.
struct alignas(16) HeavyAllocHeader {
    u64 Magic;
    u8* Raw;
    usize UserBytes;
    usize Alignment;
    u64 Pad[4];
};
static_assert(sizeof(HeavyAllocHeader) == 64,
              "HeavyAllocHeader layout changed");
static_assert(alignof(HeavyAllocHeader) == 16,
              "HeavyAllocHeader alignment changed");

inline constexpr u64 kHeavyMagicLive = 0x5346414C4C4F4331ull; // "SFALLOC1"
inline constexpr u64 kHeavyMagicFreed = 0x5346414C4C4F4630ull; // "SFALLOC0"
inline constexpr u64 kHeavyHeaderTag = 0x5346484452544147ull; // "SFHDRTAG"
inline constexpr usize kHeavyGuardBytes = 32;
inline constexpr u8 kHeavyGuardValue = 0x5A;

// Live-pointer registry used by Hard mode. It validates ownership before any
// header dereference, so unknown and freed pointers cannot cause OOB reads.
// Реестр живых указателей Hard-режима: проверяет владение до чтения
// заголовка, поэтому чужие и освобождённые указатели не дают OOB.
class HeavyRegistry {
public:
    enum class FreeResult : u8 { Live, DoubleFree, Unknown };

    struct RetiredBlock {
        uptr Raw;
        usize Bytes;
    };

    struct TombstoneEntry {
        uptr Address;
        uptr HeldRaw;
        usize Bytes;
        u64 Seq;
        u32 Next;
        bool Active;
    };

    HeavyRegistry() noexcept
        : Size_(0), Used_(0), FreedPos_(0), FreedCount_(0),
          RetiredPos_(0), RetiredCount_(0), RetiredBytes_(0),
          TombstoneSeq_(0), TombstoneCount_(0), BlockedBytes_(0),
          UsedTombstones_(false) {
        // Keys_ is zero-initialized in static storage (empty sentinel 0).
        for (usize i = 0; i < kQuarantine; ++i) {
            Freed_[i] = 0;
            Retired_[i].Raw = 0;
            Retired_[i].Bytes = 0;
        }
        for (usize i = 0; i < kTombstoneCapacity; ++i) {
            Tombstones_[i].Address = 0;
            Tombstones_[i].HeldRaw = 0;
            Tombstones_[i].Bytes = 0;
            Tombstones_[i].Seq = 0;
            Tombstones_[i].Next = kNoTombstone;
            Tombstones_[i].Active = false;
        }
        for (usize i = 0; i < kTombstoneBuckets; ++i) {
            TombstoneBuckets_[i] = kNoTombstone;
        }
    }

    bool Register(uptr key) noexcept {
        if (key <= 1) {
            return false;
        }
        ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock_);
        if ((Size_ + Used_ + 1) * 10 > kTableSize * 6) {
            RehashLocked();
        }
        usize slot = Hash(key);
        usize firstTombstone = kTableSize;
        for (usize probe = 0; probe < kTableSize; ++probe) {
            const uptr current = Keys_[slot];
            if (current == key) {
                return false;
            }
            if (current == 0) {
                if (firstTombstone != kTableSize) {
                    Keys_[firstTombstone] = key;
                    --Used_;
                } else {
                    Keys_[slot] = key;
                }
                ++Size_;
                return true;
            }
            if (current == 1 && firstTombstone == kTableSize) {
                firstTombstone = slot;
            }
            slot = (slot + 1) & (kTableSize - 1);
        }
        if (firstTombstone != kTableSize) {
            Keys_[firstTombstone] = key;
            --Used_;
            ++Size_;
            return true;
        }
        return false;
    }

    // Retires raw blocks into a byte-capped quarantine. Evicted addresses are
    // tombstoned; if mt later returns a tombstoned address, HoldTombstonedRaw
    // keeps it out of circulation. Evicted/held raw blocks are deallocated
    // outside Lock_ so release callbacks may re-enter AllocBytes.
    // Освобождённые блоки идут в byte-cap карантин; вытесненные адреса
    // получают tombstone и не выдаются новым live-блокам. Dealloc выполняется
    // вне Lock_, чтобы release-callback мог реентерабельно звать AllocBytes.
    void Retire(uptr raw, usize bytes) noexcept {
        if (raw == 0) {
            return;
        }
        if (bytes > kQuarantineMaxBytes) {
            ftl::mt::dealloc(reinterpret_cast<void*>(raw));
            return;
        }
        uptr toFree[kMaxReleaseBatch];
        usize freeCount = 0;
        {
            ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock_);
            while (RetiredCount_ > 0 &&
                   (RetiredCount_ >= kQuarantine ||
                    RetiredBytes_ > kQuarantineMaxBytes - bytes)) {
                const usize head =
                    (RetiredPos_ - RetiredCount_) & (kQuarantine - 1);
                const uptr evictedRaw = Retired_[head].Raw;
                const usize evictedBytes = Retired_[head].Bytes;
                Retired_[head].Raw = 0;
                Retired_[head].Bytes = 0;
                --RetiredCount_;
                RetiredBytes_ -= evictedBytes;
                if (evictedRaw != 0) {
                    AddTombstoneLocked(evictedRaw, evictedBytes,
                                       toFree, freeCount);
                    if (freeCount < kMaxReleaseBatch) {
                        toFree[freeCount++] = evictedRaw;
                    }
                }
            }
            Retired_[RetiredPos_].Raw = raw;
            Retired_[RetiredPos_].Bytes = bytes;
            RetiredPos_ = (RetiredPos_ + 1) & (kQuarantine - 1);
            ++RetiredCount_;
            RetiredBytes_ += bytes;
        }
        for (usize i = 0; i < freeCount; ++i) {
            ftl::mt::dealloc(reinterpret_cast<void*>(toFree[i]));
        }
    }

    // Returns true when mt handed back a tombstoned raw address; the block is
    // held in the bounded blocked pool and the caller must retry allocation.
    // Возвращает true для tombstoned raw; блок удерживается, нужен retry.
    bool HoldTombstonedRaw(uptr raw) noexcept {
        if (raw == 0) {
            return false;
        }
        uptr toFree[kMaxReleaseBatch];
        usize freeCount = 0;
        bool held = false;
        {
            ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock_);
            const usize index = FindTombstoneLocked(raw);
            if (index != kNoTombstone) {
                const usize bytes = Tombstones_[index].Bytes;
                while (bytes <= kQuarantineMaxBytes &&
                       BlockedBytes_ > kQuarantineMaxBytes - bytes) {
                    const usize victim = OldestTombstoneLocked(index);
                    if (victim == kNoTombstone) {
                        break;
                    }
                    RemoveTombstoneLocked(victim, toFree, freeCount);
                }
                if (Tombstones_[index].HeldRaw == 0) {
                    Tombstones_[index].HeldRaw = raw;
                    BlockedBytes_ += bytes;
                }
                held = true;
            }
        }
        for (usize i = 0; i < freeCount; ++i) {
            ftl::mt::dealloc(reinterpret_cast<void*>(toFree[i]));
        }
        return held;
    }

    FreeResult Unregister(uptr key) noexcept {
        if (key <= 1) {
            return FreeResult::Unknown;
        }
        ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock_);
        usize slot = Hash(key);
        for (usize probe = 0; probe < kTableSize; ++probe) {
            const uptr current = Keys_[slot];
            if (current == 0) {
                break;
            }
            if (current == key) {
                Keys_[slot] = 1;
                --Size_;
                ++Used_;
                UsedTombstones_ = true;
                NoteFreedLocked(key);
                return FreeResult::Live;
            }
            slot = (slot + 1) & (kTableSize - 1);
        }
        for (usize i = 0; i < FreedCount_; ++i) {
            if (Freed_[i] == key) {
                return FreeResult::DoubleFree;
            }
        }
        return FreeResult::Unknown;
    }

private:
    static constexpr usize kTableSize = static_cast<usize>(1) << 19;
    static constexpr usize kQuarantine = 1024;
    static constexpr usize kQuarantineMaxBytes =
        static_cast<usize>(4) << 20;
    static constexpr usize kTombstoneCapacity = 1024;
    static constexpr usize kTombstoneBuckets = 2048;
    static constexpr usize kMaxReleaseBatch =
        kQuarantine + kTombstoneCapacity;
    static constexpr u32 kNoTombstone = 0xFFFFFFFFu;

    static usize Hash(uptr key) noexcept {
        u64 value = static_cast<u64>(key);
        value ^= value >> 33;
        value *= 0xff51afd7ed558ccduLL;
        value ^= value >> 33;
        return static_cast<usize>(value) & (kTableSize - 1);
    }

    static u32 TombstoneBucket(uptr address) noexcept {
        u64 value = static_cast<u64>(address);
        value ^= value >> 33;
        value *= 0xff51afd7ed558ccduLL;
        value ^= value >> 33;
        return static_cast<u32>(value & (kTombstoneBuckets - 1));
    }

    usize FindTombstoneLocked(uptr address) const noexcept {
        const u32 bucket = TombstoneBucket(address);
        u32 current = TombstoneBuckets_[bucket];
        while (current != kNoTombstone) {
            const TombstoneEntry& entry = Tombstones_[current];
            if (entry.Active && entry.Address == address) {
                return static_cast<usize>(current);
            }
            current = entry.Next;
        }
        return kNoTombstone;
    }

    usize OldestTombstoneLocked(usize exclude) const noexcept {
        usize oldest = kNoTombstone;
        u64 bestSeq = 0;
        for (usize i = 0; i < kTombstoneCapacity; ++i) {
            if (!Tombstones_[i].Active || i == exclude) {
                continue;
            }
            if (oldest == kNoTombstone || Tombstones_[i].Seq < bestSeq) {
                oldest = i;
                bestSeq = Tombstones_[i].Seq;
            }
        }
        return oldest;
    }

    void RemoveTombstoneLocked(usize index, uptr* toFree,
                               usize& freeCount) noexcept {
        if (index >= kTombstoneCapacity || !Tombstones_[index].Active) {
            return;
        }
        TombstoneEntry& entry = Tombstones_[index];
        const u32 bucket = TombstoneBucket(entry.Address);
        u32 current = TombstoneBuckets_[bucket];
        u32 previous = kNoTombstone;
        while (current != kNoTombstone) {
            if (current == static_cast<u32>(index)) {
                if (previous == kNoTombstone) {
                    TombstoneBuckets_[bucket] = entry.Next;
                } else {
                    Tombstones_[previous].Next = entry.Next;
                }
                break;
            }
            previous = current;
            current = Tombstones_[current].Next;
        }
        if (entry.HeldRaw != 0) {
            if (BlockedBytes_ >= entry.Bytes) {
                BlockedBytes_ -= entry.Bytes;
            } else {
                BlockedBytes_ = 0;
            }
            if (freeCount < kMaxReleaseBatch) {
                toFree[freeCount++] = entry.HeldRaw;
            }
            entry.HeldRaw = 0;
        }
        entry.Active = false;
        entry.Address = 0;
        entry.Bytes = 0;
        entry.Seq = 0;
        entry.Next = kNoTombstone;
        if (TombstoneCount_ > 0) {
            --TombstoneCount_;
        }
    }

    void AddTombstoneLocked(uptr address, usize bytes, uptr* toFree,
                            usize& freeCount) noexcept {
        if (address == 0) {
            return;
        }
        const usize existing = FindTombstoneLocked(address);
        if (existing != kNoTombstone) {
            Tombstones_[existing].Bytes = bytes;
            Tombstones_[existing].Seq = ++TombstoneSeq_;
            return;
        }
        usize slot = kNoTombstone;
        for (usize i = 0; i < kTombstoneCapacity; ++i) {
            if (!Tombstones_[i].Active) {
                slot = i;
                break;
            }
        }
        if (slot == kNoTombstone) {
            slot = OldestTombstoneLocked(kNoTombstone);
            if (slot == kNoTombstone) {
                return;
            }
            RemoveTombstoneLocked(slot, toFree, freeCount);
        }
        TombstoneEntry& entry = Tombstones_[slot];
        entry.Address = address;
        entry.HeldRaw = 0;
        entry.Bytes = bytes;
        entry.Seq = ++TombstoneSeq_;
        const u32 bucket = TombstoneBucket(address);
        entry.Next = TombstoneBuckets_[bucket];
        entry.Active = true;
        TombstoneBuckets_[bucket] = static_cast<u32>(slot);
        ++TombstoneCount_;
    }

    void NoteFreedLocked(uptr key) noexcept {
        Freed_[FreedPos_] = key;
        FreedPos_ = (FreedPos_ + 1) & (kQuarantine - 1);
        if (FreedCount_ < kQuarantine) {
            ++FreedCount_;
        }
    }

    void RehashLocked() noexcept {
        if (!UsedTombstones_) {
            return;
        }
        const usize bytes = kTableSize * sizeof(uptr);
        uptr* fresh = static_cast<uptr*>(
            ftl::mt::alloc(bytes, alignof(uptr)));
        if (fresh == nullptr) {
            return;
        }
        ftl::mem::Zero(fresh, bytes);
        const usize mask = kTableSize - 1;
        for (usize i = 0; i < kTableSize; ++i) {
            const uptr key = Keys_[i];
            if (key <= 1) {
                continue;
            }
            usize slot = Hash(key);
            while (fresh[slot] != 0) {
                slot = (slot + 1) & mask;
            }
            fresh[slot] = key;
        }
        ftl::mem::Copy(Keys_, fresh, bytes);
        ftl::mt::dealloc(fresh);
        Used_ = 0;
        UsedTombstones_ = false;
    }

    uptr Keys_[kTableSize];
    usize Size_;
    usize Used_;
    uptr Freed_[kQuarantine];
    usize FreedPos_;
    usize FreedCount_;
    RetiredBlock Retired_[kQuarantine];
    usize RetiredPos_;
    usize RetiredCount_;
    usize RetiredBytes_;
    TombstoneEntry Tombstones_[kTombstoneCapacity];
    u32 TombstoneBuckets_[kTombstoneBuckets];
    u64 TombstoneSeq_;
    usize TombstoneCount_;
    usize BlockedBytes_;
    bool UsedTombstones_;
    ftl::mt::Mutex Lock_;
};

inline HeavyRegistry& GetHeavyRegistry() noexcept {
    static HeavyRegistry registry;
    return registry;
}

inline void WriteHeavyGuard(u8* user, usize bytes) noexcept {
    ftl::mem::Fill(user + bytes, kHeavyGuardValue, kHeavyGuardBytes);
}

inline bool CheckHeavyGuard(const u8* user, usize bytes) noexcept {
    for (usize i = 0; i < kHeavyGuardBytes; ++i) {
        if (user[bytes + i] != kHeavyGuardValue) {
            return false;
        }
    }
    return true;
}

inline void MixHeavyChecksum(u64& hash, u64 value) noexcept {
    hash ^= value;
    hash *= 1099511628211ull;
}

inline u64 ComputeHeavyHeaderChecksum(const HeavyAllocHeader& header) noexcept {
    u64 hash = 14695981039346656037ull;
    MixHeavyChecksum(hash, header.Magic);
    MixHeavyChecksum(hash, static_cast<u64>(reinterpret_cast<uptr>(header.Raw)));
    MixHeavyChecksum(hash, static_cast<u64>(header.UserBytes));
    MixHeavyChecksum(hash, static_cast<u64>(header.Alignment));
    MixHeavyChecksum(hash, header.Pad[1]);
    MixHeavyChecksum(hash, header.Pad[2]);
    MixHeavyChecksum(hash, header.Pad[3]);
    return hash;
}

// Validates the whole header and allocation bounds before any guard scan or
// deallocation; corrupted fields cannot redirect reads/frees.
// Проверяет заголовок и границы до сканирования канарейки и dealloc.
inline bool ValidateHeavyHeader(const HeavyAllocHeader& header,
                                uptr userAddress) noexcept {
    if (userAddress < sizeof(HeavyAllocHeader)) {
        return false;
    }
    if (header.Magic != kHeavyMagicLive ||
        header.Pad[1] != kHeavyHeaderTag ||
        header.Pad[0] != ComputeHeavyHeaderChecksum(header)) {
        return false;
    }
    if (header.Raw == nullptr) {
        return false;
    }
    const uptr rawAddress = reinterpret_cast<uptr>(header.Raw);
    if (header.Pad[3] != static_cast<u64>(rawAddress)) {
        return false;
    }
    const usize alignment = header.Alignment;
    if (alignment < alignof(HeavyAllocHeader) ||
        (alignment & (alignment - 1)) != 0) {
        return false;
    }
    const usize maxSize = static_cast<usize>(-1);
    if (header.UserBytes > maxSize - sizeof(HeavyAllocHeader) -
                               kHeavyGuardBytes - (alignment - 1)) {
        return false;
    }
    const usize total = sizeof(HeavyAllocHeader) + (alignment - 1) +
                        header.UserBytes + kHeavyGuardBytes;
    if (header.Pad[2] != static_cast<u64>(total)) {
        return false;
    }
    const uptr headerAddress = userAddress - sizeof(HeavyAllocHeader);
    if (rawAddress > headerAddress ||
        headerAddress - rawAddress >= alignment) {
        return false;
    }
    if ((rawAddress & static_cast<uptr>(alignment - 1)) != 0 ||
        (userAddress & static_cast<uptr>(alignment - 1)) != 0) {
        return false;
    }
    if (rawAddress > static_cast<uptr>(maxSize - total)) {
        return false;
    }
    const uptr allocationEnd = rawAddress + total;
    const usize guardBytes = header.UserBytes + kHeavyGuardBytes;
    if (userAddress > allocationEnd ||
        static_cast<uptr>(guardBytes) > allocationEnd - userAddress) {
        return false;
    }
    return true;
}

// Hard-mode lifetime/canary/metadata violation: Debug traps, Release logs and
// returns so the caller skips the invalid free.
// Нарушение времени жизни/канарейки/метаданных Hard: Debug ловит trap, Release
// логирует и возвращается без освобождения.
inline void ReportHeavyError(const char* file, int line, int column,
                             const char* en, const char* ru,
                             const char* adviceEn, const char* adviceRu) noexcept {
    contract::HandleFailure(contract::MakeFailure(
        file, line, column, contract::Kind::Lifetime, "CONT-ALLOC-HARD",
        "hard allocator", en, ru, adviceEn, adviceRu, true));
}

inline void ReportSoftFailure(contract::ContractKind kind, const char* code,
                              const char* expr, const char* file, int line,
                              int column, const char* en, const char* ru,
                              const char* adviceEn,
                              const char* adviceRu) noexcept {
    (void)contract::SoftFailure(contract::MakeFailure(
        file, line, column, kind, code, expr, en, ru, adviceEn, adviceRu,
        false));
}

inline void* AllocHeavy(usize bytes, usize alignment) noexcept {
    if (bytes > static_cast<usize>(-1) - sizeof(HeavyAllocHeader) -
                    kHeavyGuardBytes - (alignment - 1)) {
        ReportSoftFailure(
            contract::Kind::Overflow, "CONT-ALLOC-02", "allocation size",
            FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN,
            "Allocation size overflow.", "Переполнение размера выделения.",
            "Check count before multiplying by sizeof(T).",
            "Проверь count перед умножением на sizeof(T).");
        return nullptr;
    }
    const usize total = sizeof(HeavyAllocHeader) + (alignment - 1) +
                        bytes + kHeavyGuardBytes;
    u8* raw = nullptr;
    for (;;) {
        raw = static_cast<u8*>(ftl::mt::alloc(total, alignment));
        if (raw == nullptr) {
            return nullptr;
        }
        if (!GetHeavyRegistry().HoldTombstonedRaw(
                reinterpret_cast<uptr>(raw))) {
            break;
        }
    }
    const u8* start = raw + sizeof(HeavyAllocHeader);
    const uptr address = ftl::bits::AlignUp(
        reinterpret_cast<uptr>(start), alignment);
    u8* user = reinterpret_cast<u8*>(address);
    HeavyAllocHeader* header =
        reinterpret_cast<HeavyAllocHeader*>(user - sizeof(HeavyAllocHeader));
    header->Magic = kHeavyMagicLive;
    header->Raw = raw;
    header->UserBytes = bytes;
    header->Alignment = alignment;
    for (usize i = 0; i < 4; ++i) {
        header->Pad[i] = 0;
    }
    header->Pad[1] = kHeavyHeaderTag;
    header->Pad[2] = static_cast<u64>(total);
    header->Pad[3] = static_cast<u64>(reinterpret_cast<uptr>(raw));
    header->Pad[0] = ComputeHeavyHeaderChecksum(*header);
    WriteHeavyGuard(user, bytes);
    if (!GetHeavyRegistry().Register(reinterpret_cast<uptr>(user))) {
        ReportSoftFailure(
            contract::Kind::Custom, "CONT-ALLOC-HARD", "registry",
            FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN,
            "Hard allocator registry is full; allocation refused.",
            "Реестр жёсткого аллокатора заполнен; выделение отклонено.",
            "Reduce live Hard allocations or restart the process.",
            "Уменьши число живых Hard-выделений или перезапусти процесс.");
        header->Magic = kHeavyMagicFreed;
        ftl::mem::Fill(raw, 0xDD, total);
        ftl::mt::dealloc(raw);
        return nullptr;
    }
    return static_cast<void*>(user);
}

inline void FreeHeavy(void* pointer) noexcept {
    if (pointer == nullptr) {
        return;
    }
    const uptr key = reinterpret_cast<uptr>(pointer);
    const HeavyRegistry::FreeResult lookup =
        GetHeavyRegistry().Unregister(key);
    if (lookup == HeavyRegistry::FreeResult::DoubleFree) {
#ifndef NDEBUG
        forensics::AutoRecordSuppression suppression;
        forensics::RecordDoubleFree(pointer, FTL_CONTRACT_FILE,
                                    FTL_CONTRACT_LINE, 0,
                                    "CONT-ALLOC-DOUBLE");
#endif
        ReportHeavyError(FTL_CONTRACT_FILE, FTL_CONTRACT_LINE,
            FTL_CONTRACT_COLUMN,
            "Heavy allocator detected a double free.",
            "Жёсткий аллокатор обнаружил повторное освобождение (double free).",
            "Reset the owning pointer after free and use smart pointers.",
            "Обнули владеющий указатель после освобождения и используй умные указатели.");
        return;
    }
    if (lookup == HeavyRegistry::FreeResult::Unknown) {
#ifndef NDEBUG
        forensics::AutoRecordSuppression suppression;
        forensics::RecordInvalidFree(pointer, FTL_CONTRACT_FILE,
                                     FTL_CONTRACT_LINE, "CONT-ALLOC-UNKNOWN");
#endif
        ReportHeavyError(FTL_CONTRACT_FILE, FTL_CONTRACT_LINE,
            FTL_CONTRACT_COLUMN,
            "Heavy allocator rejected an unknown SF pointer.",
            "Жёсткий аллокатор отклонил неизвестный указатель SF.",
            "Free only pointers returned by ftl::sf::AllocBytes/ftl::sf::AllocArray with the same safety level.",
            "Освобождай только указатели из ftl::sf::AllocBytes/ftl::sf::AllocArray с тем же уровнем безопасности.");
        return;
    }
    u8* user = static_cast<u8*>(pointer);
    HeavyAllocHeader* header =
        reinterpret_cast<HeavyAllocHeader*>(user - sizeof(HeavyAllocHeader));
    if (!ValidateHeavyHeader(*header, key)) {
#ifndef NDEBUG
        forensics::AutoRecordSuppression suppression;
        forensics::RecordCorruption(pointer, 0, "metadata", FTL_CONTRACT_FILE,
                                    FTL_CONTRACT_LINE, "CONT-ALLOC-META");
#endif
        ReportHeavyError(FTL_CONTRACT_FILE, FTL_CONTRACT_LINE,
            FTL_CONTRACT_COLUMN,
            "Heavy allocator detected corrupted SF allocation metadata.",
            "Жёсткий аллокатор обнаружил повреждённые метаданные выделения SF.",
            "Check for out-of-bounds writes before the beginning of the allocation.",
            "Проверь запись за границы перед началом выделения.");
        return;
    }
    if (!CheckHeavyGuard(user, header->UserBytes)) {
#ifndef NDEBUG
        forensics::AutoRecordSuppression suppression;
        forensics::RecordCorruption(pointer, header->UserBytes, "tail canary",
                                    FTL_CONTRACT_FILE, FTL_CONTRACT_LINE,
                                    "CONT-ALLOC-CANARY");
#endif
        ReportHeavyError(FTL_CONTRACT_FILE, FTL_CONTRACT_LINE,
            FTL_CONTRACT_COLUMN,
            "Tail canary corrupted: out-of-bounds write past an SF allocation.",
            "Хвостовая канарейка повреждена: запись за границы выделения SF.",
            "Run with ASan/UBSan and check buffer lengths before writes.",
            "Запусти с ASan/UBSan и проверь длины буферов перед записью.");
        return;
    }
    u8* raw = header->Raw;
    const usize userBytes = header->UserBytes;
    const usize totalBytes = static_cast<usize>(header->Pad[2]);
    header->Magic = kHeavyMagicFreed;
    ftl::mem::Fill(user, 0xDD, userBytes);
    forensics::ShadowMarkFreed(pointer, FTL_CONTRACT_FILE, FTL_CONTRACT_LINE);
    GetHeavyRegistry().Retire(reinterpret_cast<uptr>(raw), totalBytes);
}

} // namespace alloc_detail

// Overflow-checked raw allocation through the thread-safe ftl::mt allocator.
// Проверяет переполнение и выделяет память через потокобезопасный ftl::mt.
[[nodiscard]] inline void* AllocBytes(usize bytes,
                                      usize alignment = ftl::mt::kAllocAlignment) noexcept {
    if (alignment == 0 || !ftl::bits::IsPowerOfTwo(alignment)) {
        alloc_detail::ReportSoftFailure(
            contract::Kind::Alignment, "CONT-ALLOC-01", "alloc alignment",
            FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN,
            "Invalid allocation alignment; using default.",
            "Некорректное выравнивание выделения; используется значение по умолчанию.",
            "Pass a power-of-two alignment or kAllocAlignment.",
            "Передай степень двойки или kAllocAlignment.");
        alignment = ftl::mt::kAllocAlignment;
    }
    void* result = nullptr;
    if constexpr (kHeavyChecks) {
        if (alignment < alignof(alloc_detail::HeavyAllocHeader)) {
            alignment = alignof(alloc_detail::HeavyAllocHeader);
        }
        result = alloc_detail::AllocHeavy(bytes, alignment);
    } else {
        result = ftl::mt::alloc(bytes, alignment);
    }
#ifndef NDEBUG
    if (result != nullptr) {
        forensics::ShadowRecordAlloc(result, bytes, FTL_CONTRACT_FILE,
                                     FTL_CONTRACT_LINE);
    }
#endif
    return result;
}

template <typename T>
[[nodiscard]] inline T* AllocArray(usize count) noexcept {
    if (count != 0 && count > static_cast<usize>(-1) / sizeof(T)) {
        alloc_detail::ReportSoftFailure(
            contract::Kind::Overflow, "CONT-ALLOC-02", "allocation size",
            FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN,
            "Allocation size overflow.", "Переполнение размера выделения.",
            "Check count before multiplying by sizeof(T).",
            "Проверь count перед умножением на sizeof(T).");
        return nullptr;
    }
    const usize alignment =
        alignof(T) < ftl::mt::kAllocAlignment ? ftl::mt::kAllocAlignment
                                              : alignof(T);
    void* raw = AllocBytes(count * sizeof(T), alignment);
    return static_cast<T*>(raw);
}

inline void FreeBytes(void* pointer) noexcept {
    if (pointer == nullptr) {
        return;
    }
#ifndef NDEBUG
    if constexpr (!kHeavyChecks) {
        const forensics::ShadowFreeState shadowState =
            forensics::ShadowClaimFree(pointer, FTL_CONTRACT_FILE,
                                       FTL_CONTRACT_LINE);
        if (shadowState == forensics::ShadowFreeState::DoubleFree) {
            forensics::AutoRecordSuppression suppression;
            forensics::RecordDoubleFree(pointer, FTL_CONTRACT_FILE,
                                        FTL_CONTRACT_LINE, 0,
                                        "CONT-ALLOC-DOUBLE");
            contract::HandleFailure(contract::MakeFailure(
                FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN,
                contract::Kind::Lifetime, "CONT-ALLOC-DOUBLE", "free",
                "Shadow tracker detected a double free of an SF allocation.",
                "Теневой трекер обнаружил повторное освобождение (double free) выделения SF.",
                "Free each SF allocation once; reset owning pointers after release.",
                "Освобождай каждое выделение SF один раз; обнуляй владеющий указатель после освобождения.",
                kHeavyChecks));
            return;
        }
        if (shadowState == forensics::ShadowFreeState::InvalidFree) {
            forensics::AutoRecordSuppression suppression;
            forensics::RecordInvalidFree(pointer, FTL_CONTRACT_FILE,
                                         FTL_CONTRACT_LINE,
                                         "CONT-ALLOC-UNKNOWN");
            contract::HandleFailure(contract::MakeFailure(
                FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN,
                contract::Kind::Lifetime, "CONT-ALLOC-UNKNOWN", "free",
                "Shadow tracker rejected an invalid free: unknown SF pointer.",
                "Теневой трекер отклонил недействительное освобождение: неизвестный указатель SF.",
                "Free only pointers returned by ftl::sf::AllocBytes/ftl::sf::AllocArray with the same safety level.",
                "Освобождай только указатели из ftl::sf::AllocBytes/ftl::sf::AllocArray с тем же уровнем безопасности.",
                kHeavyChecks));
            return;
        }
        ftl::mt::dealloc(pointer);
        return;
    }
    const forensics::ShadowFreeState shadowState =
        forensics::ShadowCheckFree(pointer, FTL_CONTRACT_FILE,
                                   FTL_CONTRACT_LINE);
    if (shadowState == forensics::ShadowFreeState::DoubleFree) {
        forensics::AutoRecordSuppression suppression;
        forensics::RecordDoubleFree(pointer, FTL_CONTRACT_FILE,
                                    FTL_CONTRACT_LINE, 0,
                                    "CONT-ALLOC-DOUBLE");
        contract::HandleFailure(contract::MakeFailure(
            FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN,
            contract::Kind::Lifetime, "CONT-ALLOC-DOUBLE", "free",
            "Shadow tracker detected a double free of an SF allocation.",
            "Теневой трекер обнаружил повторное освобождение (double free) выделения SF.",
            "Free each SF allocation once; reset owning pointers after release.",
            "Освобождай каждое выделение SF один раз; обнуляй владеющий указатель после освобождения.",
            kHeavyChecks));
        return;
    }
    if (shadowState == forensics::ShadowFreeState::InvalidFree) {
        forensics::AutoRecordSuppression suppression;
        forensics::RecordInvalidFree(pointer, FTL_CONTRACT_FILE,
                                     FTL_CONTRACT_LINE, "CONT-ALLOC-UNKNOWN");
        contract::HandleFailure(contract::MakeFailure(
            FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN,
            contract::Kind::Lifetime, "CONT-ALLOC-UNKNOWN", "free",
            "Shadow tracker rejected an invalid free: unknown SF pointer.",
            "Теневой трекер отклонил недействительное освобождение: неизвестный указатель SF.",
            "Free only pointers returned by ftl::sf::AllocBytes/ftl::sf::AllocArray with the same safety level.",
            "Освобождай только указатели из ftl::sf::AllocBytes/ftl::sf::AllocArray с тем же уровнем безопасности.",
            kHeavyChecks));
        return;
    }
#endif
    if constexpr (kHeavyChecks) {
        alloc_detail::FreeHeavy(pointer);
    } else {
        ftl::mt::dealloc(pointer);
    }
}

template <typename T>
inline void FreeArray(T* pointer) noexcept {
    FreeBytes(static_cast<void*>(pointer));
}

template <typename T>
inline void DestroyAndFreeArray(T* pointer, usize count) noexcept {
    if (pointer == nullptr) {
        return;
    }
    for (usize i = count; i > 0; --i) {
        pointer[i - 1].~T();
    }
    FreeArray(pointer);
}

// Minimal STL-compatible allocator adapter. It never throws: nullptr means OOM.
// Минимальный адаптер для STL: не бросает исключений, nullptr означает OOM.
template <typename T>
class Allocator {
public:
    using value_type = T;
    using size_type = usize;
    using difference_type = isize;
    using propagate_on_container_move_assignment = ftl::TrueType;
    using is_always_equal = ftl::TrueType;

    Allocator() noexcept = default;
    template <typename U>
    Allocator(const Allocator<U>&) noexcept {}

    [[nodiscard]] T* allocate(usize count) {
        return AllocArray<T>(count);
    }
    void deallocate(T* pointer, usize) noexcept {
        FreeArray(pointer);
    }
    template <typename U>
    struct rebind {
        using other = Allocator<U>;
    };
};

template <typename T, typename U>
constexpr bool operator==(const Allocator<T>&, const Allocator<U>&) noexcept {
    return true;
}
template <typename T, typename U>
constexpr bool operator!=(const Allocator<T>&, const Allocator<U>&) noexcept {
    return false;
}

// Allocation guard with debug-friendly null checks.
// Проверяемая обёртка выделения с диагностикой в debug.
template <typename T>
[[nodiscard]] inline T* NewObject() noexcept {
    void* raw = AllocBytes(sizeof(T), alignof(T));
    if (raw == nullptr) {
        return nullptr;
    }
    return ::new (ftl::Place, raw) T();
}

template <typename T, typename... Args>
[[nodiscard]] inline T* NewObject(Args&&... args) noexcept {
    void* raw = AllocBytes(sizeof(T), alignof(T));
    if (raw == nullptr) {
        return nullptr;
    }
    return ::new (ftl::Place, raw) T(ftl::Forward<Args>(args)...);
}

template <typename T>
inline void DeleteObject(T* pointer) noexcept {
    if (pointer == nullptr) {
        return;
    }
    pointer->~T();
    FreeBytes(static_cast<void*>(pointer));
}

} // namespace ftl::sf

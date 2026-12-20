#pragma once

// Header-only smart pointers: UniquePtr, SharedPtr and WeakPtr.
// Умные указатели только в заголовке: UniquePtr, SharedPtr и WeakPtr.
//
// Contracts / Контракты:
// - No exceptions and no RTTI. Allocation failure produces an empty pointer.
//   Без исключений и RTTI. Нехватка памяти возвращает пустой указатель.
// - Raw pointers owned by SharedPtr must be allocated through SF/FTL mt helpers
//   because disposal uses DeleteObject (destructor + FreeBytes).
//   Сырые указатели SharedPtr должны быть выделены через SF/FTL mt, так как
//   освобождение идёт через DeleteObject (деструктор + FreeBytes).
// - Copying/copy-assigning distinct SharedPtr/WeakPtr objects that share a
//   control block is thread-safe; mutating one pointer object concurrently is
//   not thread-safe, matching standard smart pointer semantics.
//   Копирование/присваивание разных объектов SharedPtr/WeakPtr с общим
//   контрольным блоком потокобезопасно; одновременное изменение одного
//   объекта указателя не потокобезопасно.
// - UniquePtr<T[]> owns a count and requires a deleter callable as
//   Deleter(T*, usize). DefaultDelete<T[]> destroys elements then frees memory.
//   UniquePtr<T[]> хранит размер и требует делегатор вида Deleter(T*, usize).
//   DefaultDelete<T[]> уничтожает элементы, затем освобождает память.

#include "mt.hpp"
#include "alloc.hpp"
#include "config.hpp"
#include "contract.hpp"
#include "diagnostics.hpp"
#include "types.hpp"

#include "types.hpp"
#include "placement.hpp"
#include "traits.hpp"
#include "utility.hpp"

namespace ftl::sf {

SF_STATIC_REQUIRE(sizeof(uptr) == sizeof(void*), "PTR-00",
                  "Pointer width must match uptr.",
                  "Ширина указателя должна совпадать с uptr.");

namespace ptr_detail {

template <typename T>
struct IsObjectType
    : ftl::IntegralConstant<bool,
          !ftl::IsVoid<T>::value && !ftl::IsReference<T>::value &&
              !ftl::IsFunction<T>::value && !ftl::IsArray<T>::value> {};

// Reference-counted control block with static dispatch through function
// pointers (no virtual functions or RTTI).
// Контрольный блок со статической диспетчеризацией через указатели на функции
// (без виртуальных функций и RTTI).
struct ControlBlock {
    using DestroyFn = void (*)(ControlBlock*) noexcept;

    ftl::mt::Atomic<u32> Strong;
    ftl::mt::Atomic<u32> Weak;
    DestroyFn DestroyObject;
    DestroyFn DestroyBlock;

    ControlBlock(DestroyFn destroyObject, DestroyFn destroyBlock) noexcept
        : Strong(1u), Weak(1u), DestroyObject(destroyObject),
          DestroyBlock(destroyBlock) {}

    ControlBlock(const ControlBlock&) = delete;
    ControlBlock& operator=(const ControlBlock&) = delete;

    void AddStrong() noexcept {
        (void)Strong.fetch_add(1u, ftl::mt::MemoryOrder::Relaxed);
    }

    void ReleaseStrong() noexcept {
        if (Strong.fetch_sub(1u, ftl::mt::MemoryOrder::AcqRel) == 1u) {
            DestroyObject(this);
            ReleaseWeak();
        }
    }

    void AddWeak() noexcept {
        (void)Weak.fetch_add(1u, ftl::mt::MemoryOrder::Relaxed);
    }

    void ReleaseWeak() noexcept {
        if (Weak.fetch_sub(1u, ftl::mt::MemoryOrder::AcqRel) == 1u) {
            DestroyBlock(this);
        }
    }

    // CAS loop: a weak lock can never resurrect a zero strong count.
    // Цикл CAS: захват weak не может воскресить нулевой счётчик сильных ссылок.
    [[nodiscard]] bool TryAddStrong() noexcept {
        u32 current = Strong.load(ftl::mt::MemoryOrder::Relaxed);
        for (;;) {
            if (current == 0u || current == 0xFFFFFFFFu) {
                return false;
            }
            if (Strong.compare_exchange_weak(
                    current, current + 1u, ftl::mt::MemoryOrder::Acquire,
                    ftl::mt::MemoryOrder::Relaxed)) {
                return true;
            }
        }
    }

    [[nodiscard]] u32 StrongCount() const noexcept {
        return Strong.load(ftl::mt::MemoryOrder::Acquire);
    }

    [[nodiscard]] bool Expired() const noexcept {
        return Strong.load(ftl::mt::MemoryOrder::Acquire) == 0u;
    }
};

template <typename T>
struct RawControlBlock : ControlBlock {
    T* Object;

    explicit RawControlBlock(T* object) noexcept
        : ControlBlock(&DestroyObjectImpl, &DestroyBlockImpl), Object(object) {}

    static void DestroyObjectImpl(ControlBlock* control) noexcept {
        RawControlBlock* self = static_cast<RawControlBlock*>(control);
        DeleteObject(self->Object);
        self->Object = nullptr;
    }

    static void DestroyBlockImpl(ControlBlock* control) noexcept {
        RawControlBlock* self = static_cast<RawControlBlock*>(control);
        self->~RawControlBlock();
        FreeBytes(static_cast<void*>(self));
    }
};

template <typename T>
struct MakeSharedControlBlock : ControlBlock {
    alignas(T) unsigned char Storage[sizeof(T)];

    MakeSharedControlBlock() noexcept
        : ControlBlock(&DestroyObjectImpl, &DestroyBlockImpl) {}

    T* Object() noexcept {
        return static_cast<T*>(static_cast<void*>(Storage));
    }

    static void DestroyObjectImpl(ControlBlock* control) noexcept {
        MakeSharedControlBlock* self = static_cast<MakeSharedControlBlock*>(control);
        self->Object()->~T();
    }

    static void DestroyBlockImpl(ControlBlock* control) noexcept {
        MakeSharedControlBlock* self = static_cast<MakeSharedControlBlock*>(control);
        self->~MakeSharedControlBlock();
        FreeBytes(static_cast<void*>(self));
    }
};

} // namespace ptr_detail

template <typename T>
struct DefaultDelete {
    void operator()(T* pointer) const noexcept {
        DeleteObject(pointer);
    }
};

template <typename T>
struct DefaultDelete<T[]> {
    void operator()(T* pointer, usize count) const noexcept {
        DestroyAndFreeArray(pointer, count);
    }
};

// Single-object unique pointer. Move-only; null-safe; reset(get()) is a no-op.
// Уникальный указатель на объект. Только перемещение; безопасен с nullptr;
// reset(get()) ничего не делает.
template <typename T, typename Deleter = DefaultDelete<T>>
class UniquePtr {
    SF_STATIC_REQUIRE(ptr_detail::IsObjectType<T>::value, "PTR-01",
                      "UniquePtr<T> requires a non-array object type.",
                      "UniquePtr<T> требует тип объекта, не массив.");

public:
    using ElementType = T;
    using Pointer = T*;
    using DeleterType = Deleter;

    UniquePtr() noexcept : Ptr_(nullptr), Deleter_() {}
    UniquePtr(ftl::NullptrType) noexcept : Ptr_(nullptr), Deleter_() {}
    explicit UniquePtr(Pointer pointer) noexcept
        : Ptr_(pointer), Deleter_() {}
    UniquePtr(Pointer pointer, Deleter deleter) noexcept
        : Ptr_(pointer), Deleter_(ftl::Move(deleter)) {}

    UniquePtr(const UniquePtr&) = delete;
    UniquePtr& operator=(const UniquePtr&) = delete;

    UniquePtr(UniquePtr&& other) noexcept
        : Ptr_(other.Ptr_), Deleter_(ftl::Move(other.Deleter_)) {
        other.Ptr_ = nullptr;
    }

    UniquePtr& operator=(UniquePtr&& other) noexcept {
        if (this != &other) {
            if (Ptr_ != nullptr) {
                Deleter_(Ptr_);
            }
            Ptr_ = other.Ptr_;
            Deleter_ = ftl::Move(other.Deleter_);
            other.Ptr_ = nullptr;
        }
        return *this;
    }

    ~UniquePtr() noexcept {
        if (Ptr_ != nullptr) {
            Deleter_(Ptr_);
        }
    }

    [[nodiscard]] Pointer get() const noexcept { return Ptr_; }
    [[nodiscard]] explicit operator bool() const noexcept {
        return Ptr_ != nullptr;
    }
    [[nodiscard]] T& operator*() const noexcept { return *Ptr_; }
    [[nodiscard]] T* operator->() const noexcept { return Ptr_; }

    [[nodiscard]] Pointer release() noexcept {
        Pointer pointer = Ptr_;
        Ptr_ = nullptr;
        return pointer;
    }

    void reset(Pointer pointer = nullptr) noexcept {
        if (pointer == Ptr_) {
            return;
        }
        Pointer old = Ptr_;
        Ptr_ = pointer;
        if (old != nullptr) {
            Deleter_(old);
        }
    }

    void swap(UniquePtr& other) noexcept {
        ftl::Swap(Ptr_, other.Ptr_);
        ftl::Swap(Deleter_, other.Deleter_);
    }

    [[nodiscard]] Deleter& deleter() noexcept { return Deleter_; }
    [[nodiscard]] const Deleter& deleter() const noexcept { return Deleter_; }

private:
    Pointer Ptr_;
    Deleter Deleter_;
};

// Array unique pointer carrying element count; owns elements via Deleter(T*, usize).
// Уникальный указатель на массив с размером; владеет элементами через
// Deleter(T*, usize).
template <typename T, typename Deleter>
class UniquePtr<T[], Deleter> {
    SF_STATIC_REQUIRE(ptr_detail::IsObjectType<T>::value, "PTR-02",
                      "UniquePtr<T[]> requires a non-array element type.",
                      "UniquePtr<T[]> требует тип элемента, не массив.");

public:
    using ElementType = T;
    using Pointer = T*;
    using DeleterType = Deleter;

    UniquePtr() noexcept : Ptr_(nullptr), Count_(0), Deleter_() {}
    UniquePtr(ftl::NullptrType) noexcept
        : Ptr_(nullptr), Count_(0), Deleter_() {}
    UniquePtr(Pointer pointer, usize count) noexcept
        : Ptr_(pointer), Count_(count), Deleter_() {}
    UniquePtr(Pointer pointer, usize count, Deleter deleter) noexcept
        : Ptr_(pointer), Count_(count), Deleter_(ftl::Move(deleter)) {}

    UniquePtr(const UniquePtr&) = delete;
    UniquePtr& operator=(const UniquePtr&) = delete;

    UniquePtr(UniquePtr&& other) noexcept
        : Ptr_(other.Ptr_), Count_(other.Count_),
          Deleter_(ftl::Move(other.Deleter_)) {
        other.Ptr_ = nullptr;
        other.Count_ = 0;
    }

    UniquePtr& operator=(UniquePtr&& other) noexcept {
        if (this != &other) {
            if (Ptr_ != nullptr) {
                Deleter_(Ptr_, Count_);
            }
            Ptr_ = other.Ptr_;
            Count_ = other.Count_;
            Deleter_ = ftl::Move(other.Deleter_);
            other.Ptr_ = nullptr;
            other.Count_ = 0;
        }
        return *this;
    }

    ~UniquePtr() noexcept {
        if (Ptr_ != nullptr) {
            Deleter_(Ptr_, Count_);
        }
    }

    [[nodiscard]] Pointer get() const noexcept { return Ptr_; }
    [[nodiscard]] usize size() const noexcept { return Count_; }
    [[nodiscard]] explicit operator bool() const noexcept {
        return Ptr_ != nullptr;
    }
    [[nodiscard]] T& operator[](usize index) const noexcept {
        return Ptr_[index];
    }

    [[nodiscard]] Pointer release() noexcept {
        Pointer pointer = Ptr_;
        Ptr_ = nullptr;
        Count_ = 0;
        return pointer;
    }

    void reset(Pointer pointer = nullptr, usize count = 0) noexcept {
        if (pointer == Ptr_ && count == Count_) {
            return;
        }
        Pointer oldPointer = Ptr_;
        usize oldCount = Count_;
        Ptr_ = pointer;
        Count_ = count;
        if (oldPointer != nullptr) {
            Deleter_(oldPointer, oldCount);
        }
    }

    void swap(UniquePtr& other) noexcept {
        ftl::Swap(Ptr_, other.Ptr_);
        ftl::Swap(Count_, other.Count_);
        ftl::Swap(Deleter_, other.Deleter_);
    }

    [[nodiscard]] Deleter& deleter() noexcept { return Deleter_; }
    [[nodiscard]] const Deleter& deleter() const noexcept { return Deleter_; }

private:
    Pointer Ptr_;
    usize Count_;
    Deleter Deleter_;
};

template <typename T, typename Deleter>
void swap(UniquePtr<T, Deleter>& left, UniquePtr<T, Deleter>& right) noexcept {
    left.swap(right);
}

// Returns an empty pointer on OOM (no exceptions).
// Возвращает пустой указатель при нехватке памяти (без исключений).
template <typename T, typename... Args>
[[nodiscard]] UniquePtr<T> make_unique(Args&&... args) noexcept {
    T* object = NewObject<T>(ftl::Forward<Args>(args)...);
    if (object == nullptr) {
        (void)contract::SoftFailure(contract::MakeFailure(
            FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN,
            contract::Kind::Custom, "CONT-PTR-01", "make_unique allocation",
            "make_unique allocation failed; returning empty UniquePtr.",
            "Выделение памяти в make_unique не удалось; возвращён пустой UniquePtr.",
            "Handle the empty UniquePtr or reduce allocation size.",
            "Обработай пустой UniquePtr или уменьши размер выделения.", false));
        return UniquePtr<T>();
    }
    return UniquePtr<T>(object);
}

// Default-constructs count elements; returns empty on OOM or size overflow.
// Создаёт count элементов по умолчанию; пустой указатель при OOM или переполнении.
template <typename T>
[[nodiscard]] UniquePtr<T[]> make_unique_array(usize count) noexcept {
    if (count == 0) {
        return UniquePtr<T[]>();
    }
    T* storage = AllocArray<T>(count);
    if (storage == nullptr) {
        (void)contract::SoftFailure(contract::MakeFailure(
            FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN,
            contract::Kind::Custom, "CONT-PTR-02",
            "make_unique_array allocation",
            "make_unique_array allocation failed; returning empty UniquePtr.",
            "Выделение памяти в make_unique_array не удалось; возвращён пустой UniquePtr.",
            "Handle the empty UniquePtr or reduce allocation size.",
            "Обработай пустой UniquePtr или уменьши размер выделения.", false));
        return UniquePtr<T[]>();
    }
    for (usize index = 0; index < count; ++index) {
        ::new (ftl::Place, static_cast<void*>(storage + index)) T();
    }
    return UniquePtr<T[]>(storage, count);
}

template <typename T>
class WeakPtr;

template <typename T>
class SharedPtr;

// Shared ownership pointer with atomic strong/weak counts.
// Указатель с разделяемым владением и атомарными счётчиками.
template <typename T>
class SharedPtr {
    SF_STATIC_REQUIRE(ptr_detail::IsObjectType<T>::value, "PTR-04",
                      "SharedPtr<T> requires a non-array object type.",
                      "SharedPtr<T> требует тип объекта, не массив.");

public:
    using ElementType = T;
    using Pointer = T*;

    SharedPtr() noexcept : Ptr_(nullptr), Control_(nullptr) {}
    SharedPtr(ftl::NullptrType) noexcept : Ptr_(nullptr), Control_(nullptr) {}
    explicit SharedPtr(T* pointer) noexcept : Ptr_(nullptr), Control_(nullptr) {
        if (pointer == nullptr) {
            return;
        }
        ptr_detail::RawControlBlock<T>* block =
            CreateRawControlBlock(pointer);
        if (block == nullptr) {
            (void)contract::SoftFailure(contract::MakeFailure(
                FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN,
                contract::Kind::Custom, "CONT-PTR-03",
                "SharedPtr control block",
                "SharedPtr control block allocation failed; raw pointer deleted.",
                "Не удалось выделить контрольный блок SharedPtr; сырой указатель удалён.",
                "Check allocation failure before constructing SharedPtr.",
                "Проверь отказ выделения перед созданием SharedPtr.", false));
            DeleteObject(pointer);
            return;
        }
        Ptr_ = pointer;
        Control_ = block;
    }

    SharedPtr(const SharedPtr& other) noexcept
        : Ptr_(other.Ptr_), Control_(other.Control_) {
        if (Control_ != nullptr) {
            Control_->AddStrong();
        }
    }

    SharedPtr(SharedPtr&& other) noexcept
        : Ptr_(other.Ptr_), Control_(other.Control_) {
        other.Ptr_ = nullptr;
        other.Control_ = nullptr;
    }

    ~SharedPtr() noexcept { Release(); }

    SharedPtr& operator=(const SharedPtr& other) noexcept {
        if (this != &other) {
            if (other.Control_ != nullptr) {
                other.Control_->AddStrong();
            }
            Release();
            Ptr_ = other.Ptr_;
            Control_ = other.Control_;
        }
        return *this;
    }

    SharedPtr& operator=(SharedPtr&& other) noexcept {
        if (this != &other) {
            Release();
            Ptr_ = other.Ptr_;
            Control_ = other.Control_;
            other.Ptr_ = nullptr;
            other.Control_ = nullptr;
        }
        return *this;
    }

    SharedPtr& operator=(ftl::NullptrType) noexcept {
        reset();
        return *this;
    }

    void reset(T* pointer = nullptr) noexcept {
        if (pointer == Ptr_) {
            return;
        }
        SharedPtr(pointer).swap(*this);
    }

    void swap(SharedPtr& other) noexcept {
        ftl::Swap(Ptr_, other.Ptr_);
        ftl::Swap(Control_, other.Control_);
    }

    [[nodiscard]] Pointer get() const noexcept { return Ptr_; }
    [[nodiscard]] explicit operator bool() const noexcept {
        return Ptr_ != nullptr;
    }
    [[nodiscard]] T& operator*() const noexcept { return *Ptr_; }
    [[nodiscard]] T* operator->() const noexcept { return Ptr_; }

    [[nodiscard]] u64 use_count() const noexcept {
        return Control_ != nullptr
                   ? static_cast<u64>(Control_->StrongCount())
                   : static_cast<u64>(0u);
    }

    [[nodiscard]] bool unique() const noexcept { return use_count() == 1u; }

private:
    struct AdoptTag {};

    SharedPtr(AdoptTag, T* pointer, ptr_detail::ControlBlock* control) noexcept
        : Ptr_(pointer), Control_(control) {}

    static ptr_detail::RawControlBlock<T>* CreateRawControlBlock(
        T* pointer) noexcept {
        void* raw = AllocBytes(sizeof(ptr_detail::RawControlBlock<T>),
                               alignof(ptr_detail::RawControlBlock<T>));
        if (raw == nullptr) {
            return nullptr;
        }
        return ::new (ftl::Place, raw) ptr_detail::RawControlBlock<T>(pointer);
    }

    void Release() noexcept {
        ptr_detail::ControlBlock* control = Control_;
        Ptr_ = nullptr;
        Control_ = nullptr;
        if (control != nullptr) {
            control->ReleaseStrong();
        }
    }

    T* Ptr_;
    ptr_detail::ControlBlock* Control_;

    friend class WeakPtr<T>;
    template <typename U, typename... Args>
    friend SharedPtr<U> make_shared(Args&&... args) noexcept;
};

template <typename T>
class WeakPtr {
    SF_STATIC_REQUIRE(ptr_detail::IsObjectType<T>::value, "PTR-05",
                      "WeakPtr<T> requires a non-array object type.",
                      "WeakPtr<T> требует тип объекта, не массив.");

public:
    using ElementType = T;
    using Pointer = T*;

    WeakPtr() noexcept : Ptr_(nullptr), Control_(nullptr) {}
    WeakPtr(ftl::NullptrType) noexcept : Ptr_(nullptr), Control_(nullptr) {}

    WeakPtr(const SharedPtr<T>& owner) noexcept
        : Ptr_(nullptr), Control_(nullptr) {
        if (owner.Control_ != nullptr) {
            owner.Control_->AddWeak();
            Ptr_ = owner.Ptr_;
            Control_ = owner.Control_;
        }
    }

    WeakPtr(const WeakPtr& other) noexcept
        : Ptr_(other.Ptr_), Control_(other.Control_) {
        if (Control_ != nullptr) {
            Control_->AddWeak();
        }
    }

    WeakPtr(WeakPtr&& other) noexcept
        : Ptr_(other.Ptr_), Control_(other.Control_) {
        other.Ptr_ = nullptr;
        other.Control_ = nullptr;
    }

    ~WeakPtr() noexcept { Release(); }

    WeakPtr& operator=(const WeakPtr& other) noexcept {
        if (this != &other) {
            if (other.Control_ != nullptr) {
                other.Control_->AddWeak();
            }
            Release();
            Ptr_ = other.Ptr_;
            Control_ = other.Control_;
        }
        return *this;
    }

    WeakPtr& operator=(WeakPtr&& other) noexcept {
        if (this != &other) {
            Release();
            Ptr_ = other.Ptr_;
            Control_ = other.Control_;
            other.Ptr_ = nullptr;
            other.Control_ = nullptr;
        }
        return *this;
    }

    WeakPtr& operator=(const SharedPtr<T>& owner) noexcept {
        if (owner.Control_ == Control_) {
            Ptr_ = owner.Ptr_;
            return *this;
        }
        if (owner.Control_ != nullptr) {
            owner.Control_->AddWeak();
        }
        Release();
        Ptr_ = owner.Ptr_;
        Control_ = owner.Control_;
        return *this;
    }

    void reset() noexcept {
        Release();
        Ptr_ = nullptr;
        Control_ = nullptr;
    }

    void swap(WeakPtr& other) noexcept {
        ftl::Swap(Ptr_, other.Ptr_);
        ftl::Swap(Control_, other.Control_);
    }

    // Returns an empty SharedPtr if expired; never increments from zero.
    // Возвращает пустой SharedPtr, если истёк; никогда не увеличивает с нуля.
    [[nodiscard]] SharedPtr<T> lock() const noexcept {
        if (Control_ == nullptr || !Control_->TryAddStrong()) {
            return SharedPtr<T>();
        }
        return SharedPtr<T>(typename SharedPtr<T>::AdoptTag{}, Ptr_, Control_);
    }

    [[nodiscard]] bool expired() const noexcept {
        return Control_ == nullptr || Control_->Expired();
    }

    [[nodiscard]] u64 use_count() const noexcept {
        return Control_ != nullptr
                   ? static_cast<u64>(Control_->StrongCount())
                   : static_cast<u64>(0u);
    }

private:
    void Release() noexcept {
        ptr_detail::ControlBlock* control = Control_;
        Ptr_ = nullptr;
        Control_ = nullptr;
        if (control != nullptr) {
            control->ReleaseWeak();
        }
    }

    T* Ptr_;
    ptr_detail::ControlBlock* Control_;
};

template <typename T>
void swap(SharedPtr<T>& left, SharedPtr<T>& right) noexcept {
    left.swap(right);
}

template <typename T>
void swap(WeakPtr<T>& left, WeakPtr<T>& right) noexcept {
    left.swap(right);
}

// Single allocation for control block and object; empty on OOM.
// Одно выделение под контрольный блок и объект; пустой указатель при OOM.
template <typename T, typename... Args>
[[nodiscard]] SharedPtr<T> make_shared(Args&&... args) noexcept {
    SF_STATIC_REQUIRE(ptr_detail::IsObjectType<T>::value, "PTR-06",
                      "make_shared requires a non-array object type.",
                      "make_shared требует тип объекта, не массив.");
    SF_STATIC_REQUIRE((alignof(T) & (alignof(T) - 1u)) == 0u, "PTR-07",
                      "Object alignment must be a power of two.",
                      "Выравнивание объекта должно быть степенью двойки.");
    using Block = ptr_detail::MakeSharedControlBlock<T>;
    void* raw = AllocBytes(sizeof(Block), alignof(Block));
    if (raw == nullptr) {
        (void)contract::SoftFailure(contract::MakeFailure(
            FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN,
            contract::Kind::Custom, "CONT-PTR-04", "make_shared allocation",
            "make_shared allocation failed; returning empty SharedPtr.",
            "Выделение памяти в make_shared не удалось; возвращён пустой SharedPtr.",
            "Handle the empty SharedPtr or reduce allocation size.",
            "Обработай пустой SharedPtr или уменьши размер выделения.", false));
        return SharedPtr<T>();
    }
    Block* block = ::new (ftl::Place, raw) Block();
    T* object = ::new (ftl::Place, static_cast<void*>(block->Storage))
        T(ftl::Forward<Args>(args)...);
    return SharedPtr<T>(typename SharedPtr<T>::AdoptTag{}, object, block);
}

template <typename T, typename Deleter = DefaultDelete<T>>
using uniquePtr = UniquePtr<T, Deleter>;
template <typename T>
using sharedPtr = SharedPtr<T>;
template <typename T>
using weakPtr = WeakPtr<T>;

} // namespace ftl::sf

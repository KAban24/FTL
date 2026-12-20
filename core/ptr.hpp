#pragma once

// Release core smart pointers without exceptions or RTTI.
// Базовые умные указатели без исключений и RTTI.
//
// Raw pointers passed to sharedPtr must be allocated with ftl::mt::alloc or
// produced by make_unique/make_shared; defaultDelete destroys and frees them.
// Сырые указатели для sharedPtr должны быть выделены через ftl::mt::alloc или
// получены из make_unique/make_shared; defaultDelete уничтожает и освобождает их.

#include "../types.hpp"
#include "../traits.hpp"
#include "../utility.hpp"
#include "../placement.hpp"
#include "container_detail.hpp"

namespace ftl {

namespace ptr_detail {

template <typename T>
struct IsObjectType
    : ftl::IntegralConstant<bool, !ftl::IsVoidV<T> && !ftl::IsReferenceV<T> &&
                                      !ftl::IsFunctionV<T> &&
                                      !ftl::IsArrayV<T>> {};

// Reference-counted control block with static dispatch through function pointers.
// Контрольный блок со статической диспетчеризацией через указатели на функции.
struct ControlBlock {
    using DestroyFn = void (*)(ControlBlock*) noexcept;

    ftl::mt::Atomic<Uint32> Strong;
    ftl::mt::Atomic<Uint32> Weak;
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

    // CAS loop: weak lock must never resurrect a zero strong count.
    // Цикл CAS: захват weak не может воскресить нулевой счётчик сильных ссылок.
    [[nodiscard]] bool TryAddStrong() noexcept {
        Uint32 current = Strong.load(ftl::mt::MemoryOrder::Relaxed);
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

    [[nodiscard]] Uint32 StrongCount() const noexcept {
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
        if (self->Object != nullptr) {
            self->Object->~T();
            self->Object = nullptr;
        }
    }

    static void DestroyBlockImpl(ControlBlock* control) noexcept {
        RawControlBlock* self = static_cast<RawControlBlock*>(control);
        self->~RawControlBlock();
        core_detail::FreeRaw(static_cast<void*>(self));
    }
};

template <typename T>
struct MakeSharedControlBlock : ControlBlock {
    alignas(T) unsigned char Storage[sizeof(T)];

    MakeSharedControlBlock() noexcept
        : ControlBlock(&DestroyObjectImpl, &DestroyBlockImpl) {}

    T* Object() noexcept {
        return ftl::Launder(reinterpret_cast<T*>(Storage));
    }

    static void DestroyObjectImpl(ControlBlock* control) noexcept {
        MakeSharedControlBlock* self = static_cast<MakeSharedControlBlock*>(control);
        self->Object()->~T();
    }

    static void DestroyBlockImpl(ControlBlock* control) noexcept {
        MakeSharedControlBlock* self = static_cast<MakeSharedControlBlock*>(control);
        self->~MakeSharedControlBlock();
        core_detail::FreeRaw(static_cast<void*>(self));
    }
};

} // namespace ptr_detail

template <typename T>
struct defaultDelete {
    void operator()(T* pointer) const noexcept {
        if (pointer != nullptr) {
            pointer->~T();
            core_detail::FreeRaw(static_cast<void*>(pointer));
        }
    }
};

template <typename T>
struct defaultDelete<T[]> {
    void operator()(T* pointer, Size count) const noexcept {
        if (pointer != nullptr) {
            for (Size i = count; i > 0; --i) {
                pointer[i - 1].~T();
            }
            core_detail::FreeRaw(static_cast<void*>(pointer));
        }
    }
};

// Single-object unique pointer. Move-only; null-safe; reset(get()) is a no-op.
// Уникальный указатель на объект. Только перемещение; безопасен с nullptr;
// reset(get()) ничего не делает.
template <typename T, typename Deleter = defaultDelete<T>>
class uniquePtr {
    static_assert(ptr_detail::IsObjectType<T>::value,
                  "uniquePtr<T> requires a non-array object type");

public:
    using ElementType = T;
    using Pointer = T*;
    using DeleterType = Deleter;

    uniquePtr() noexcept : ptr_(nullptr), deleter_() {}
    uniquePtr(ftl::NullptrType) noexcept : ptr_(nullptr), deleter_() {}
    explicit uniquePtr(Pointer pointer) noexcept : ptr_(pointer), deleter_() {}
    uniquePtr(Pointer pointer, Deleter deleter) noexcept
        : ptr_(pointer), deleter_(ftl::Move(deleter)) {}

    uniquePtr(const uniquePtr&) = delete;
    uniquePtr& operator=(const uniquePtr&) = delete;

    uniquePtr(uniquePtr&& other) noexcept
        : ptr_(other.ptr_), deleter_(ftl::Move(other.deleter_)) {
        other.ptr_ = nullptr;
    }

    uniquePtr& operator=(uniquePtr&& other) noexcept {
        if (this != &other) {
            if (ptr_ != nullptr) {
                deleter_(ptr_);
            }
            ptr_ = other.ptr_;
            deleter_ = ftl::Move(other.deleter_);
            other.ptr_ = nullptr;
        }
        return *this;
    }

    ~uniquePtr() noexcept {
        if (ptr_ != nullptr) {
            deleter_(ptr_);
        }
    }

    [[nodiscard]] Pointer get() const noexcept { return ptr_; }
    [[nodiscard]] explicit operator bool() const noexcept { return ptr_ != nullptr; }
    [[nodiscard]] T& operator*() const noexcept { return *ptr_; }
    [[nodiscard]] T* operator->() const noexcept { return ptr_; }

    [[nodiscard]] Pointer release() noexcept {
        Pointer pointer = ptr_;
        ptr_ = nullptr;
        return pointer;
    }

    void reset(Pointer pointer = nullptr) noexcept {
        if (pointer == ptr_) {
            return;
        }
        Pointer old = ptr_;
        ptr_ = pointer;
        if (old != nullptr) {
            deleter_(old);
        }
    }

    void swap(uniquePtr& other) noexcept {
        ftl::Swap(ptr_, other.ptr_);
        ftl::Swap(deleter_, other.deleter_);
    }

    [[nodiscard]] Deleter& deleter() noexcept { return deleter_; }
    [[nodiscard]] const Deleter& deleter() const noexcept { return deleter_; }

private:
    Pointer ptr_;
    Deleter deleter_;
};

// Array unique pointer carrying element count; owns elements via Deleter(T*, Size).
// Уникальный указатель на массив с размером; владеет элементами через
// Deleter(T*, Size).
template <typename T, typename Deleter>
class uniquePtr<T[], Deleter> {
    static_assert(ptr_detail::IsObjectType<T>::value,
                  "uniquePtr<T[]> requires a non-array element type");

public:
    using ElementType = T;
    using Pointer = T*;
    using DeleterType = Deleter;

    uniquePtr() noexcept : ptr_(nullptr), count_(0), deleter_() {}
    uniquePtr(ftl::NullptrType) noexcept : ptr_(nullptr), count_(0), deleter_() {}
    uniquePtr(Pointer pointer, Size count) noexcept
        : ptr_(pointer), count_(count), deleter_() {}
    uniquePtr(Pointer pointer, Size count, Deleter deleter) noexcept
        : ptr_(pointer), count_(count), deleter_(ftl::Move(deleter)) {}

    uniquePtr(const uniquePtr&) = delete;
    uniquePtr& operator=(const uniquePtr&) = delete;

    uniquePtr(uniquePtr&& other) noexcept
        : ptr_(other.ptr_), count_(other.count_),
          deleter_(ftl::Move(other.deleter_)) {
        other.ptr_ = nullptr;
        other.count_ = 0;
    }

    uniquePtr& operator=(uniquePtr&& other) noexcept {
        if (this != &other) {
            if (ptr_ != nullptr) {
                deleter_(ptr_, count_);
            }
            ptr_ = other.ptr_;
            count_ = other.count_;
            deleter_ = ftl::Move(other.deleter_);
            other.ptr_ = nullptr;
            other.count_ = 0;
        }
        return *this;
    }

    ~uniquePtr() noexcept {
        if (ptr_ != nullptr) {
            deleter_(ptr_, count_);
        }
    }

    [[nodiscard]] Pointer get() const noexcept { return ptr_; }
    [[nodiscard]] Size size() const noexcept { return count_; }
    [[nodiscard]] explicit operator bool() const noexcept { return ptr_ != nullptr; }
    [[nodiscard]] T& operator[](Size index) const noexcept { return ptr_[index]; }

    [[nodiscard]] Pointer release() noexcept {
        Pointer pointer = ptr_;
        ptr_ = nullptr;
        count_ = 0;
        return pointer;
    }

    void reset(Pointer pointer = nullptr, Size count = 0) noexcept {
        if (pointer == ptr_ && count == count_) {
            return;
        }
        Pointer oldPointer = ptr_;
        Size oldCount = count_;
        ptr_ = pointer;
        count_ = count;
        if (oldPointer != nullptr) {
            deleter_(oldPointer, oldCount);
        }
    }

    void swap(uniquePtr& other) noexcept {
        ftl::Swap(ptr_, other.ptr_);
        ftl::Swap(count_, other.count_);
        ftl::Swap(deleter_, other.deleter_);
    }

    [[nodiscard]] Deleter& deleter() noexcept { return deleter_; }
    [[nodiscard]] const Deleter& deleter() const noexcept { return deleter_; }

private:
    Pointer ptr_;
    Size count_;
    Deleter deleter_;
};

template <typename T, typename Deleter>
void swap(uniquePtr<T, Deleter>& left, uniquePtr<T, Deleter>& right) noexcept {
    left.swap(right);
}

// Returns an empty pointer on OOM or size overflow.
// Возвращает пустой указатель при OOM или переполнении размера.
template <typename T, typename... Args>
[[nodiscard]] uniquePtr<T> make_unique(Args&&... args) noexcept {
    static_assert(ptr_detail::IsObjectType<T>::value,
                  "make_unique requires a non-array object type");
    void* raw = core_detail::AllocRaw(sizeof(T), alignof(T));
    if (raw == nullptr) {
        return uniquePtr<T>();
    }
    T* object = ::new (ftl::Place, raw) T(ftl::Forward<Args>(args)...);
    return uniquePtr<T>(object);
}

// Default-constructs count elements; returns empty on OOM or size overflow.
// Создаёт count элементов по умолчанию; пустой указатель при OOM или переполнении.
template <typename T>
[[nodiscard]] uniquePtr<T[]> make_unique_array(Size count) noexcept {
    static_assert(ptr_detail::IsObjectType<T>::value,
                  "make_unique_array requires a non-array object type");
    if (count == 0) {
        return uniquePtr<T[]>();
    }
    T* storage = core_detail::AllocStorage<T>(count);
    if (storage == nullptr) {
        return uniquePtr<T[]>();
    }
    for (Size index = 0; index < count; ++index) {
        ::new (ftl::Place, static_cast<void*>(storage + index)) T();
    }
    return uniquePtr<T[]>(storage, count);
}

template <typename T>
class weakPtr;

template <typename T>
class sharedPtr {
    static_assert(ptr_detail::IsObjectType<T>::value,
                  "sharedPtr<T> requires a non-array object type");

public:
    using ElementType = T;
    using Pointer = T*;

    sharedPtr() noexcept : ptr_(nullptr), control_(nullptr) {}
    sharedPtr(ftl::NullptrType) noexcept : ptr_(nullptr), control_(nullptr) {}

    explicit sharedPtr(T* pointer) noexcept : ptr_(nullptr), control_(nullptr) {
        if (pointer == nullptr) {
            return;
        }
        void* raw = core_detail::AllocRaw(
            sizeof(ptr_detail::RawControlBlock<T>),
            alignof(ptr_detail::RawControlBlock<T>));
        if (raw == nullptr) {
            defaultDelete<T>{}(pointer);
            return;
        }
        ptr_detail::RawControlBlock<T>* block =
            ::new (ftl::Place, raw) ptr_detail::RawControlBlock<T>(pointer);
        ptr_ = pointer;
        control_ = block;
    }

    sharedPtr(const sharedPtr& other) noexcept
        : ptr_(other.ptr_), control_(other.control_) {
        if (control_ != nullptr) {
            control_->AddStrong();
        }
    }

    sharedPtr(sharedPtr&& other) noexcept
        : ptr_(other.ptr_), control_(other.control_) {
        other.ptr_ = nullptr;
        other.control_ = nullptr;
    }

    ~sharedPtr() noexcept { Release(); }

    sharedPtr& operator=(const sharedPtr& other) noexcept {
        if (this != &other) {
            if (other.control_ != nullptr) {
                other.control_->AddStrong();
            }
            Release();
            ptr_ = other.ptr_;
            control_ = other.control_;
        }
        return *this;
    }

    sharedPtr& operator=(sharedPtr&& other) noexcept {
        if (this != &other) {
            Release();
            ptr_ = other.ptr_;
            control_ = other.control_;
            other.ptr_ = nullptr;
            other.control_ = nullptr;
        }
        return *this;
    }

    sharedPtr& operator=(ftl::NullptrType) noexcept {
        reset();
        return *this;
    }

    void reset(T* pointer = nullptr) noexcept {
        if (pointer == ptr_) {
            return;
        }
        sharedPtr replacement(pointer);
        replacement.swap(*this);
    }

    void swap(sharedPtr& other) noexcept {
        ftl::Swap(ptr_, other.ptr_);
        ftl::Swap(control_, other.control_);
    }

    [[nodiscard]] Pointer get() const noexcept { return ptr_; }
    [[nodiscard]] explicit operator bool() const noexcept { return ptr_ != nullptr; }
    [[nodiscard]] T& operator*() const noexcept { return *ptr_; }
    [[nodiscard]] T* operator->() const noexcept { return ptr_; }

    [[nodiscard]] Uint64 use_count() const noexcept {
        return control_ != nullptr
                   ? static_cast<Uint64>(control_->StrongCount())
                   : static_cast<Uint64>(0u);
    }

    [[nodiscard]] bool unique() const noexcept { return use_count() == 1u; }

private:
    struct AdoptTag {};

    sharedPtr(AdoptTag, T* pointer, ptr_detail::ControlBlock* control) noexcept
        : ptr_(pointer), control_(control) {}

    void Release() noexcept {
        ptr_detail::ControlBlock* control = control_;
        ptr_ = nullptr;
        control_ = nullptr;
        if (control != nullptr) {
            control->ReleaseStrong();
        }
    }

    T* ptr_;
    ptr_detail::ControlBlock* control_;

    friend class weakPtr<T>;
    template <typename U, typename... Args>
    friend sharedPtr<U> make_shared(Args&&... args) noexcept;
};

template <typename T>
class weakPtr {
    static_assert(ptr_detail::IsObjectType<T>::value,
                  "weakPtr<T> requires a non-array object type");

public:
    using ElementType = T;
    using Pointer = T*;

    weakPtr() noexcept : ptr_(nullptr), control_(nullptr) {}
    weakPtr(ftl::NullptrType) noexcept : ptr_(nullptr), control_(nullptr) {}

    weakPtr(const sharedPtr<T>& owner) noexcept
        : ptr_(nullptr), control_(nullptr) {
        if (owner.control_ != nullptr) {
            owner.control_->AddWeak();
            ptr_ = owner.ptr_;
            control_ = owner.control_;
        }
    }

    weakPtr(const weakPtr& other) noexcept
        : ptr_(other.ptr_), control_(other.control_) {
        if (control_ != nullptr) {
            control_->AddWeak();
        }
    }

    weakPtr(weakPtr&& other) noexcept
        : ptr_(other.ptr_), control_(other.control_) {
        other.ptr_ = nullptr;
        other.control_ = nullptr;
    }

    ~weakPtr() noexcept { Release(); }

    weakPtr& operator=(const weakPtr& other) noexcept {
        if (this != &other) {
            if (other.control_ != nullptr) {
                other.control_->AddWeak();
            }
            Release();
            ptr_ = other.ptr_;
            control_ = other.control_;
        }
        return *this;
    }

    weakPtr& operator=(weakPtr&& other) noexcept {
        if (this != &other) {
            Release();
            ptr_ = other.ptr_;
            control_ = other.control_;
            other.ptr_ = nullptr;
            other.control_ = nullptr;
        }
        return *this;
    }

    weakPtr& operator=(const sharedPtr<T>& owner) noexcept {
        if (owner.control_ == control_) {
            ptr_ = owner.ptr_;
            return *this;
        }
        if (owner.control_ != nullptr) {
            owner.control_->AddWeak();
        }
        Release();
        ptr_ = owner.ptr_;
        control_ = owner.control_;
        return *this;
    }

    void reset() noexcept {
        Release();
        ptr_ = nullptr;
        control_ = nullptr;
    }

    void swap(weakPtr& other) noexcept {
        ftl::Swap(ptr_, other.ptr_);
        ftl::Swap(control_, other.control_);
    }

    // Returns an empty sharedPtr if expired; never increments from zero.
    // Возвращает пустой sharedPtr, если истёк; никогда не увеличивает с нуля.
    [[nodiscard]] sharedPtr<T> lock() const noexcept {
        if (control_ == nullptr || !control_->TryAddStrong()) {
            return sharedPtr<T>();
        }
        return sharedPtr<T>(typename sharedPtr<T>::AdoptTag{}, ptr_, control_);
    }

    [[nodiscard]] bool expired() const noexcept {
        return control_ == nullptr || control_->Expired();
    }

    [[nodiscard]] Uint64 use_count() const noexcept {
        return control_ != nullptr
                   ? static_cast<Uint64>(control_->StrongCount())
                   : static_cast<Uint64>(0u);
    }

private:
    void Release() noexcept {
        ptr_detail::ControlBlock* control = control_;
        ptr_ = nullptr;
        control_ = nullptr;
        if (control != nullptr) {
            control->ReleaseWeak();
        }
    }

    T* ptr_;
    ptr_detail::ControlBlock* control_;
};

template <typename T>
void swap(sharedPtr<T>& left, sharedPtr<T>& right) noexcept {
    left.swap(right);
}

template <typename T>
void swap(weakPtr<T>& left, weakPtr<T>& right) noexcept {
    left.swap(right);
}

// Single allocation for control block and object; empty on OOM.
// Одно выделение под контрольный блок и объект; пустой указатель при OOM.
template <typename T, typename... Args>
[[nodiscard]] sharedPtr<T> make_shared(Args&&... args) noexcept {
    static_assert(ptr_detail::IsObjectType<T>::value,
                  "make_shared requires a non-array object type");
    using Block = ptr_detail::MakeSharedControlBlock<T>;
    void* raw = core_detail::AllocRaw(sizeof(Block), alignof(Block));
    if (raw == nullptr) {
        return sharedPtr<T>();
    }
    Block* block = ::new (ftl::Place, raw) Block();
    T* object = ::new (ftl::Place, static_cast<void*>(block->Storage))
        T(ftl::Forward<Args>(args)...);
    return sharedPtr<T>(typename sharedPtr<T>::AdoptTag{}, object, block);
}

} // namespace ftl

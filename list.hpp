#pragma once

// List<T> doubly linked list with allocator-backed nodes.
// List<T> двусвязный список с узлами в аллокаторе.

#include "container_base.hpp"
#include "checks.hpp"
#include "config.hpp"
#include "diagnostics.hpp"
#include "types.hpp"

#include "placement.hpp"
#include "traits.hpp"
#include "utility.hpp"

namespace ftl::sf {
template <typename T>
class List {
    struct Node {
        T value;
        Node* prev;
        Node* next;

        template <typename... Args>
        explicit Node(Node* previous, Node* following, Args&&... args) noexcept
            : value(ftl::Forward<Args>(args)...),
              prev(previous),
              next(following) {}
    };

public:
    SF_STATIC_REQUIRE(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
        "CONT-18",
        "List value type must be an object type (no references/void).",
        "Тип значения List должен быть объектным (не ссылка и не void).");

    using ValueType = T;
    using SizeType = usize;

    template <bool IsConst>
    class BasicIterator {
    public:
        using NodePtr =
            typename ftl::Conditional<IsConst, const Node*, Node*>::type;
        using ValueRef =
            typename ftl::Conditional<IsConst, const T&, T&>::type;
        using ValuePtr =
            typename ftl::Conditional<IsConst, const T*, T*>::type;

        BasicIterator() noexcept : node_(nullptr) {}
        explicit BasicIterator(NodePtr node) noexcept : node_(node) {}

        ValueRef operator*() const noexcept { return node_->value; }
        ValuePtr operator->() const noexcept { return &node_->value; }

        BasicIterator& operator++() noexcept {
            node_ = node_->next;
            return *this;
        }

        BasicIterator operator++(int) noexcept {
            BasicIterator copy(*this);
            node_ = node_->next;
            return copy;
        }

        BasicIterator& operator--() noexcept {
            node_ = node_->prev;
            return *this;
        }

        bool operator==(const BasicIterator& other) const noexcept {
            return node_ == other.node_;
        }

        bool operator!=(const BasicIterator& other) const noexcept {
            return node_ != other.node_;
        }

    private:
        friend class List;
        NodePtr node_;
    };

    using Iterator = BasicIterator<false>;
    using ConstIterator = BasicIterator<true>;

    List() noexcept = default;

    List(const List& other) noexcept {
        other.DebugTouch("copy");
        (void)CopyFrom(other);
    }

    List(List&& other) noexcept
        : head_(other.head_), tail_(other.tail_), size_(other.size_) {
        other.head_ = nullptr;
        other.tail_ = nullptr;
        other.size_ = 0;
        FTL_SF_DEBUG_TAKE(other);
    }

    ~List() noexcept {
        DebugTouch("destroy");
        clear();
    }

    List& operator=(const List& other) noexcept {
        DebugTouch("copy assign");
        if (this == &other) {
            return *this;
        }
        other.DebugTouch("copy assign");
        List copy;
        if (!copy.CopyFrom(other)) {
            return *this;
        }
        swap(copy);
        FTL_SF_DEBUG_TAKE(copy);
        FTL_SF_DEBUG_CLAIM();
        return *this;
    }

    List& operator=(List&& other) noexcept {
        DebugTouch("move assign");
        if (this == &other) {
            return *this;
        }
        clear();
        head_ = other.head_;
        tail_ = other.tail_;
        size_ = other.size_;
        other.head_ = nullptr;
        other.tail_ = nullptr;
        other.size_ = 0;
        FTL_SF_DEBUG_TAKE(other);
        FTL_SF_DEBUG_CLAIM();
        return *this;
    }

#ifndef NDEBUG
    void DebugDetachOwner() noexcept { FTL_SF_DEBUG_FORGET(); }
#endif

    usize size() const noexcept { DebugTouch("size"); return size_; }
    bool empty() const noexcept { DebugTouch("empty"); return size_ == 0; }

    bool push_back(const T& value) noexcept {
        DebugTouch("push_back");
        return emplace_back(value);
    }

    bool push_back(T&& value) noexcept {
        DebugTouch("push_back");
        return emplace_back(ftl::Move(value));
    }

    template <typename... Args>
    bool emplace_back(Args&&... args) noexcept {
        DebugTouch("emplace_back");
        Node* node = CreateNode(tail_, nullptr, ftl::Forward<Args>(args)...);
        if (node == nullptr) {
            return false;
        }
        if (tail_ != nullptr) {
            tail_->next = node;
        } else {
            head_ = node;
        }
        tail_ = node;
        ++size_;
        return true;
    }

    bool push_front(const T& value) noexcept {
        DebugTouch("push_front");
        return emplace_front(value);
    }

    bool push_front(T&& value) noexcept {
        DebugTouch("push_front");
        return emplace_front(ftl::Move(value));
    }

    template <typename... Args>
    bool emplace_front(Args&&... args) noexcept {
        DebugTouch("emplace_front");
        Node* node = CreateNode(nullptr, head_, ftl::Forward<Args>(args)...);
        if (node == nullptr) {
            return false;
        }
        if (head_ != nullptr) {
            head_->prev = node;
        } else {
            tail_ = node;
        }
        head_ = node;
        ++size_;
        return true;
    }

    bool pop_back() noexcept {
        DebugTouch("pop_back");
        if (tail_ == nullptr) {
            return false;
        }
        Node* node = tail_;
        tail_ = node->prev;
        if (tail_ != nullptr) {
            tail_->next = nullptr;
        } else {
            head_ = nullptr;
        }
        DestroyNode(node);
        --size_;
        return true;
    }

    bool pop_front() noexcept {
        DebugTouch("pop_front");
        if (head_ == nullptr) {
            return false;
        }
        Node* node = head_;
        head_ = node->next;
        if (head_ != nullptr) {
            head_->prev = nullptr;
        } else {
            tail_ = nullptr;
        }
        DestroyNode(node);
        --size_;
        return true;
    }

    T& front() noexcept {
        DebugTouch("front");
        if constexpr (kBoundsChecks) {
            if (head_ == nullptr) {
                FTL_SF_DETAIL_BOUNDS_FAILURE("CONT-19",
                    "List front() on empty list.", "List front() на пустом списке.");
                return detail::OutOfBoundsSink<T>();
            }
        }
        return head_->value;
    }

    const T& front() const noexcept {
        DebugTouch("front");
        if constexpr (kBoundsChecks) {
            if (head_ == nullptr) {
                FTL_SF_DETAIL_BOUNDS_FAILURE("CONT-19R",
                    "List front() on empty list.", "List front() на пустом списке.");
                return detail::OutOfBoundsConstSink<T>();
            }
        }
        return head_->value;
    }

    T& back() noexcept {
        DebugTouch("back");
        if constexpr (kBoundsChecks) {
            if (tail_ == nullptr) {
                FTL_SF_DETAIL_BOUNDS_FAILURE("CONT-20",
                    "List back() on empty list.", "List back() на пустом списке.");
                return detail::OutOfBoundsSink<T>();
            }
        }
        return tail_->value;
    }

    const T& back() const noexcept {
        DebugTouch("back");
        if constexpr (kBoundsChecks) {
            if (tail_ == nullptr) {
                FTL_SF_DETAIL_BOUNDS_FAILURE("CONT-20R",
                    "List back() on empty list.", "List back() на пустом списке.");
                return detail::OutOfBoundsConstSink<T>();
            }
        }
        return tail_->value;
    }

    void clear() noexcept {
        DebugTouch("clear");
        Node* node = head_;
        while (node != nullptr) {
            Node* next = node->next;
            DestroyNode(node);
            node = next;
        }
        head_ = nullptr;
        tail_ = nullptr;
        size_ = 0;
    }

    Iterator begin() noexcept { DebugTouch("begin"); return Iterator(head_); }
    ConstIterator begin() const noexcept { DebugTouch("begin"); return ConstIterator(head_); }
    Iterator end() noexcept { DebugTouch("end"); return Iterator(nullptr); }
    ConstIterator end() const noexcept { DebugTouch("end"); return ConstIterator(nullptr); }

    Iterator erase(Iterator position) noexcept {
        DebugTouch("erase");
        Node* node = position.node_;
        return Iterator(EraseNode(node));
    }

    void swap(List& other) noexcept {
        DebugTouch("swap");
        other.DebugTouch("swap");
        Node* temporary = head_;
        head_ = other.head_;
        other.head_ = temporary;
        temporary = tail_;
        tail_ = other.tail_;
        other.tail_ = temporary;
        usize temporarySize = size_;
        size_ = other.size_;
        other.size_ = temporarySize;
        FTL_SF_DEBUG_SWAP(other);
    }

private:
    void DebugTouch(const char* operation) const noexcept {
        FTL_SF_DEBUG_TOUCH(List, operation);
    }

    template <typename... Args>
    static Node* CreateNode(Node* prev, Node* next, Args&&... args) noexcept {
        Node* raw = detail::AllocStorage<Node>(1);
        if (raw == nullptr) {
            return nullptr;
        }
        return ::new (ftl::Place, static_cast<void*>(raw))
            Node(prev, next, ftl::Forward<Args>(args)...);
    }

    static void DestroyNode(Node* node) noexcept {
        if (node == nullptr) {
            return;
        }
        node->value.~T();
        detail::PoisonMemory(&node->value, sizeof(T));
        detail::PoisonMemory(node, sizeof(Node));
        FreeArray(node);
    }

    Node* EraseNode(Node* node) noexcept {
        if (node == nullptr) {
            return nullptr;
        }
        Node* next = node->next;
        if (node->prev != nullptr) {
            node->prev->next = node->next;
        } else {
            head_ = node->next;
        }
        if (node->next != nullptr) {
            node->next->prev = node->prev;
        } else {
            tail_ = node->prev;
        }
        DestroyNode(node);
        --size_;
        return next;
    }

    bool CopyFrom(const List& other) noexcept {
        clear();
        for (ConstIterator it = other.begin(); it != other.end(); ++it) {
            if (!push_back(*it)) {
                clear();
                return false;
            }
        }
        return true;
    }

    Node* head_ = nullptr;
    Node* tail_ = nullptr;
    usize size_ = 0;
    FTL_SF_DEBUG_OWNER_FIELD
};
template <typename T>
struct IsSfContainer<List<T>> : ftl::TrueType {};

template <typename T>
using list = List<T>;

} // namespace ftl::sf

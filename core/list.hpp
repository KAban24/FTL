#pragma once

// Release core doubly linked list with allocator-backed nodes.
// Базовый двусвязный список с узлами в аллокаторе.

#include "../types.hpp"
#include "../traits.hpp"
#include "../utility.hpp"
#include "../placement.hpp"
#include "container_detail.hpp"

namespace ftl {

template <typename T>
class list {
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
    static_assert(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
                  "list value type must be an object type");

    using ValueType = T;
    using SizeType = Size;

    template <bool IsConst>
    class BasicIterator {
    public:
        using NodePtr =
            typename ftl::Conditional<IsConst, const Node*, Node*>::Type;
        using ValueRef =
            typename ftl::Conditional<IsConst, const T&, T&>::Type;
        using ValuePtr =
            typename ftl::Conditional<IsConst, const T*, T*>::Type;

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
        friend class list;
        NodePtr node_;
    };

    using Iterator = BasicIterator<false>;
    using ConstIterator = BasicIterator<true>;

    list() noexcept = default;

    list(const list& other) noexcept {
        other.DebugTouch("copy");
        (void)CopyFrom(other);
    }

    list(list&& other) noexcept
        : head_(other.head_), tail_(other.tail_), size_(other.size_) {
        other.head_ = nullptr;
        other.tail_ = nullptr;
        other.size_ = 0;
        FTL_CORE_DEBUG_TAKE(other);
    }

    ~list() noexcept {
        DebugTouch("destroy");
        clear();
    }

    list& operator=(const list& other) noexcept {
        DebugTouch("copy assign");
        if (this == &other) {
            return *this;
        }
        other.DebugTouch("copy assign");
        list copy;
        if (!copy.CopyFrom(other)) {
            return *this;
        }
        swap(copy);
        FTL_CORE_DEBUG_TAKE(copy);
        FTL_CORE_DEBUG_CLAIM();
        return *this;
    }

    list& operator=(list&& other) noexcept {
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
        FTL_CORE_DEBUG_TAKE(other);
        FTL_CORE_DEBUG_CLAIM();
        return *this;
    }

#ifndef NDEBUG
    void DebugDetachOwner() noexcept { FTL_CORE_DEBUG_FORGET(); }
#endif

    Size size() const noexcept { DebugTouch("size"); return size_; }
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

    T& front() noexcept { DebugTouch("front"); return head_->value; }
    const T& front() const noexcept { DebugTouch("front"); return head_->value; }
    T& back() noexcept { DebugTouch("back"); return tail_->value; }
    const T& back() const noexcept { DebugTouch("back"); return tail_->value; }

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
        return Iterator(EraseNode(position.node_));
    }

    void swap(list& other) noexcept {
        DebugTouch("swap");
        other.DebugTouch("swap");
        Node* temporary = head_;
        head_ = other.head_;
        other.head_ = temporary;
        temporary = tail_;
        tail_ = other.tail_;
        other.tail_ = temporary;
        Size temporarySize = size_;
        size_ = other.size_;
        other.size_ = temporarySize;
        FTL_CORE_DEBUG_SWAP(other);
    }

private:
    void DebugTouch(const char* operation) const noexcept {
        FTL_CORE_DEBUG_TOUCH(List, operation);
    }

    template <typename... Args>
    static Node* CreateNode(Node* previous, Node* following,
                            Args&&... args) noexcept {
        Node* raw = core_detail::AllocStorage<Node>(1);
        if (raw == nullptr) {
            return nullptr;
        }
        return ::new (ftl::Place, static_cast<void*>(raw))
            Node(previous, following, ftl::Forward<Args>(args)...);
    }

    static void DestroyNode(Node* node) noexcept {
        if (node == nullptr) {
            return;
        }
        node->~Node();
        core_detail::FreeStorage(node);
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

    bool CopyFrom(const list& other) noexcept {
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
    Size size_ = 0;
    FTL_CORE_DEBUG_OWNER_FIELD
};

} // namespace ftl

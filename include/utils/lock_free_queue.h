#pragma once

#include <atomic>
#include <memory>

namespace matching_engine {

template<typename T>
class LockFreeQueue {
private:
    struct Node {
        std::atomic<T*> data{nullptr};
        std::atomic<Node*> next{nullptr};
    };

    std::atomic<Node*> head_;
    std::atomic<Node*> tail_;

public:
    LockFreeQueue() {
        Node* dummy = new Node;
        head_.store(dummy);
        tail_.store(dummy);
    }

    ~LockFreeQueue() {
        // Clean up remaining nodes
        while (Node* old_head = head_.load()) {
            head_.store(old_head->next);
            delete old_head;
        }
    }

    // Non-copyable and non-movable
    LockFreeQueue(const LockFreeQueue&) = delete;
    LockFreeQueue& operator=(const LockFreeQueue&) = delete;
    LockFreeQueue(LockFreeQueue&&) = delete;
    LockFreeQueue& operator=(LockFreeQueue&&) = delete;

    void enqueue(T item) {
        Node* new_node = new Node;
        T* data = new T(std::move(item));
        new_node->data.store(data);

        Node* prev_tail = tail_.exchange(new_node);
        prev_tail->next.store(new_node);
    }

    bool dequeue(T& result) {
        Node* head = head_.load();
        Node* next = head->next.load();

        if (next == nullptr) {
            return false; // Queue is empty
        }

        T* data = next->data.load();
        if (data == nullptr) {
            return false; // Another thread got this item
        }

        // Try to claim the data
        if (!next->data.compare_exchange_strong(data, nullptr)) {
            return false; // Another thread got this item
        }

        result = *data;
        delete data;

        // Try to move head forward
        head_.compare_exchange_weak(head, next);
        delete head; // Safe to delete old head

        return true;
    }

    bool empty() const {
        Node* head = head_.load();
        Node* next = head->next.load();
        return next == nullptr;
    }
};

// Specialized version for pointers to avoid extra allocation
template<typename T>
class LockFreeQueue<T*> {
private:
    struct Node {
        std::atomic<T*> data{nullptr};
        std::atomic<Node*> next{nullptr};
    };

    std::atomic<Node*> head_;
    std::atomic<Node*> tail_;

public:
    LockFreeQueue() {
        Node* dummy = new Node;
        head_.store(dummy);
        tail_.store(dummy);
    }

    ~LockFreeQueue() {
        while (Node* old_head = head_.load()) {
            head_.store(old_head->next);
            delete old_head;
        }
    }

    LockFreeQueue(const LockFreeQueue&) = delete;
    LockFreeQueue& operator=(const LockFreeQueue&) = delete;

    void enqueue(T* item) {
        Node* new_node = new Node;
        new_node->data.store(item);

        Node* prev_tail = tail_.exchange(new_node);
        prev_tail->next.store(new_node);
    }

    bool dequeue(T*& result) {
        Node* head = head_.load();
        Node* next = head->next.load();

        if (next == nullptr) {
            return false;
        }

        T* data = next->data.load();
        if (data == nullptr) {
            return false;
        }

        if (!next->data.compare_exchange_strong(data, nullptr)) {
            return false;
        }

        result = data;
        head_.compare_exchange_weak(head, next);
        delete head;

        return true;
    }

    bool empty() const {
        Node* head = head_.load();
        Node* next = head->next.load();
        return next == nullptr;
    }
};

} // namespace matching_engine

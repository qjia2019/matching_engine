#pragma once

#include <memory>
#include <vector>
#include <atomic>
#include <cstddef>

namespace matching_engine {

template<typename T, size_t BlockSize = 4096>
class MemoryPool {
private:
    struct FreeNode {
        FreeNode* next;
    };

    struct Block {
        alignas(T) char data[BlockSize];
        Block* next;
    };

    std::atomic<FreeNode*> free_list_{nullptr};
    std::atomic<Block*> blocks_{nullptr};
    std::atomic<size_t> objects_per_block_;

    static constexpr size_t calculate_objects_per_block() {
        return BlockSize / sizeof(T);
    }

    void allocate_new_block() {
        Block* new_block = new Block;
        new_block->next = blocks_.load();
        
        // Initialize free list for this block
        const size_t objects_count = calculate_objects_per_block();
        char* ptr = new_block->data;
        
        for (size_t i = 0; i < objects_count - 1; ++i) {
            reinterpret_cast<FreeNode*>(ptr)->next = 
                reinterpret_cast<FreeNode*>(ptr + sizeof(T));
            ptr += sizeof(T);
        }
        reinterpret_cast<FreeNode*>(ptr)->next = nullptr;

        // Atomically update the free list
        FreeNode* old_free = free_list_.load();
        do {
            reinterpret_cast<FreeNode*>(ptr)->next = old_free;
        } while (!free_list_.compare_exchange_weak(old_free, 
                 reinterpret_cast<FreeNode*>(new_block->data)));

        // Update blocks list
        while (!blocks_.compare_exchange_weak(new_block->next, new_block)) {
            new_block->next = blocks_.load();
        }
    }

public:
    MemoryPool() : objects_per_block_(calculate_objects_per_block()) {
        static_assert(sizeof(T) >= sizeof(FreeNode*), 
                      "Type T must be at least as large as a pointer");
        static_assert(BlockSize >= sizeof(T), 
                      "BlockSize must be at least as large as sizeof(T)");
        allocate_new_block();
    }

    ~MemoryPool() {
        Block* current = blocks_.load();
        while (current) {
            Block* next = current->next;
            delete current;
            current = next;
        }
    }

    // Non-copyable and non-movable
    MemoryPool(const MemoryPool&) = delete;
    MemoryPool& operator=(const MemoryPool&) = delete;
    MemoryPool(MemoryPool&&) = delete;
    MemoryPool& operator=(MemoryPool&&) = delete;

    T* allocate() {
        FreeNode* node = free_list_.load();
        
        while (node != nullptr) {
            if (free_list_.compare_exchange_weak(node, node->next)) {
                return reinterpret_cast<T*>(node);
            }
        }

        // No free nodes available, allocate new block
        allocate_new_block();
        
        // Try again
        node = free_list_.load();
        while (node != nullptr) {
            if (free_list_.compare_exchange_weak(node, node->next)) {
                return reinterpret_cast<T*>(node);
            }
        }

        // Fallback to regular allocation if pool is exhausted
        return new T;
    }

    void deallocate(T* ptr) {
        if (ptr == nullptr) return;

        FreeNode* node = reinterpret_cast<FreeNode*>(ptr);
        node->next = free_list_.load();
        
        while (!free_list_.compare_exchange_weak(node->next, node)) {
            // Retry
        }
    }

    template<typename... Args>
    T* construct(Args&&... args) {
        T* ptr = allocate();
        try {
            new (ptr) T(std::forward<Args>(args)...);
            return ptr;
        } catch (...) {
            deallocate(ptr);
            throw;
        }
    }

    void destroy(T* ptr) {
        if (ptr) {
            ptr->~T();
            deallocate(ptr);
        }
    }
};

// RAII wrapper for memory pool objects
template<typename T, typename Pool>
class PoolPtr {
private:
    T* ptr_;
    Pool* pool_;

public:
    PoolPtr(T* ptr, Pool* pool) : ptr_(ptr), pool_(pool) {}
    
    ~PoolPtr() {
        if (ptr_ && pool_) {
            pool_->destroy(ptr_);
        }
    }

    // Move semantics
    PoolPtr(PoolPtr&& other) noexcept : ptr_(other.ptr_), pool_(other.pool_) {
        other.ptr_ = nullptr;
        other.pool_ = nullptr;
    }

    PoolPtr& operator=(PoolPtr&& other) noexcept {
        if (this != &other) {
            if (ptr_ && pool_) {
                pool_->destroy(ptr_);
            }
            ptr_ = other.ptr_;
            pool_ = other.pool_;
            other.ptr_ = nullptr;
            other.pool_ = nullptr;
        }
        return *this;
    }

    // Delete copy semantics
    PoolPtr(const PoolPtr&) = delete;
    PoolPtr& operator=(const PoolPtr&) = delete;

    T* get() const { return ptr_; }
    T& operator*() const { return *ptr_; }
    T* operator->() const { return ptr_; }
    explicit operator bool() const { return ptr_ != nullptr; }

    T* release() {
        T* temp = ptr_;
        ptr_ = nullptr;
        return temp;
    }
};

} // namespace matching_engine

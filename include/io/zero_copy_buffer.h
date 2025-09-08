#pragma once

#include <cstddef>
#include <cstring>
#include <atomic>
#include <memory>

namespace matching_engine {

// Ring buffer for zero-copy I/O operations
class ZeroCopyBuffer {
private:
    char* buffer_;
    size_t capacity_;
    std::atomic<size_t> write_pos_{0};
    std::atomic<size_t> read_pos_{0};
    
    // Cache line padding to avoid false sharing
    static constexpr size_t CACHE_LINE_SIZE = 64;
    alignas(CACHE_LINE_SIZE) std::atomic<size_t> cached_read_pos_{0};
    alignas(CACHE_LINE_SIZE) std::atomic<size_t> cached_write_pos_{0};

public:
    explicit ZeroCopyBuffer(size_t capacity);
    ~ZeroCopyBuffer();
    
    // Non-copyable and non-movable
    ZeroCopyBuffer(const ZeroCopyBuffer&) = delete;
    ZeroCopyBuffer& operator=(const ZeroCopyBuffer&) = delete;
    ZeroCopyBuffer(ZeroCopyBuffer&&) = delete;
    ZeroCopyBuffer& operator=(ZeroCopyBuffer&&) = delete;
    
    // Get write pointer and available space
    char* get_write_ptr(size_t& available_space);
    
    // Commit written data
    void commit_write(size_t bytes_written);
    
    // Get read pointer and available data
    const char* get_read_ptr(size_t& available_data);
    
    // Commit read data (mark as consumed)
    void commit_read(size_t bytes_read);
    
    // Buffer status
    size_t capacity() const { return capacity_; }
    size_t available_write_space() const;
    size_t available_read_data() const;
    bool empty() const;
    bool full() const;
    
    // Reset buffer
    void reset();

private:
    size_t mask(size_t pos) const { return pos & (capacity_ - 1); }
    bool is_power_of_two(size_t n) const { return n > 0 && (n & (n - 1)) == 0; }
};

// Memory-mapped file for high-performance I/O
class MemoryMappedFile {
private:
    void* mapped_memory_;
    size_t file_size_;
    int fd_;
    bool read_only_;

public:
    MemoryMappedFile();
    ~MemoryMappedFile();
    
    // Non-copyable and non-movable
    MemoryMappedFile(const MemoryMappedFile&) = delete;
    MemoryMappedFile& operator=(const MemoryMappedFile&) = delete;
    MemoryMappedFile(MemoryMappedFile&&) = delete;
    MemoryMappedFile& operator=(MemoryMappedFile&&) = delete;
    
    // Open file for memory mapping
    bool open(const char* filename, bool read_only = true, size_t size = 0);
    
    // Close and unmap file
    void close();
    
    // Access mapped memory
    void* data() { return mapped_memory_; }
    const void* data() const { return mapped_memory_; }
    size_t size() const { return file_size_; }
    
    // Sync changes to disk (for writable mappings)
    bool sync(bool async = false);
    
    // Status
    bool is_open() const { return mapped_memory_ != nullptr; }
};

// SPSC (Single Producer Single Consumer) queue optimized for zero-copy
template<typename T, size_t Capacity>
class SPSCQueue {
private:
    static_assert((Capacity & (Capacity - 1)) == 0, "Capacity must be power of 2");
    
    alignas(64) T buffer_[Capacity];
    alignas(64) std::atomic<size_t> write_pos_{0};
    alignas(64) std::atomic<size_t> read_pos_{0};
    
    static constexpr size_t MASK = Capacity - 1;

public:
    SPSCQueue() = default;
    ~SPSCQueue() = default;
    
    // Non-copyable and non-movable
    SPSCQueue(const SPSCQueue&) = delete;
    SPSCQueue& operator=(const SPSCQueue&) = delete;
    
    // Producer interface (single thread only)
    bool try_enqueue(const T& item) {
        const size_t write_pos = write_pos_.load(std::memory_order_relaxed);
        const size_t next_write_pos = (write_pos + 1) & MASK;
        
        if (next_write_pos == read_pos_.load(std::memory_order_acquire)) {
            return false; // Queue full
        }
        
        buffer_[write_pos] = item;
        write_pos_.store(next_write_pos, std::memory_order_release);
        return true;
    }
    
    template<typename... Args>
    bool try_emplace(Args&&... args) {
        const size_t write_pos = write_pos_.load(std::memory_order_relaxed);
        const size_t next_write_pos = (write_pos + 1) & MASK;
        
        if (next_write_pos == read_pos_.load(std::memory_order_acquire)) {
            return false; // Queue full
        }
        
        new (&buffer_[write_pos]) T(std::forward<Args>(args)...);
        write_pos_.store(next_write_pos, std::memory_order_release);
        return true;
    }
    
    // Consumer interface (single thread only)
    bool try_dequeue(T& item) {
        const size_t read_pos = read_pos_.load(std::memory_order_relaxed);
        
        if (read_pos == write_pos_.load(std::memory_order_acquire)) {
            return false; // Queue empty
        }
        
        item = buffer_[read_pos];
        read_pos_.store((read_pos + 1) & MASK, std::memory_order_release);
        return true;
    }
    
    // Peek at front element without removing
    const T* front() const {
        const size_t read_pos = read_pos_.load(std::memory_order_relaxed);
        
        if (read_pos == write_pos_.load(std::memory_order_acquire)) {
            return nullptr; // Queue empty
        }
        
        return &buffer_[read_pos];
    }
    
    // Status
    bool empty() const {
        return read_pos_.load(std::memory_order_relaxed) == 
               write_pos_.load(std::memory_order_acquire);
    }
    
    bool full() const {
        const size_t write_pos = write_pos_.load(std::memory_order_relaxed);
        const size_t next_write_pos = (write_pos + 1) & MASK;
        return next_write_pos == read_pos_.load(std::memory_order_acquire);
    }
    
    size_t size() const {
        const size_t write_pos = write_pos_.load(std::memory_order_relaxed);
        const size_t read_pos = read_pos_.load(std::memory_order_acquire);
        return (write_pos - read_pos) & MASK;
    }
    
    static constexpr size_t capacity() { return Capacity; }
};

} // namespace matching_engine

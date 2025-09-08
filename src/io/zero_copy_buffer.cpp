#include "io/zero_copy_buffer.h"
#include <stdexcept>
#include <algorithm>

#ifdef __linux__
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#elif defined(__APPLE__)
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#endif

namespace matching_engine {

ZeroCopyBuffer::ZeroCopyBuffer(size_t capacity) : capacity_(capacity) {
    if (!is_power_of_two(capacity)) {
        throw std::invalid_argument("Capacity must be a power of 2");
    }
    
    // Allocate aligned memory for better cache performance
    buffer_ = static_cast<char*>(std::aligned_alloc(CACHE_LINE_SIZE, capacity));
    if (!buffer_) {
        throw std::bad_alloc();
    }
}

ZeroCopyBuffer::~ZeroCopyBuffer() {
    if (buffer_) {
        std::free(buffer_);
    }
}

char* ZeroCopyBuffer::get_write_ptr(size_t& available_space) {
    const size_t write_pos = write_pos_.load(std::memory_order_relaxed);
    const size_t read_pos = cached_read_pos_.load(std::memory_order_relaxed);
    
    // Update cached read position if it's stale
    const size_t actual_read_pos = read_pos_.load(std::memory_order_acquire);
    if (actual_read_pos != read_pos) {
        cached_read_pos_.store(actual_read_pos, std::memory_order_relaxed);
    }
    
    const size_t used_space = write_pos - actual_read_pos;
    available_space = capacity_ - used_space - 1; // Leave one slot empty to distinguish full from empty
    
    return buffer_ + mask(write_pos);
}

void ZeroCopyBuffer::commit_write(size_t bytes_written) {
    write_pos_.fetch_add(bytes_written, std::memory_order_release);
}

const char* ZeroCopyBuffer::get_read_ptr(size_t& available_data) {
    const size_t read_pos = read_pos_.load(std::memory_order_relaxed);
    const size_t write_pos = cached_write_pos_.load(std::memory_order_relaxed);
    
    // Update cached write position if it's stale
    const size_t actual_write_pos = write_pos_.load(std::memory_order_acquire);
    if (actual_write_pos != write_pos) {
        cached_write_pos_.store(actual_write_pos, std::memory_order_relaxed);
    }
    
    available_data = actual_write_pos - read_pos;
    
    return buffer_ + mask(read_pos);
}

void ZeroCopyBuffer::commit_read(size_t bytes_read) {
    read_pos_.fetch_add(bytes_read, std::memory_order_release);
}

size_t ZeroCopyBuffer::available_write_space() const {
    const size_t write_pos = write_pos_.load(std::memory_order_relaxed);
    const size_t read_pos = read_pos_.load(std::memory_order_acquire);
    const size_t used_space = write_pos - read_pos;
    return capacity_ - used_space - 1;
}

size_t ZeroCopyBuffer::available_read_data() const {
    const size_t write_pos = write_pos_.load(std::memory_order_acquire);
    const size_t read_pos = read_pos_.load(std::memory_order_relaxed);
    return write_pos - read_pos;
}

bool ZeroCopyBuffer::empty() const {
    return available_read_data() == 0;
}

bool ZeroCopyBuffer::full() const {
    return available_write_space() == 0;
}

void ZeroCopyBuffer::reset() {
    write_pos_.store(0, std::memory_order_relaxed);
    read_pos_.store(0, std::memory_order_relaxed);
    cached_read_pos_.store(0, std::memory_order_relaxed);
    cached_write_pos_.store(0, std::memory_order_relaxed);
}

// MemoryMappedFile implementation
MemoryMappedFile::MemoryMappedFile() 
    : mapped_memory_(nullptr), file_size_(0), fd_(-1), read_only_(true) {
}

MemoryMappedFile::~MemoryMappedFile() {
    close();
}

bool MemoryMappedFile::open(const char* filename, bool read_only, size_t size) {
    close(); // Close any existing mapping
    
    read_only_ = read_only;
    
    // Open file
    int flags = read_only ? O_RDONLY : O_RDWR;
    if (!read_only && size > 0) {
        flags |= O_CREAT;
    }
    
    fd_ = ::open(filename, flags, 0644);
    if (fd_ == -1) {
        return false;
    }
    
    // Get file size
    struct stat st;
    if (fstat(fd_, &st) == -1) {
        ::close(fd_);
        fd_ = -1;
        return false;
    }
    
    file_size_ = st.st_size;
    
    // If creating a new file, set the size
    if (!read_only && size > 0 && file_size_ < size) {
        if (ftruncate(fd_, size) == -1) {
            ::close(fd_);
            fd_ = -1;
            return false;
        }
        file_size_ = size;
    }
    
    // Memory map the file
    int prot = read_only ? PROT_READ : (PROT_READ | PROT_WRITE);
    mapped_memory_ = mmap(nullptr, file_size_, prot, MAP_SHARED, fd_, 0);
    
    if (mapped_memory_ == MAP_FAILED) {
        mapped_memory_ = nullptr;
        ::close(fd_);
        fd_ = -1;
        return false;
    }
    
    // Advise the kernel about our access pattern
    madvise(mapped_memory_, file_size_, MADV_SEQUENTIAL);
    
    return true;
}

void MemoryMappedFile::close() {
    if (mapped_memory_) {
        munmap(mapped_memory_, file_size_);
        mapped_memory_ = nullptr;
    }
    
    if (fd_ != -1) {
        ::close(fd_);
        fd_ = -1;
    }
    
    file_size_ = 0;
}

bool MemoryMappedFile::sync(bool async) {
    if (!mapped_memory_ || read_only_) {
        return false;
    }
    
    int flags = async ? MS_ASYNC : MS_SYNC;
    return msync(mapped_memory_, file_size_, flags) == 0;
}

} // namespace matching_engine

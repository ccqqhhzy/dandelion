// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <string.h>
#include <new>
#include <assert.h>
#include "buffer.h"
#include "common/log.h"

using namespace std;
using namespace dandelion;

Buffer::Buffer(uint32_t capacity) 
    : data_(nullptr),
      capacity_(0),
      size_(0),
      index_(0),
      is_owner_(true) {
    capacity_ = (BUF_MIN_SIZE <= capacity && capacity <= BUF_MAX_SIZE) 
        ? capacity : BUF_DEFAULT_SIZE;
    
    data_ = new char[capacity_]();

    if (!data_) {
        LOG_ERROR("allocate failed, capacity:{}", capacity_);
        throw std::bad_alloc();
    }
}

Buffer::~Buffer() {
    if (data_ && is_owner_) {
        delete [] data_;
        data_ = nullptr;
    }
}

bool Buffer::isFull() const {
    return (capacity_ <= size_);
}

char* Buffer::getWritePtr() {
    if (!data_) {
        return nullptr;
    }

    if (0 != index_) {
        memmove(data_, data_ + index_, size_);
    }
    index_ = 0;
    return &data_[size_];
}

void Buffer::setWriteSize(uint32_t len) {
    if (!data_ || len <= 0) {
        return;
    }

    size_ += len;
}

char* Buffer::getReadPtr() {
    if (!data_) {
        return nullptr;
    }

    // 让读在index_ & 0x11 != 0时，有机会移动index_，均摊一下move的开销
    if (0 != (index_ & 3)) {
        memmove(data_, data_ + index_, size_);
        index_ = 0;
    }
    return &data_[index_];
}

void Buffer::setReadSize(uint32_t len) {
    if (!data_ || len == 0) {
        return;
    }

    size_ -= len;
    index_ += len;

    if (0 == size_) {
        index_ = 0;
    }

    // 缩容：当前 buffer 使用量远小于容量
    if (capacity_ > BUF_DEFAULT_SIZE && size_ * 4 < capacity_) {
        shrink();
    }
}

inline void Buffer::shrink() {
    // 如果当前使用量 size <= BUF_DEFAULT_SIZE，则缩到默认大小
    uint32_t new_cap = (size_ <= BUF_DEFAULT_SIZE) ? 
        BUF_DEFAULT_SIZE : alignToPowerOfTwo(size_);

    // 不需要缩容
    if (new_cap >= capacity_) {
        return;
    }

    char* new_data = new char[new_cap]();
    if (!new_data) {
        return;
    }

    if (data_ && size_ > 0) {
        memcpy(new_data, data_ + index_, size_);
        delete[] data_;
    }

    data_ = new_data;
    capacity_ = new_cap;
    index_ = 0;
}

uint32_t Buffer::alignToPowerOfTwo(uint32_t size) {
    // 将容量对齐为最近的 2 的幂次（malloc 等内存分配器更喜欢这种对齐）
    if (size < BUF_MIN_SIZE) {
        return BUF_MIN_SIZE;
    }

    // already power of two
    if ((size & (size - 1)) == 0) {
        return size;
    }

    size |= size >> 1;
    size |= size >> 2;
    size |= size >> 4;
    size |= size >> 8;
    size |= size >> 16;

    return (size + 1);
}

char* Buffer::appendAt(uint32_t len) {
    while (getFreeSize() < len) {
        if (capacity_ >= BUF_MAX_SIZE) {
            return nullptr;
        }
        
        uint32_t new_capacity = 2 * capacity_;
        if (new_capacity > BUF_MAX_SIZE) {
            new_capacity = BUF_MAX_SIZE;
        }

        if (!resize(new_capacity)) {
            return nullptr;
        }
    }

    char* start = getWritePtr();
    assert(start); 

    setWriteSize(len);   

    return start;
}

uint32_t Buffer::getFreeSize() const {
    // 写的时候会左移让index=0，不需要减去index
    return (capacity_ - size_ /*- index_*/);
}

bool Buffer::resize(uint32_t size) {
    if (size < BUF_MIN_SIZE || size > BUF_MAX_SIZE) {
        return false;
    }
    if (capacity_ >= size) {
        return true;
    }

    char* new_data = new char[size]();
    if (!new_data) {
        LOG_ERROR("allocate failed, size:{}", size);
        return false;
    }

    memset(new_data, 0, size);

    if (data_ != nullptr && size_ > 0) {
        memcpy(new_data, data_ + index_, size_);
        delete [] data_;
    }
    data_ = new_data;
    capacity_ = size;
    index_ = 0;
    
    return true;
}

bool Buffer::in(const char* inbuff, uint32_t len) {
    char* start = appendAt(len);
    if (!start) {
        return false; 
    }

    memcpy(start, inbuff, len);
   
    return true;
}

bool Buffer::out(char* outbuff, uint32_t len) {
    if (size_ == 0) {
        return true;
    }

    const char* start = getReadPtr();
    if (nullptr == start) {
        return false;
    }

    uint32_t outlen = (len >= size_) ? size_ : len;

    memcpy(outbuff, start, outlen);
    setReadSize(outlen);

    return true;
}

bool Buffer::peek(char* outbuff, uint32_t len) {
    if (index_ + len > size_) {
        return false;
    }

    const char* start = &data_[index_];
    if (nullptr != start) {
        memcpy(outbuff, start, len);
        index_ += len;
    } else {
        return false;
    }
    
    return true;
}
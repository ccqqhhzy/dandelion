// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __HEAP_H__
#define __HEAP_H__

#include <stdint.h>
#include <cstddef>
#include <cassert>
#include <vector>
#include <memory>
#include <mutex>


namespace dandelion {

// prefer composition over inheritance

//class HeapNode {
//public:
//    virtual int32_t getIdx() const = 0;
//    virtual void setIdx(int32_t idx) = 0;
//};

class HeapNode {
public:
    HeapNode(int32_t idx = -1) : idx_(idx) {}
    int32_t getIdx() const { return idx_; }
    void setIdx(int32_t idx) { idx_ = idx; }
private:
    int32_t idx_;
};

template <typename T, class Comparator>
class Heap {
public:
    explicit Heap(Comparator cmp, uint32_t capacity = 1024);
    ~Heap() {}

    bool push(std::shared_ptr<T> t);
    bool remove(std::shared_ptr<T> t);
    void update(std::shared_ptr<T> t);
    std::shared_ptr<T> top();
    std::shared_ptr<T> pop();
    void pop(const std::shared_ptr<T>& scale, 
             std::vector<std::shared_ptr<T>>& result);
    uint32_t getSize() const { return size_; };
    bool empty() const { return 0 == size_; }

private:
    void shiftUp(const std::shared_ptr<T>& t, uint32_t hole);
    void shiftDown(const std::shared_ptr<T>& t, uint32_t hole);

    Comparator const compare_;

    std::mutex lock_;
    std::vector<std::shared_ptr<T>> array_; 
    uint32_t capacity_; 
    uint32_t size_;
};


template <typename T, class Comparator>
Heap<T,Comparator>::Heap(Comparator cmp, uint32_t capacity) 
    : compare_(cmp),
      capacity_(capacity),
      size_(0) {
    array_.reserve(capacity_);
}

template <typename T, class Comparator>
void Heap<T,Comparator>::shiftUp(const std::shared_ptr<T>& t, 
                                 uint32_t hole) {
    uint32_t parent = 0; 
    for (; hole > 0; hole = parent) {
        parent = (hole - 1) >> 1;
        if (compare_(t, array_[parent])) {
            break;
        }
        // t上移,parent下移
        array_[hole] = array_[parent];
        array_[hole]->setIdx(hole);
    }

    array_[hole] = t;
    array_[hole]->setIdx(hole);
}

template <typename T, class Comparator>
void Heap<T,Comparator>::shiftDown(const std::shared_ptr<T>& t, 
                                   uint32_t hole) {
    // left child = 2 * hole + 1, 
    // right child = 2 * (hole + 1) == (hole + 1) << 1
    // 默认右孩子
    uint32_t min_child = (hole + 1) << 1;
    while (min_child <= size_) {
        // 如果左孩子比较小
        if (min_child == size_ 
            || compare_(array_[min_child], array_[min_child - 1])) {
            min_child -= 1;
        }
        if (!compare_(t, array_[min_child])) {
            break;
        }

        // 较小的孩子节点向上顶替
        array_[hole] = array_[min_child];
        array_[hole]->setIdx(hole);

        // 下移
        hole = min_child;
        min_child = (hole + 1) << 1;
    }

    array_[hole] = t;
    array_[hole]->setIdx(hole);
}

template <typename T, class Comparator>
bool Heap<T,Comparator>::push(std::shared_ptr<T> t) {
    assert(t != nullptr);

    std::lock_guard<std::mutex> lock(lock_);

    if (size_ >= capacity_) {
        uint32_t new_capacity = capacity_ * 2;
        array_.reserve(new_capacity);
        capacity_ = new_capacity;
    }
    
    array_.push_back(t);

    shiftUp(t, size_);
    ++size_;
    
    return true;
}

template <typename T, class Comparator>
bool Heap<T,Comparator>::remove(std::shared_ptr<T> t) {
    assert(t != nullptr);
    if (t->getIdx() == -1) {
        return false;
    }

    // 用最后的节点顶替被删除的位置，要么下移，要么上移
    // t 是 array_[0] (idx == 0) 也能正确执行
    uint32_t parent = (t->getIdx() - 1) >> 1;

    std::lock_guard<std::mutex> lock(lock_);

    auto last = array_[size_ - 1];

    if (t->getIdx() - 1 > 0 && compare_(array_[parent], last)) {
        shiftUp(last, t->getIdx());
    } else {
        shiftDown(last, t->getIdx());
    }

    --size_;

    t->setIdx(-1); // 为重复删除同一个node时做保护
    
    return true;
}

template <typename T, class Comparator>
void Heap<T,Comparator>::update(std::shared_ptr<T> t) {
    assert(t != nullptr);
    if (t->getIdx() == -1) {
        return;
    }

    // 被更新的node，要么下移，要么上移
    // t 是 array_[0] (idx == 0) 也能正确执行
    uint32_t parent = (t->getIdx() - 1) >> 1;

    std::lock_guard<std::mutex> lock(lock_);
    
    if (t->getIdx() - 1 > 0 && compare_(array_[parent], t)) {
        shiftUp(t, t->getIdx());
    } else {
        shiftDown(t, t->getIdx());
    }
}

template <typename T, class Comparator>
std::shared_ptr<T> Heap<T,Comparator>::top() {
    std::lock_guard<std::mutex> lock(lock_);
    return size_ > 0 ? array_[0] : nullptr;
}

template <typename T, class Comparator>
std::shared_ptr<T> Heap<T,Comparator>::pop() {
    std::lock_guard<std::mutex> lock(lock_);
    if (0 == size_) { 
        return nullptr;
    }
    
    auto node = array_[0];
    auto last = array_[size_ - 1];
    
    shiftDown(last, node->getIdx());
    --size_;
    node->setIdx(-1);

    return node;
}

template <typename T, class Comparator>
void Heap<T,Comparator>::pop(const std::shared_ptr<T>& scale,
                             std::vector<std::shared_ptr<T>>& result) {
    result.clear();

    std::lock_guard<std::mutex> lock(lock_);

    // 刻度值与堆顶比较，cmp函数没有等于号，不包括刻度值
    // 小顶堆：堆顶值比刻度值小，则取出堆顶值
    // 大顶堆：堆顶值比刻度值大，则取出堆顶值
    while (size_ > 0 && compare_(scale, array_[0])) {
        auto node = array_[0];
        auto last = array_[size_ - 1];
    
        shiftDown(last, node->getIdx());
        --size_;
        node->setIdx(-1);

        result.push_back(node);
    }
}

} // dandelion

#endif // __HEAP_H__
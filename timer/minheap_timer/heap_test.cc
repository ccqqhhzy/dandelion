// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <cassert>
#include <iostream>
#include "heap.h"


using namespace std;
using namespace dandelion;


class TimeoutEvent {
public:
    TimeoutEvent(uint64_t expire = 0) 
        : expiration_(expire) {}
    ~TimeoutEvent() {}

    int32_t getIdx() const { return heap_node_.getIdx(); }
    void setIdx(int32_t idx) { heap_node_.setIdx(idx); }

    uint64_t getValue() const { return expiration_; }
    void setValue(uint64_t expire) { expiration_ = expire; }

private:
    HeapNode heap_node_;
    uint64_t expiration_;
};

class Greater {
public:
    bool operator()(const std::shared_ptr<TimeoutEvent>& lhs, 
                    const std::shared_ptr<TimeoutEvent>& rhs) const {
        return lhs->getValue() > rhs->getValue();
    }
};

void testPop() {
    Greater cmp;
    Heap<TimeoutEvent, Greater> minheap(cmp, 2);

    std::shared_ptr<TimeoutEvent> n1(new TimeoutEvent (10));
    std::shared_ptr<TimeoutEvent> n2(new TimeoutEvent (1));
    std::shared_ptr<TimeoutEvent> n3(new TimeoutEvent (9));
    std::shared_ptr<TimeoutEvent> n4(new TimeoutEvent (2));
    std::shared_ptr<TimeoutEvent> n5(new TimeoutEvent (8));
    std::shared_ptr<TimeoutEvent> n6(new TimeoutEvent (3));
    std::shared_ptr<TimeoutEvent> n7(new TimeoutEvent (7));
    std::shared_ptr<TimeoutEvent> n8(new TimeoutEvent (4));
    std::shared_ptr<TimeoutEvent> n9(new TimeoutEvent (6));
    std::shared_ptr<TimeoutEvent> n10(new TimeoutEvent (5));

    /*
            10            1                 1                        1
           /    \  ->    /  \  + 9  ->    /    \   + 2 + ... ->    /    \     
          1             10               10     9                2       3
                                                                /  \     /\
                                                               4    5   9  7
                                                             /  \   /
                                                            10  6   8
    */                                         

    minheap.push(n1);
    minheap.push(n2);
    minheap.push(n3);
    minheap.push(n4);
    minheap.push(n5);
    minheap.push(n6);
    minheap.push(n7);
    minheap.push(n8);
    minheap.push(n9);
    minheap.push(n10);

    std::cout << "get task less then scale 4" << std::endl;
    std::vector<std::shared_ptr<TimeoutEvent>> vec_expire_task;
    minheap.pop(n8, vec_expire_task);
    for (auto& task : vec_expire_task) {
        std::cout << "val:" << task->getValue() << std::endl;
    }

    while (!minheap.empty()) {
        auto i = minheap.pop();
        std::cout << "pop i:" << i->getIdx() << ", e:" 
            << i->getValue() << std::endl;
    }
}

void testRemove() {
    std::cout << ">>>>>>>> testRemove <<<<<<<<<" << std::endl;
    Greater cmp;
    Heap<TimeoutEvent, Greater> minheap(cmp, 4);

    std::shared_ptr<TimeoutEvent> n1(new TimeoutEvent (12*100000000000));
    std::shared_ptr<TimeoutEvent> n2(new TimeoutEvent (1*100000000000));
    std::shared_ptr<TimeoutEvent> n3(new TimeoutEvent (9*100000000000));
    std::shared_ptr<TimeoutEvent> n4(new TimeoutEvent (2*100000000000));
    std::shared_ptr<TimeoutEvent> n5(new TimeoutEvent (8*100000000000));
    std::shared_ptr<TimeoutEvent> n6(new TimeoutEvent (3*100000000000));
    std::shared_ptr<TimeoutEvent> n7(new TimeoutEvent (7*100000000000));
    std::shared_ptr<TimeoutEvent> n8(new TimeoutEvent (4*100000000000));
    std::shared_ptr<TimeoutEvent> n9(new TimeoutEvent (6*100000000000));
    std::shared_ptr<TimeoutEvent> n10(new TimeoutEvent (5*100000000000));

    minheap.push(n1);
    minheap.push(n2);
    minheap.push(n3);
    minheap.push(n4);
    minheap.push(n5);
    minheap.push(n6);
    minheap.push(n7);
    minheap.push(n8);
    minheap.push(n9);
    minheap.push(n10);

    std::cout << "rm 3" << std::endl;
    minheap.remove(n6);

    std::cout << "rm 3" << std::endl;
    minheap.remove(n6);

    std::cout << "rm 2" << std::endl;
    minheap.remove(n4);

    while (minheap.top() != nullptr) {
        auto i = minheap.pop();
        std::cout << "i:" << i->getIdx() << ", e:" 
            << i->getValue() << std::endl;
    }
}

void testUpdate() {
    std::cout << ">>>>>>>> testUpdate <<<<<<<<<" << std::endl;
    Greater cmp;
    Heap<TimeoutEvent, Greater> minheap(cmp, 4);

    std::shared_ptr<TimeoutEvent> n1(new TimeoutEvent (12*100000000000));
    std::shared_ptr<TimeoutEvent> n2(new TimeoutEvent (1*100000000000));
    std::shared_ptr<TimeoutEvent> n3(new TimeoutEvent (9*100000000000));
    std::shared_ptr<TimeoutEvent> n4(new TimeoutEvent (2*100000000000));
    std::shared_ptr<TimeoutEvent> n5(new TimeoutEvent (8*100000000000));
    std::shared_ptr<TimeoutEvent> n6(new TimeoutEvent (3*100000000000));
    std::shared_ptr<TimeoutEvent> n7(new TimeoutEvent (7*100000000000));
    std::shared_ptr<TimeoutEvent> n8(new TimeoutEvent (4*100000000000));
    std::shared_ptr<TimeoutEvent> n9(new TimeoutEvent (6*100000000000));
    std::shared_ptr<TimeoutEvent> n10(new TimeoutEvent (5*100000000000));

    minheap.push(n1);
    minheap.push(n2);
    minheap.push(n3);
    minheap.push(n4);
    minheap.push(n5);
    minheap.push(n6);
    minheap.push(n7);
    minheap.push(n8);
    minheap.push(n9);
    minheap.push(n10);

    std::cout << "update n2: 1 -> 13" << std::endl;
    n2->setValue(13*100000000000);
    minheap.update(n2);

    std::cout << "update n1: 12 -> 4" << std::endl;
    n1->setValue(4*100000000000);
    minheap.update(n1);

    while (minheap.top() != nullptr) {
        auto i = minheap.pop();
        std::cout << "i:" << i->getIdx() << ", e:" 
            << i->getValue() << std::endl;
    }
}

int main(int argc, char *argv[]) {
    testPop();
    testRemove();
    testUpdate();

    return 0;
}

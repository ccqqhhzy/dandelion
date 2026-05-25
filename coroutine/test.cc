// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <memory>
#include <iostream>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <thread>

#include "scheduler.h"

using namespace dandelion;
using namespace std;


static int g_count = 1;

static void func1(void* arg) {
    Scheduler* scheduler = static_cast<Scheduler*>(arg);
    for (int i = 0; i < 10; i++) {
        cout << "func1 i:" << g_count++ << endl;
        scheduler->sleep(1000);
    }

    cout << "func1 done" << endl;
}

static void func2(void* arg) {
    Scheduler* scheduler = static_cast<Scheduler*>(arg);
    for (int i = 0; i < 10; i++) {
        cout << "func2 i:" << g_count++ << endl;
        scheduler->sleep(2000);
    }

    cout << "func2 done" << endl;
}

void recursiveFunction(int depth) {
    if (depth <= 0) return;

    int num = 1234;
    int* ptr = &num;

    // test preemptiveGrowStack
    //auto scheduler = Scheduler::getLocalScheduler();
    //scheduler->yield();

    char buffer[1024];
    for (size_t i = 0; i < sizeof(buffer); i++) {
        buffer[i] = depth & 0xFF;
    }

    if (*ptr != 1234) {
        cout << "*ptr:" << *ptr << endl;
    }
    
    recursiveFunction(depth - 1);
}

void testStackExpansion() {
    cout << "=== testStackExpansion start ===" << endl;
    
    recursiveFunction(300);

    cout << "=== testStackExpansion completed" << endl;
}

void testWait() {
    auto scheduler = Scheduler::getLocalScheduler();

    int info = 0;
    auto co = scheduler->start("query_info", [&info]() {
        std::cout << "start query_info coroutine" << endl;
        auto sched = Scheduler::getLocalScheduler();
        sched->sleep(1000);
        info = 100;
        std::cout << "end query_info coroutine" << endl;
    });

    scheduler->wait(co);
    std::cout << "after wait, info:" << info << std::endl;
}

void sighandler_usr1(int n) {
    cout << "catch sig usr1" << endl;
}

int main(int argc, char* argv[]) {
    // check signal table : man 7 signal
    signal(SIGUSR1, sighandler_usr1);

    auto scheduler = Scheduler::getLocalScheduler();

    auto co = scheduler->start("testStackExpansion", 
        []() { 
            testStackExpansion(); 
        });

    sleep(3);
    co->tryShrinkStack();
    sleep(35);
    co->tryShrinkStack();

    auto co1 = scheduler->start("co1", [sched = scheduler.get()]() { 
        func1(static_cast<void*>(sched)); 
    });

    auto co2 = scheduler->start("co2", [sched = scheduler.get()]() { 
        func2(static_cast<void*>(sched));
    });

    scheduler->start("test_wait", []() {
        testWait();
    });

    cout << "test main wait, start" << endl;

    scheduler->wait(co1);
    scheduler->wait(co2);

    cout << "test main wait, done" << endl;

    auto co3 = scheduler->start("test resume", []() {
        cout << ">>>> co3 before yield, step 1 <<<<" << endl;

        auto sched = Scheduler::getLocalScheduler();
        sched->yield();

        cout << ">>>> co3 after yield, step 3 <<<<" << endl;
    });

    cout << ">>>> main before resume co3, step 2 <<<<" << endl;
    scheduler->resume(co3);
    cout << ">>>> main after resume co3, step 4 <<<<" << endl;

    while (true) {
        scheduler->runReadyCoroutines();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <iostream>
#include <unistd.h>
#include <memory>
#include <chrono>

#include "timewheel_timer.h"

using namespace dandelion;
using namespace std;
using namespace std::chrono;


class TimerTest {
public:
    TimerTest(const std::string& name) : name_(name) {}
    void onTimer() {
        uint32_t now = time(nullptr);
        uint32_t ms = getNowSteadyTimestampMs();
        std::cout << "now:" << now << "-" << ms
            << ",name:" << name_ << std::endl;
    }

    uint64_t getNowSteadyTimestampMs() {
        return duration_cast<milliseconds>(
            steady_clock::now().time_since_epoch()
        ).count();
    }

private:
    std::string name_;
};


class StressTask {
public:
    StressTask(const string& name, uint64_t total_tasks) 
        : name_(name),
          total_tasks_(total_tasks) {
    }

    void incrementTaskCount() {
        ++task_count;
    }

    uint64_t getTaskCount() const {
        return task_count.load();
    }

    void onTimer() {
        ++succ_count;
    }

    bool isStressDone() const {
        return succ_count.load() == total_tasks_;
    }

    uint64_t getSuccCnt() const {
        return succ_count.load();
    }

    void stop() {
        is_stopped.store(true);
    }

    bool isStopped() const {
        return is_stopped.load();
    }

private:
    string name_;
    uint64_t total_tasks_;
    atomic<uint64_t> task_count{0};
    atomic<uint64_t> succ_count{0};
    atomic<bool> is_stopped{false};
};


void test() {
    auto timer = std::make_shared<TimeWheelTimer>(64, 50, 50, 50, 15);
    timer->start();

    auto task1 = std::make_shared<TimerTest>("task1");
    auto task2 = std::make_shared<TimerTest>("task2");

    auto timeTask1 = timer->schedule(500, 
        [task1]() { task1->onTimer(); }, true);
    auto timeTask2 = timer->schedule(2000, 
        [task2]() { task2->onTimer(); }, true);

    sleep(5);
    timer->cancel(timeTask1);

    sleep(5);
}

void stressTest() {    
    const uint64_t thread_num = 10;
    const uint64_t task_count = 50000;
    uint64_t total_tasks = thread_num * task_count;

    cout << "Starting timer stress test..." << endl;
    cout << "Thread num: " << thread_num << endl;
    cout << "Total tasks: " << total_tasks << endl;

    auto timer = std::make_shared<TimeWheelTimer>(total_tasks, 50, 50, 50, 15);
    timer->start();

    auto stressTask = std::make_shared<StressTask>("stressTask", total_tasks);

    cout << ">>>>>>>> start schedule <<<<<<<<" << endl;

    std::vector<std::thread> threads;
    auto benchmark_start = std::chrono::steady_clock::now();

    uint64_t stress_timeout_ms = 15000;
    timer->schedule(stress_timeout_ms, 
                    [stressTask]() {
                        stressTask->stop();
                    }, false);

    for (uint64_t i = 0; i < thread_num; ++i) {
        threads.push_back(std::thread([&,timer]() {
            for (uint64_t i = 0; i < task_count; ++i) {
                uint64_t delay = (rand() % 100) + 50;
                auto task = timer->schedule(delay, 
                    [stressTask]() {
                        stressTask->onTimer();
                    }, false);
                if (task) {
                    stressTask->incrementTaskCount();
                }
            }
        }));
    }

    // 等待所有定时任务入队
    while (stressTask->getTaskCount() < total_tasks) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    auto benchmark_end = std::chrono::steady_clock::now();
    auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        benchmark_end - benchmark_start).count();

    // 等待所有定时任务完成
    while (!stressTask->isStressDone() && !stressTask->isStopped()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    auto succ_end = std::chrono::steady_clock::now();
    auto succ_elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        succ_end - benchmark_start).count();

    for (auto & th : threads) {
        if (th.joinable()) {
            th.join();
        }
    }

    cout << "Stopping timer..." << endl;
    timer->stop();

    uint64_t total_schedule = stressTask->getTaskCount();
    uint64_t total_succ = stressTask->getSuccCnt();
    cout << "Total task schedule: " << total_schedule 
         << ",Elapsed_ms:" << elapsed_ms
         << ",Total task succ: " << total_succ
         << ",succ_elapsed_ms:" << succ_elapsed_ms << endl;

    double sched_avg_qps = total_schedule * 1000 / elapsed_ms;
    double succ_avg_qps = total_succ * 1000 / succ_elapsed_ms;
    cout << "Average schedule QPS: " << sched_avg_qps 
        << ",Average succ QPS:" << succ_avg_qps
        << endl;
}

int main(int argc, char* argv[]) {
    test();
    
    stressTest();

    return 0;
}

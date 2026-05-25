// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include "rdtsc.h"
#include <chrono>
#include <thread>

#include <cfenv>
#include <iostream>
#include <iomanip>

namespace dandelion {

uint64_t rdtsc() {
    uint32_t lo, hi;
    __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

double get_cpu_frequency() {
    uint64_t start = rdtsc();
    auto start_time = std::chrono::high_resolution_clock::now();
    std::this_thread::sleep_for(std::chrono::seconds(1));
    uint64_t end = rdtsc();
    auto end_time = std::chrono::high_resolution_clock::now();
    std::chrono::duration<double> elapsed = end_time - start_time;
    return (end - start) / elapsed.count();
}

/*
void print_fpu_status() {
    int exceptions = fetestexcept(FE_ALL_EXCEPT);
    std::cout << "FPU exceptions: ";
    if (exceptions & FE_DIVBYZERO) std::cout << "DIVBYZERO ";
    if (exceptions & FE_INVALID) std::cout << "INVALID ";
    if (exceptions & FE_OVERFLOW) std::cout << "OVERFLOW ";
    if (exceptions & FE_UNDERFLOW) std::cout << "UNDERFLOW ";
    if (exceptions & FE_INEXACT) std::cout << "INEXACT ";
    std::cout << std::endl;
    
    unsigned short cw;
    __asm__ __volatile__("fnstcw %0" : "=m"(cw));
    std::cout << "FPU control word: 0x" << std::hex << cw << std::dec << std::endl;
    
    unsigned int mxcsr;
    __asm__ __volatile__("stmxcsr %0" : "=m"(mxcsr));
    std::cout << "MXCSR: 0x" << std::hex << mxcsr << std::dec << std::endl;
}

uint64_t rdtsc_to_us(uint64_t tsc, double cpu_freq) {
    std::cout << "Entering rdtsc_to_us: tsc=" << tsc << ", cpu_freq=" << std::setprecision(15) << cpu_freq << std::endl;
    print_fpu_status();
    
    fenv_t env;
    fegetenv(&env);
    feclearexcept(FE_ALL_EXCEPT);
    fedisableexcept(FE_ALL_EXCEPT);
    
    double result = (static_cast<double>(tsc) * 1000000.0) / cpu_freq;
    std::cout << "Result: " << result << std::endl;
    print_fpu_status();
    
    fesetenv(&env);
    
    return static_cast<uint64_t>(result);
}
*/

uint64_t rdtsc_to_us(uint64_t tsc, double cpu_freq) {
    return static_cast<uint64_t>((tsc * 1000000.0) / cpu_freq);
}

uint64_t rdtsc_to_ms(uint64_t tsc, double cpu_freq) {
    return rdtsc_to_us(tsc, cpu_freq) / 1000ULL;
}

}
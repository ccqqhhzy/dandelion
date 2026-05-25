// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __RDTSC_H__
#define __RDTSC_H__

#include <cstdint>

namespace dandelion {

uint64_t rdtsc();
double get_cpu_frequency();
uint64_t rdtsc_to_us(uint64_t tsc, double cpu_freq);
uint64_t rdtsc_to_ms(uint64_t tsc, double cpu_freq);

} // namespace dandelion
#endif // __RDTSC_H__
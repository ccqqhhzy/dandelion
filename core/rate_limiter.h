// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __RATE_LIMITER_H__
#define __RATE_LIMITER_H__

#include <stdint.h>
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <memory>

namespace dandelion {

class TokenBucket {
public:
    TokenBucket(uint32_t capacity, double refill_rate)
        : capacity_(capacity),
          tokens_(capacity),
          refill_rate_(refill_rate),
          last_refill_time_(std::chrono::steady_clock::now()) {}

    TokenBucket(const TokenBucket&) = delete;
    TokenBucket& operator=(const TokenBucket&) = delete;
    ~TokenBucket() = default;

    TokenBucket(TokenBucket&&) = default;
    TokenBucket& operator=(TokenBucket&&) = default;

    bool consume() {
        std::lock_guard<std::mutex> lock(mutex_);
        refill();
        if (tokens_ >= 1) {
            tokens_ -= 1;
            return true;
        }
        return false;
    }

private:
    void refill() {
        auto now = std::chrono::steady_clock::now();
        // 获取时间间隔，例如相差999ms，返回0.999
        auto elapsedSeconds = std::chrono::duration<double>(
            now - last_refill_time_).count();
        uint32_t tokensToAdd = static_cast<uint32_t>(
            elapsedSeconds * refill_rate_);

        if (tokensToAdd > 0) {
            tokens_ = std::min(capacity_, tokens_ + tokensToAdd);
            last_refill_time_ = now;
        }
    }

    uint32_t capacity_;
    std::atomic<uint32_t> tokens_;
    // 每秒补充的令牌数
    double refill_rate_;
    std::chrono::time_point<std::chrono::steady_clock> last_refill_time_;
    std::mutex mutex_;
};


class RateLimiter {
public:
    static RateLimiter& getInstance() {
        static RateLimiter instance;
        return instance;
    }

    bool init(size_t shards, uint32_t limit_per_shard, double refill_rate) {
        // 避免多次调用init
        if (shards_ > 0) {
            return false;
        }

        shards_ = shards;
        for (size_t i = 0; i < shards; ++i) {
            limiters_.emplace_back(std::make_unique<TokenBucket>(
                limit_per_shard, refill_rate));
        }

        return true;
    }

    bool allow() {
        size_t idx = random_idx_++ % shards_;
        return limiters_[idx]->consume();
    }

private:
    RateLimiter() : shards_(0) {}

    size_t shards_;
    std::vector<std::unique_ptr<TokenBucket>> limiters_;
    std::atomic<size_t> random_idx_{0};
};


} // namespace dandelion

#endif // __RATE_LIMITER_H__
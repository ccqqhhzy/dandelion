// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __OPTION_H__
#define __OPTION_H__

#include <stdint.h>
#include <functional>
#include <vector>
#include <memory>

#include "timer/timewheel_timer/timewheel_timer.h"


namespace dandelion {


struct CommonOption {
    // worker thread num
    size_t worker_num;
    // coroutine num per worker
    size_t worker_coroutine_num;
    // connection pool size per worker
    size_t worker_conn_pool_size;
    // max number of connection per worker 
    size_t worker_max_conn_num;
    // idle connection timeout，unit: second
    time_t idle_connection_timeout;
    // checksum rpc message when it is sent
    bool enable_checksum;
    // time interval to check idle connection
    uint64_t check_idle_connection_interval_ms;
    // time interval to keep alive
    uint64_t keep_alive_interval_ms;

    // rate limiter
    size_t shards;
    uint32_t limit_per_shard;
    // token number refilled per second
    double refill_rate;

    uint16_t console_port;

    std::shared_ptr<TimeWheelTimer> timer;

    CommonOption() 
        : worker_num(0),
          worker_coroutine_num(0),
          worker_conn_pool_size(0),
          worker_max_conn_num(0),
          idle_connection_timeout(0),
          enable_checksum(false),
          check_idle_connection_interval_ms(0),
          keep_alive_interval_ms(0),
          shards(0),
          limit_per_shard(0),
          refill_rate(0),
          console_port(0),
          timer(nullptr) {
    }

    CommonOption(const CommonOption& opt)
        : worker_num(opt.worker_num),
          worker_coroutine_num(opt.worker_coroutine_num),
          worker_conn_pool_size(opt.worker_conn_pool_size),
          worker_max_conn_num(opt.worker_max_conn_num),
          idle_connection_timeout(opt.idle_connection_timeout),
          enable_checksum(opt.enable_checksum),
          check_idle_connection_interval_ms(
            opt.check_idle_connection_interval_ms),
          keep_alive_interval_ms(opt.keep_alive_interval_ms),
          shards(opt.shards),
          limit_per_shard(opt.limit_per_shard),
          refill_rate(opt.refill_rate),
          console_port(opt.console_port),
          timer(opt.timer) {
    }

    CommonOption& operator = (const CommonOption& opt) {
        if (this != &opt) {
            worker_num = opt.worker_num;
            worker_coroutine_num = opt.worker_coroutine_num;
            worker_conn_pool_size = opt.worker_conn_pool_size;
            worker_max_conn_num = opt.worker_max_conn_num;
            idle_connection_timeout = opt.idle_connection_timeout;
            enable_checksum = opt.enable_checksum;
            check_idle_connection_interval_ms = 
                opt.check_idle_connection_interval_ms;
            keep_alive_interval_ms = opt.keep_alive_interval_ms;
            shards = opt.shards;
            limit_per_shard = opt.limit_per_shard;
            refill_rate = opt.refill_rate;
            console_port = opt.console_port;
            timer = opt.timer;
        }
        return *this;
    }
};

// current service configuration
struct ServiceAddrOption {
    // service identification
    std::string service_name;
    std::string ip;
    // listen port
    uint32_t port;
    // true:ipv6, false:ipv4
    bool is_ipv6;
};
    
class Server;
class Worker;
class ServerOption;
class ClientOption;
using option = std::function<bool (ServerOption*)>;

class ServerOption {
public:
    ServerOption() {}
    ServerOption(const std::vector<option>& vec_opt) {
        init(vec_opt);
    }
    ~ServerOption() = default;

    void init(const std::vector<option>& vec_opt) {
        for (auto & func : vec_opt) {
            func(this);
        }
    }

    bool setServiceAddrOption(const ServiceAddrOption& opt) {
        service_addr_option_ = opt;
        return true;
    }
    bool setCommonOption(const CommonOption& opt) {
        common_option_ = opt;
        return true;
    }

    bool setTargetServiceOption(const std::vector<ClientOption>& opt) {
        target_service_options_ = opt;
        return true;
    }

    static option createServiceAddrOption(const ServiceAddrOption& a) {
        option opt = [a] (ServerOption* opts) -> bool {
            return opts->setServiceAddrOption(a);
        };
        return opt;
    }
    
    static option createCommonOption(const CommonOption& a) {
        option opt = [a] (ServerOption* opts) -> bool {
            return opts->setCommonOption(a);
        };
        return opt;
    }

    static option createTargetServiceOption(const std::vector<ClientOption>& a) {
        option opt = [a] (ServerOption* opts) -> bool {
            return opts->setTargetServiceOption(a);
        };
        return opt;
    }

    friend class Server;
    friend class Watcher;
    friend class Worker;

private:
    ServiceAddrOption service_addr_option_;
    CommonOption common_option_;
    std::vector<ClientOption> target_service_options_;
};
    
struct ClientOption {
    ServiceAddrOption target_service;
    size_t max_client_num;
    uint32_t connect_timeout_ms;
    uint32_t heartbeat_req_timeout_ms;
    uint32_t heartbeat_max_fail_count;
    uint32_t unhealthy_duration_ms;
    uint32_t max_reconnect_count;
    
    ClientOption()
        : max_client_num(4),
          connect_timeout_ms(3000),
          heartbeat_req_timeout_ms(8000),
          heartbeat_max_fail_count(3),
          unhealthy_duration_ms(30000),
          max_reconnect_count(3) {
    }

    ClientOption(const ClientOption& opt) 
        : target_service(opt.target_service),
          max_client_num(opt.max_client_num),
          connect_timeout_ms(opt.connect_timeout_ms),
          heartbeat_req_timeout_ms(opt.heartbeat_req_timeout_ms),
          heartbeat_max_fail_count(opt.heartbeat_max_fail_count),
          unhealthy_duration_ms(opt.unhealthy_duration_ms),
          max_reconnect_count(opt.max_reconnect_count) {
    }

    ClientOption& operator = (const ClientOption& opt) {
        if (this != &opt) {
            target_service = opt.target_service;
            max_client_num = opt.max_client_num;
            connect_timeout_ms = opt.connect_timeout_ms;
            heartbeat_req_timeout_ms = opt.heartbeat_req_timeout_ms;
            heartbeat_max_fail_count = opt.heartbeat_max_fail_count;
            unhealthy_duration_ms = opt.unhealthy_duration_ms;
            max_reconnect_count = opt.max_reconnect_count;
        }
        return *this;
    }

    void setServiceAddrOption(const ServiceAddrOption& opt) {
        target_service = opt;
    }
};

} // namespace dandelion
#endif // __OPTION_H__
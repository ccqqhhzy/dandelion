#include <iostream>
#include <thread>
#include <vector>
#include <atomic>
#include <chrono>
#include <iomanip>

#include "core/worker.h"
#include "core/rate_limiter.h"
#include "client/rpc_client.h"
#include "client/rpc_client.tpp"
#include "dispatcher_pb/protocol_pb.h"
#include "echo.pb.h"
#include "proto_cc/book.h"


using namespace dandelion;
using namespace std;


class Benchmark {
public:
    struct Config {
        std::string target_ip = "127.0.0.1";
        uint32_t target_port = 8080;
        int worker_count = 10;
        int coroutines_per_worker = 80;
        int max_client_num_per_addr = 8;  // max client num of per target service
        int total_requests = 1000000;
        int timeout_ms = 3000;            // request timeout or connection timeout
        bool random_payload = true;
        int min_payload_size = 128;
        int max_payload_size = 256;
        bool use_protobuf = true;
    };
    
    struct WorkerStats {
        std::atomic<uint64_t> success{0};
        std::atomic<uint64_t> total_latency_us{0};
        std::atomic<uint64_t> timeout{0};
        std::atomic<uint64_t> failed{0};
    };
    
    Benchmark(const Config& config) : config_(config) {}
    
    void run();

private:
    void createWorkers();
    void runWorkerBenchmark(int worker_id);
    void printProgress();
    void printReport(int64_t elapsed_ms);
    std::string generateRandomString(size_t length);


    Config config_;
    std::vector<std::shared_ptr<Worker>> workers_;
    std::vector<std::shared_ptr<WorkerStats>> worker_stats_;
    std::atomic<int> workers_completed_{0};    
};

void Benchmark::run() {
    createWorkers();
    
    std::cout << "Starting benchmark..." << std::endl;
    std::cout << "Workers: " << config_.worker_count 
              << ", Coroutines/Worker: " << config_.coroutines_per_worker
              << ", Total Concurrency: " << config_.worker_count * 
                                    config_.coroutines_per_worker
              << std::endl;
    
    auto start_time = std::chrono::steady_clock::now();
    
    for (int i = 0; i < config_.worker_count; ++i) {
        workers_[i]->enqueueInLoop([this, i]() {
            runWorkerBenchmark(i);
        });
    }

    while (workers_completed_.load() < config_.worker_count) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        printProgress();
    }
    
    auto end_time = std::chrono::steady_clock::now();
    auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        end_time - start_time).count();
    
    printReport(elapsed_ms);
}
    
void Benchmark::createWorkers() {
    auto timer = std::make_shared<TimeWheelTimer>(1024*1024, 50, 50, 50, 20);
    timer->start();
    ClientOption client_opt;
    client_opt.target_service.service_name = "server_test";
    client_opt.target_service.ip = config_.target_ip;
    client_opt.target_service.port = config_.target_port;
    client_opt.target_service.is_ipv6 = false;
    client_opt.connect_timeout_ms = config_.timeout_ms;
    client_opt.heartbeat_req_timeout_ms = 5000;
    client_opt.max_client_num = config_.max_client_num_per_addr;

    CommonOption common_opt;
    common_opt.worker_num = config_.worker_count;
    common_opt.worker_coroutine_num = 1024;
    common_opt.worker_conn_pool_size = 256;
    common_opt.worker_max_conn_num = 256;
    common_opt.idle_connection_timeout = 60;
    common_opt.keep_alive_interval_ms = 20000;
    common_opt.enable_checksum = true;
    common_opt.shards = 5;
    common_opt.limit_per_shard = 50000;
    common_opt.refill_rate = 50000;
    common_opt.timer = timer;

    ServerOption server_opt;
    server_opt.setCommonOption(common_opt);
    server_opt.setTargetServiceOption({client_opt});
    
    // Create Workers
    for (int i = 0; i < config_.worker_count; ++i) {
        auto worker = std::make_shared<Worker>(server_opt);
        worker->setPrepareProtobufCallback([]() {
            echo_proto::EchoReq::descriptor();
            echo_proto::EchoRsp::descriptor();
        });
        worker->start();
        workers_.push_back(worker);
        worker_stats_.push_back(std::make_shared<WorkerStats>());
    }

    // Wait for all workers start completily
    for (auto &worker : workers_) {
        int retry_count = 0;
        while (worker->getScheduler() == nullptr && retry_count < 30) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            retry_count++;
        }
    }
}
    
void Benchmark::runWorkerBenchmark(int worker_id) {
    auto worker = workers_[worker_id];
    auto scheduler = worker->getScheduler();
    auto stats = worker_stats_[worker_id];
    
    int per_coro = config_.total_requests / 
        (config_.worker_count * config_.coroutines_per_worker);
    // 余数均摊到各个协程
    int remainder = config_.total_requests % 
        (config_.worker_count * config_.coroutines_per_worker);
    
    int worker_start_index = worker_id * config_.coroutines_per_worker;
    
    std::vector<std::shared_ptr<Coroutine>> coroutines;
    
    // 创建多个协程并发执行
    for (int c = 0; c < config_.coroutines_per_worker; ++c) {
        // 计算当前协程的全局索引
        int global_co_index = worker_start_index + c;

        // 分配请求数：前 remainder 个协程多执行 1 次
        int this_coro_requests = per_coro + 
            (global_co_index < remainder ? 1 : 0);

        if (config_.use_protobuf) {
            auto co = scheduler->start("bench_w" + 
                std::to_string(worker_id) + "_c" + std::to_string(c),
                [this, worker, stats, this_coro_requests]() {
                    // local statistics per coroutine
                    uint64_t local_success = 0;
                    uint64_t local_latency_us = 0;
                    uint64_t local_timeout = 0;
                    uint64_t local_failed = 0;

                    echo_proto::EchoReq req;
                    req.set_type(3);
                
                    // prepare payload
                    std::string fixed_payload;
                    if (!config_.random_payload) {
                        fixed_payload = generateRandomString(
                            config_.min_payload_size);
                        req.set_info(fixed_payload);
                    }
                    
                    for (int i = 0; i < this_coro_requests; ++i) {
                        if (config_.random_payload) {
                            size_t payload_size = config_.min_payload_size +
                                (rand() % (config_.max_payload_size - 
                                    config_.min_payload_size + 1));
                            req.set_info(generateRandomString(payload_size));
                        } else if (i == 0) {
                            req.set_info(fixed_payload);
                        }
                        
                        auto start = std::chrono::steady_clock::now();
                        
                        std::shared_ptr<echo_proto::EchoRsp> rsp;
                        auto result = worker->getRpcClient("server_test")->
                            coSyncCall<echo_proto::EchoReq, 
                                       echo_proto::EchoRsp, 
                                       ProtocolType::ProtoBuf>(
                                req, rsp, config_.timeout_ms);
                        
                        auto end = std::chrono::steady_clock::now();
                        auto latency_us = std::chrono::duration_cast<
                            std::chrono::microseconds>(end - start).count();
                    
                        if (result.error_code == RpcErrorCode::Success) {
                            local_success++;
                            local_latency_us += latency_us;
                        } else if (result.error_code == RpcErrorCode::Timeout) {
                            local_timeout++;
                        } else {
                            local_failed++;
                        }
                    }
                    
                    stats->success += local_success;
                    stats->total_latency_us += local_latency_us;
                    stats->timeout += local_timeout;
                    stats->failed += local_failed;
                });
                
            if (co) {
                coroutines.push_back(co);
            }
        } else {
            auto co = scheduler->start("bench_w" + 
                std::to_string(worker_id) + "_c" + std::to_string(c),
                [this, worker, stats, this_coro_requests]() {
                    // local statistics per coroutine
                    uint64_t local_success = 0;
                    uint64_t local_latency_us = 0;
                    uint64_t local_timeout = 0;
                    uint64_t local_failed = 0;
                    
                    BookReq req;
                    req.name = generateRandomString(10);
                    req.age = rand() % 100;

                    // add ramdom number of books
                    int book_count = rand() % 5 + 1;
                    for (int i = 0; i < book_count; ++i) {
                        req.book.push_back(generateRandomString(15));
                    }

                    // add random number of details
                    int detail_count = rand() % 3;
                    for (int i = 0; i < detail_count; ++i) {
                        std::map<std::string, std::string> detail_map;
                        detail_map[generateRandomString(5)] = generateRandomString(10);
                        req.detail.push_back(detail_map);
                    }
                    req.extend["test"] ="abcdefghijklmnopqrstuvwxyz123456789123456789"
                                        "abcdefghijklmnopqrstuvwxyz123456789123456789"
                                        "abcdefghijklmnopqrstuvwxyz123456789123456789"
                                        "abcdefghijklmnopqrstuvwxyz123456789123456789";
                    
                    for (int i = 0; i < this_coro_requests; ++i) {
                        auto start = std::chrono::steady_clock::now();
                    
                        std::shared_ptr<BookRsp> rsp;
                        auto result = worker->getRpcClient("server_test")->
                            coSyncCall<BookReq,
                                       BookRsp, 
                                       ProtocolType::BinaryStruct>(
                                req, rsp, config_.timeout_ms);
                    
                        auto end = std::chrono::steady_clock::now();
                        auto latency_us = std::chrono::duration_cast<
                            std::chrono::microseconds>(end - start).count();
                    
                        if (result.error_code == RpcErrorCode::Success) {
                            local_success++;
                            local_latency_us += latency_us;
                        } else if (result.error_code == RpcErrorCode::Timeout) {
                            local_timeout++;
                        } else {
                            local_failed++;
                        }
                    }
                    
                    stats->success += local_success;
                    stats->total_latency_us += local_latency_us;
                    stats->timeout += local_timeout;
                    stats->failed += local_failed;
                });
            
            if (co) {
                coroutines.push_back(co);
            }
        }
    }
        
    for (auto& co : coroutines) {
        scheduler->wait(co);
    }
    
    workers_completed_++;
}

void Benchmark::printProgress() {
    static auto last_print = std::chrono::steady_clock::now();
    auto now = std::chrono::steady_clock::now();
    
    if (now - last_print < std::chrono::seconds(2)) {
        return;
    }
    last_print = now;
    
    uint64_t total_success = 0;
    for (auto& stats : worker_stats_) {
        total_success += stats->success.load();
    }
    
    double progress = 100.0 * total_success / config_.total_requests;
    std::cout << "\r Progress: " << std::fixed << std::setprecision(1) 
              << progress << "% (" << total_success << "/" 
              << config_.total_requests << ")"
              << std::flush;
}
    
void Benchmark::printReport(int64_t elapsed_ms) {
    uint64_t total_success = 0;
    uint64_t total_latency_us = 0;
    uint64_t total_timeout = 0;
    uint64_t total_failed = 0;
    
    for (auto& stats : worker_stats_) {
        total_success += stats->success.load();
        total_latency_us += stats->total_latency_us.load();
        total_timeout += stats->timeout.load();
        total_failed += stats->failed.load();
    }
    
    double qps = total_success * 1000.0 / elapsed_ms;
    double avg_latency_ms = (total_success > 0) ? 
        (total_latency_us / 1000.0 / total_success) : 0;
        
    std::cout << "\n\n========== Benchmark Report ==========\n";
    std::cout << "Target: " << config_.target_ip << ":" << config_.target_port <<"\n";
    std::cout << "Workers: " << config_.worker_count << "\n";
    std::cout << "Coroutines/Worker: " << config_.coroutines_per_worker << "\n";
    std::cout << "Total Concurrency: " << config_.worker_count * 
                                    config_.coroutines_per_worker << "\n";
    std::cout << "Total Requests: " << config_.total_requests << "\n";
    std::cout << "Total Time: " << elapsed_ms << " ms\n";
    std::cout << "\nResults:\n";
    std::cout << "  QPS: " << std::fixed << std::setprecision(2) << qps << "\n";
    std::cout << "  Success: " << total_success << " (" 
              << (100.0 * total_success / config_.total_requests) << "%)\n";
    std::cout << "  Timeout: " << total_timeout << "\n";
    std::cout << "  Failed: " << total_failed << "\n";
    std::cout << "  Avg Latency: " << avg_latency_ms << " ms\n";
        

    if (qps >= 100000) {
        std::cout << "\n Target QPS 100,000 achieved!\n";
    } else {
        std::cout << "\n Target QPS 100,000 not reached. \n";
    }
    std::cout << "======================================\n";
}
    
std::string Benchmark::generateRandomString(size_t length) {
    static const char charset[] ="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    std::string result;
    result.reserve(length);
    for (size_t i = 0; i < length; ++i) {
        result += charset[rand() % (sizeof(charset) - 1)];
    }
    return result;
}

int main(int argc, char* argv[]) {
    Benchmark::Config config;
    
    if (argc < 3) {
        std::cout << "Usage: " << argv[0] 
            << " <server_ip> <port> [workers] [client_num] "
               "[coroutines_per_worker] [total_requests] [protocol]" 
            << std::endl;
        return -1;
    }
    
    config.target_ip = argv[1];
    config.target_port = std::stoi(argv[2]);
    
    if (argc > 3) config.worker_count = std::stoi(argv[3]);
    if (argc > 4) config.max_client_num_per_addr = std::stoi(argv[4]);
    if (argc > 5) config.coroutines_per_worker = std::stoi(argv[5]);
    if (argc > 6) config.total_requests = std::stoi(argv[6]);
    if (argc > 7) config.use_protobuf = (std::stoi(argv[7]) == 1);

    LoggerConfig logger_config;
    logger_config.identify = "benchmark_test";
    logger_config.log_file = "/var/tmp/benchmark_test.log";
    logger_config.max_size = 1024*1024*100;
    logger_config.max_files = 5;
    logger_config.rotate_on_open = true;
    logger_config.log_level = spdlog::level::debug;

    initLog(logger_config);    

    std::cout << "=== Configuration ===\n";
    std::cout << "Server: " << config.target_ip << ":" << config.target_port << "\n";
    std::cout << "Protocol: " << (config.use_protobuf ? "protobuf" : "binary struct") << "\n";
    std::cout << "current workers: " << config.worker_count << "\n";
    std::cout << "=====================\n\n";
    
    Benchmark benchmark(config);
    benchmark.run();
    
    return 0;
}
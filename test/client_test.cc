// test/client_test.cpp
#include <iostream>
#include <thread>
#include <chrono>

#include "core/worker.h"
#include "core/rate_limiter.h"
#include "client/rpc_client.h"
#include "client/rpc_client.tpp"
#include "dispatcher_pb/protocol_pb.h"
#include "echo.pb.h"
#include "proto_cc/book.h"
#include "common/log.h"


using namespace dandelion;
using namespace std;

void testRpcCall() {
    cout << "=== testRpcCall, start ===" << endl;

    auto worker = Worker::current();
    
    echo_proto::EchoReq req;
    req.set_type(1);
    req.set_info("req from client_test");
    
    std::shared_ptr<echo_proto::EchoRsp> rsp;
    
    auto client = worker->getRpcClient("server_test");
    if (!client) {
        cout << "get client failed!" << endl;
        return;
    }

    auto result = client->coSyncCall<
            echo_proto::EchoReq, 
            echo_proto::EchoRsp, 
            ProtocolType::ProtoBuf>(
        req, rsp, 3000);
    
    if (result.error_code == RpcErrorCode::Success) {
        cout << "rpc echo_req ok, response:" << rsp->info() << endl;
    } else {
        cout << "rpc echo_req failed:" << result.error_message << endl;
    }

    cout << "=== testRpcCall, end ===" << endl;
}

void testWaitForRpcCoroutine() {
    cout << "=== testWaitForRpcCoroutine, start ===" << endl;

    auto worker = Worker::current();
    auto scheduler = worker->getScheduler();
    auto book_req_co = scheduler->start("rpc book_req", [&worker]() {
        BookReq req;
        req.name = "jesse";
        req.age = 26;
        req.book.push_back("aaa");
        req.book.push_back("bbb");
        map<string,string> vs;
        vs["jesse"] = "white";
        vs["kb"] = "mj";
        req.detail.push_back(vs);
        req.extend["sky"]="rainbow";

        std::shared_ptr<BookRsp> rsp;
        
        auto client = worker->getRpcClient("server_test");
        if (!client) {
            cout << "get client failed!" << endl;
            return;
        }

        auto result = client->coSyncCall<
            BookReq,
            BookRsp, 
            ProtocolType::BinaryStruct
        >(req, rsp, 3000);
        
        if (result.error_code == RpcErrorCode::Success) {
            cout << "rpc book_req ok, response:" << rsp->dump() << endl;
        } else {
            cout << "rpc book_req failed:" << result.error_message << endl;
        }
    });

    scheduler->wait(book_req_co);

    cout << "=== testWaitForRpcCoroutine, end ===" << endl;
}

void testAsyncCallWithCallback() {
    cout << "=== test asyncCall with callback, start ===" << endl;

    auto worker = Worker::current();
    auto client = worker->getRpcClient("server_test");
    if (!client) {
        cout << "get client failed!" << endl;
        return;
    }

    echo_proto::EchoReq req;
    req.set_type(3);
    req.set_info("testAsyncCallWithCallback");

    client->asyncCall<
            echo_proto::EchoReq, 
            echo_proto::EchoRsp, 
            ProtocolType::ProtoBuf>(
        req, 3000, [](const std::shared_ptr<echo_proto::EchoRsp>& rsp) {
            if (!rsp) {
                cout << "rpc echo_req timeout" << endl;
            }
            cout << "rpc echo_req ok, response:" << rsp->info() << endl;
        });

    cout << "=== test asyncCall with callback, end ===" << endl; 
}

void testClientConnection(const ClientOption& client_opt, 
                          const CommonOption& common_opt,
                          std::shared_ptr<Worker> worker,
                          uint32_t client_num) {
    cout << "=== test testClientConnection, start ===" << endl;

    // RpcClient should be created in worker thread 
    worker->enqueueInLoop([client_opt, common_opt, worker, client_num]() {
        vector<std::shared_ptr<RpcClient>> clients;
        for (uint32_t i = 0; i < client_num; ++i) {
            auto client = std::make_shared<RpcClient>(
                worker, client_opt, common_opt);
            if (!client->ok()) {
                continue;
            }
            clients.push_back(client);

            if (i % 1000 == 0) {
                auto scheduler = worker->getScheduler();
                scheduler->sleep(5);
            }
        }

        cout << "client_num:" << client_num << "," 
            << "client_num_ok:" << clients.size()
            << endl;
    });
}

int main(int argc, char* argv[]) {
    GOOGLE_PROTOBUF_VERIFY_VERSION;

    if (argc != 3) {
        cout << "usage:" << argv[0] << " [ip] [port]" << endl;
        return -1;
    }
    std::string target_ip = "127.0.0.1";
    uint32_t target_port = 8080;
    
    if (argc > 1) target_ip = argv[1];
    if (argc > 2) target_port = std::stoi(argv[2]);
    
    cout << "Connecting to " << target_ip << ":" << target_port << endl;

    LoggerConfig logger_config;
    logger_config.identify = "client_test";
    logger_config.log_file = "/var/tmp/client_test.log";
    logger_config.max_size = 1024*1024*100;
    logger_config.max_files = 5;
    logger_config.rotate_on_open = true;
    logger_config.log_level = spdlog::level::debug;

    initLog(logger_config);

    auto timer = std::make_shared<TimeWheelTimer>(1024*1024, 50, 50, 50, 20);
    timer->start();

    ClientOption client_opt;
    client_opt.target_service.service_name = "server_test";
    client_opt.target_service.ip = target_ip;
    client_opt.target_service.port = target_port;
    client_opt.target_service.is_ipv6 = false;
    client_opt.connect_timeout_ms = 5000;
    client_opt.heartbeat_req_timeout_ms = 5000;
    client_opt.unhealthy_duration_ms = 30000;
    client_opt.max_reconnect_count = 3;
        
    CommonOption common_opt;
    common_opt.worker_num = 1;
    common_opt.worker_coroutine_num = 1;
    common_opt.worker_conn_pool_size = 2;
    common_opt.worker_max_conn_num = 2;
    common_opt.idle_connection_timeout = 60;
    common_opt.keep_alive_interval_ms = 10000;
    common_opt.enable_checksum = true;
    common_opt.shards = 5;
    common_opt.limit_per_shard = 50000;
    common_opt.refill_rate = 50000;
    common_opt.timer = timer;

    RateLimiter::getInstance().init(common_opt.shards,
                                    common_opt.limit_per_shard,
                                    common_opt.refill_rate);

    ServerOption server_opt;
    server_opt.setCommonOption(common_opt);
    std::vector<ClientOption> client_opts;
    client_opts.push_back(client_opt);
    server_opt.setTargetServiceOption(client_opts);

    auto worker = std::make_shared<Worker>(server_opt);
    worker->start();  

    worker->enqueueInLoop([]() {
        testRpcCall();
    }); 

    worker->enqueueInLoop([]() {
        testWaitForRpcCoroutine();
    });

    worker->enqueueInLoop([]() {
        testAsyncCallWithCallback();
    });

    // waiting for the worker thread to start up completely
    int retry_count = 0;
    while (worker->getScheduler() == nullptr 
            && retry_count < 30) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        retry_count++;
    }

    uint32_t client_num = 10000;
    testClientConnection(client_opt, common_opt, worker, client_num);

    sleep(20);

    cout << "Client test finished" << endl;
    return 0;
}


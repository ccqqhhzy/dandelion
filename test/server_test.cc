// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#include <iostream>
#include <cstdlib>
#include <cstdio>

#include "echo.pb.h"
#include "proto_cc/book.h"

#include "core/connection.h"
#include "core/server.h"
#include "core/option.h"
#include "common/log.h"
#include "coroutine/scheduler.h"
#include "timer/timewheel_timer/timewheel_timer.h"
#include "client/rpc_client.h"


using namespace google::protobuf;
using namespace echo_proto;

using namespace std;
using namespace dandelion;
using namespace cc;


class EchoService {
public:
    using EchoReqPtr = std::shared_ptr<echo_proto::EchoReq>;
    using EchoRspPtr = std::shared_ptr<echo_proto::EchoRsp>;

    static EchoService& getInstance() {
    	static EchoService instance;
    	return instance;
    }

    void onEchoReq(const EchoReqPtr& req, const EchoRspPtr& rsp) {
        rsp->set_error_code(0);
        rsp->set_type(req->type());
        
        if (req->type() == 1) {
            // test stack extend
            recursiveFunction(300);

            std::string info;
            auto scheduler = Scheduler::getLocalScheduler();
            auto co = scheduler->start("queryInfo", 
                [this, &info]() {
                    info = this->queryInfo();
            });

            scheduler->wait(co);
            rsp->set_info(info);
        } else if (req->type() == 2) {
            // test rpc
            auto worker = Worker::current();
            auto client = worker->getRpcClient("server_other");
            if (client) {
                echo_proto::EchoReq req1;
                req1.set_type(3);
                req1.set_info("request from server_test");
                
                std::shared_ptr<echo_proto::EchoRsp> rsp1;

                auto result = client->coSyncCall<
                        echo_proto::EchoReq, 
                        echo_proto::EchoRsp, 
                        ProtocolType::ProtoBuf
                    >(req1, rsp1, 3000);
                
                if (result.error_code == RpcErrorCode::Success) {
                    rsp->set_info("rsp from server_test, rpc ok," + rsp1->info());
                } else {
                    rsp->set_info("rsp from server_test, rpc fail");
                }
            }
        } else {
            // test echo
            rsp->set_info(req->info());
        }
    }

private:
	EchoService() {}

    std::string queryInfo() {
        // test stack extend
        recursiveFunction(100);
        
        return "hello everyone!";
    }

    void recursiveFunction(int depth) {
        if (depth <= 0) return;

        char buffer[1024];
        for (size_t i = 0; i < sizeof(buffer); i++) {
            buffer[i] = depth & 0xFF;
        }
    
        recursiveFunction(depth - 1);
    }
};

///////////////////////////////////////////////////////////

class BookService {
public:
    using BookReqPtr = std::shared_ptr<BookReq>;
    using BookRspPtr = std::shared_ptr<BookRsp>;

    static BookService& getInstance() {
        static BookService instance;
        return instance;
    }

    void onBookReq(const BookReqPtr& req, const BookRspPtr& rsp) {
        rsp->setErrorCode(0);
        rsp->setErrorMsg("");
        rsp->extend[req->name] = std::to_string(req->age);
        rsp->extend["hello"] = "hello world!"
            "ABCDEFGHIJKLMNOPQRSTUVWXYZ abcdefghijklmnopqrstuvwxyz"
            "ABCDEFGHIJKLMNOPQRSTUVWXYZ abcdefghijklmnopqrstuvwxyz"
            "ABCDEFGHIJKLMNOPQRSTUVWXYZ abcdefghijklmnopqrstuvwxyz";
    }

private:
    BookService() {}
};

///////////////////////////////////////////////////////////

int main(int argc, char *argv[]) {
    GOOGLE_PROTOBUF_VERIFY_VERSION;

    if (argc != 4) {
        cout << "usage:" << argv[0] << " [worker_num] [ip] [port]" << endl;
        return -1;
    }

    int worker_num = atoi(argv[1]);
    string ip = argv[2];
    int port = atoi(argv[3]);

    bool isIPv6 = ip.size() > 2 && ip.find(":") != string::npos ? true : false;
    cout << "worker_num:" << worker_num << endl;

    LoggerConfig logger_config;
    logger_config.identify = "server_test";
    logger_config.log_file = "/var/tmp/server_test.log";
    logger_config.max_size = 1024*1024*100;
    logger_config.max_files = 5;
    logger_config.rotate_on_open = true;
    logger_config.log_level = spdlog::level::debug;

    initLog(logger_config);

    auto timer = std::make_shared<TimeWheelTimer>(1024*1024, 50, 50, 50, 20);
    timer->start();

    ServiceAddrOption service_addr_option;
    service_addr_option.service_name = "server_test";
    service_addr_option.ip = ip;
    service_addr_option.port = port;
    service_addr_option.is_ipv6 = isIPv6;

    CommonOption commonOption;
    commonOption.worker_num = worker_num;
    commonOption.worker_coroutine_num = 1024;
    commonOption.worker_conn_pool_size = 10000;
    commonOption.worker_max_conn_num = 10000;
    commonOption.idle_connection_timeout = 30;
    commonOption.check_idle_connection_interval_ms = 15000;
    commonOption.keep_alive_interval_ms = 20000;
    commonOption.enable_checksum = true;
    commonOption.shards = 5;
    commonOption.limit_per_shard = 50000;
    commonOption.refill_rate = 50000;
    commonOption.console_port = port + 10000;
    commonOption.timer = timer;

    // worker can connect multi target services.
    // note: don't connect itself, connection will be refused 
    //       before it starts up.
    ClientOption client_opt;
    client_opt.target_service.service_name = "server_other";
    client_opt.target_service.ip = "127.0.0.1";
    client_opt.target_service.port = 8081;
    client_opt.target_service.is_ipv6 = false;
    client_opt.connect_timeout_ms = 3000;
    client_opt.heartbeat_req_timeout_ms = 5000;
    std::vector<ClientOption> client_options;
    client_options.push_back(client_opt);

    vector<option> vec_opt;
    vec_opt.push_back(ServerOption::createServiceAddrOption(service_addr_option));
    vec_opt.push_back(ServerOption::createCommonOption(commonOption));
    vec_opt.push_back(ServerOption::createTargetServiceOption(client_options));

    Server server(vec_opt);

    server.setPrepareProtobufCallback([]() {
            echo_proto::EchoReq::descriptor();
            echo_proto::EchoRsp::descriptor();
        });

    server.registerCallback<EchoReq,EchoRsp,ProtocolType::ProtoBuf>(
        std::bind(&EchoService::onEchoReq, &EchoService::getInstance(),
            std::placeholders::_1, std::placeholders::_2));

    server.registerCallback<BookReq,BookRsp,ProtocolType::BinaryStruct>(
        std::bind(&BookService::onBookReq, &BookService::getInstance(),
            std::placeholders::_1, std::placeholders::_2));

    server.run();
    
    return 0;
}

/*

valgrind --tool=memcheck --leak-check=full ./exe_server_test 1 ::1 8080

 ./exe_server_test 1 ::1 8080

 */

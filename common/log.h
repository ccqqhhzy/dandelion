// Copyright (c) 2023 <York Zeng> All rights reserved.
// Use of this source code is governed by a MIT-style license that can be
// found in the LICENSE file.

#ifndef __LOG_H__
#define __LOG_H__

#include <string>
#include <iostream>

#include "spdlog/spdlog.h"
#include "spdlog/sinks/rotating_file_sink.h"

namespace dandelion {

/**
#define SPDLOG_LEVEL_TRACE 0
#define SPDLOG_LEVEL_DEBUG 1
#define SPDLOG_LEVEL_INFO 2
#define SPDLOG_LEVEL_WARN 3
#define SPDLOG_LEVEL_ERROR 4
#define SPDLOG_LEVEL_CRITICAL 5
#define SPDLOG_LEVEL_OFF 6
*/

inline std::shared_ptr<spdlog::logger> g_logger;


struct LoggerConfig {
    std::string identify; // identify of this process
    std::string log_file; // log file
    size_t max_size;      // max size of file
    size_t max_files;     // max count of file
    bool rotate_on_open;  // true: compress file/clean history log file automatically
    spdlog::level::level_enum log_level;

    LoggerConfig() : 
        max_size(1024 * 1024 * 500),
        max_files(10),
        rotate_on_open(false),
        log_level(spdlog::level::info) {
    }
};

inline void setLogLevel(spdlog::level::level_enum log_level) {
    if (!g_logger) {
        return;
    }

    g_logger->set_level(log_level);  
    g_logger->flush_on(log_level);
}

inline void initLog(const LoggerConfig& config) {
    try {
        // single thread and synchronous mode
        auto sink = std::make_shared<spdlog::sinks::rotating_file_sink_st>(
            config.log_file,
            config.max_size,
            config.max_files,
            config.rotate_on_open
        );

        g_logger = std::make_shared<spdlog::logger>(config.identify, sink);
       
        // pattern:
        // [xxxx-xx-xx 00:00:00.123][INFO][tid:xxx][identify][file:line] message      
        g_logger->set_pattern("[%Y-%m-%d %H:%M:%S.%e][%^%l%$][tid:%t][%n][%s:%#] %v");
 
        setLogLevel(config.log_level);

        spdlog::set_default_logger(g_logger);
    } catch (const spdlog::spdlog_ex& e) {
        std::cout << "initLog failed, what:" << e.what() << std::endl;
    }
}

#define LOG_DEBUG(...)  SPDLOG_LOGGER_DEBUG(g_logger, __VA_ARGS__)
#define LOG_INFO(...)   SPDLOG_LOGGER_INFO(g_logger, __VA_ARGS__)
#define LOG_WARN(...)   SPDLOG_LOGGER_WARN(g_logger, __VA_ARGS__)
#define LOG_ERROR(...)  SPDLOG_LOGGER_ERROR(g_logger, __VA_ARGS__)

} // namespace dandelion
#endif // __LOG_H__

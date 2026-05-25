cmake_minimum_required(VERSION 3.15)
project(dandelion_test LANGUAGES CXX ASM)

# set C++ standard 
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# find Protobuf
find_package(Protobuf REQUIRED)

# define relative path base on current CMakeLists.txt
set(CORE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../core)
set(CLIENT_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../client)
set(DISPATCHER_PB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../dispatcher_pb)
set(DISPATCHER_CC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../dispatcher_cc)
set(COROUTINE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../coroutine)
set(TIMER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../timer/timewheel_timer)
set(COMMON_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../common)
set(KEEPALIVE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../keepalive)

# define proto filepath for protobuf
set(HEARTBEAT_PROTO ${KEEPALIVE_DIR}/proto/heartbeat.proto)
set(ECHO_PROTO ${CMAKE_CURRENT_SOURCE_DIR}/proto_pb/echo.proto)

# auto generate cpp (.cc 和 .h)
# PROTO_SRCS 和 PROTO_HDRS 变量将包含生成的文件路径
protobuf_generate_cpp(PROTO_SRCS PROTO_HDRS ${HEARTBEAT_PROTO} ${ECHO_PROTO})


# -----------------------------------------------------------------------------
# source file
# -----------------------------------------------------------------------------

# Core source file
file(GLOB CORE_SOURCES 
    ${CORE_DIR}/buffer.cc
    ${CORE_DIR}/codec.cc
    ${CORE_DIR}/socket.cc
    ${CORE_DIR}/connection.cc
    ${CORE_DIR}/poller.cc
    ${CORE_DIR}/server.cc
    ${CORE_DIR}/worker.cc
    ${CORE_DIR}/watcher.cc
    ${CORE_DIR}/console.cc
)

# Common source file
file(GLOB COMMON_SOURCES
    ${COMMON_DIR}/util.cc
    ${COMMON_DIR}/crc32c.cc
)

# Dispatcher source file (PB and CC protocol)
file(GLOB DISPATCHER_PB_SOURCES
    ${DISPATCHER_PB_DIR}/protocol_pb.cc
    ${DISPATCHER_PB_DIR}/dispatcher.cc
)
file(GLOB DISPATCHER_CC_SOURCES
    ${DISPATCHER_CC_DIR}/protocol_cc.cc
    ${DISPATCHER_CC_DIR}/dispatcher.cc
)

# Client source file
file(GLOB CLIENT_SOURCES
    ${CLIENT_DIR}/rpc_client.cc
    ${CLIENT_DIR}/rpc_client_pool.cc
)

# Coroutine source file (inclue .S )
file(GLOB COROUTINE_SOURCES
    ${COROUTINE_DIR}/coroutine.cc
    ${COROUTINE_DIR}/scheduler.cc
    ${COROUTINE_DIR}/stack_expansion.cc
    ${COROUTINE_DIR}/swap.S
)

# Timer source file
file(GLOB TIMER_SOURCES
    ${TIMER_DIR}/rdtsc.cc
    ${TIMER_DIR}/timewheel_timer.cc
)

# -----------------------------------------------------------------------------
# build dandelion_core
# -----------------------------------------------------------------------------
# compile all public modules into a static library for multiple test programs to link
add_library(dandelion_core STATIC
    ${CORE_SOURCES}
    ${COMMON_SOURCES}
    ${DISPATCHER_PB_SOURCES}
    ${DISPATCHER_CC_SOURCES}
    ${CLIENT_SOURCES}
    ${COROUTINE_SOURCES}
    ${TIMER_SOURCES}
    ${PROTO_SRCS} # add the generated proto source files
)

# set include directory
target_include_directories(dandelion_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}       # current test dir
    ${CMAKE_CURRENT_SOURCE_DIR}/..    # parent dir of current test
    ${CMAKE_CURRENT_SOURCE_DIR}/proto_pb
    ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/spdlog/include
    ${Protobuf_INCLUDE_DIRS}          # Protobuf include dir
    ${KEEPALIVE_DIR}/proto            # Keepalive proto dir
    ${CMAKE_CURRENT_BINARY_DIR}       # **note**: add the build dir to find the generated proto header files
)

# compile definetions and options
target_compile_definitions(dandelion_core PRIVATE OPT_FPU_MXCSR)
target_compile_options(dandelion_core PRIVATE
    $<$<CONFIG:Debug>:-g -O0 -Wall>
    $<$<CONFIG:Release>:-O3 -Wall>
)

# link Protobuf to dandelion_core
target_link_libraries(dandelion_core PUBLIC ${Protobuf_LIBRARIES})

# -----------------------------------------------------------------------------
# build exe for test
# -----------------------------------------------------------------------------

# Server
add_executable(exe_server_test server_test.cc)
target_link_libraries(exe_server_test PRIVATE dandelion_core pthread)

# Client
add_executable(exe_client_test client_test.cc)
target_link_libraries(exe_client_test PRIVATE dandelion_core pthread)

# Benchmark
add_executable(exe_benchmark_test benchmark_test.cc)
target_link_libraries(exe_benchmark_test PRIVATE dandelion_core pthread)


# dandelion - A Lightweight C++ RPC Framework

**dandelion** is a lightweight Remote Procedure Call (RPC) framework based on C++17, supporting serialization via Protobuf and custom structs. It is designed for high-performance, low-latency communication in distributed systems.

---

## 📌 Features

- **Lightweight Design**: Clean and concise code, easy to understand and extend.
- **Multi-Protocol Support**: Supports Google Protocol Buffers (Protobuf) and custom binary structs (BinaryStruct).
- **Async/Sync Calls**: Flexibly supports synchronous requests and asynchronous callback models, providing coroutine-based synchronous-style calls.
- **Coroutine Support**: Enables synchronous-style programming using coroutines for better readability and efficiency.
- **Modular Architecture**: Clear separation of components, facilitating extension and maintenance.

---

## 🛠️ Build Instructions

### Dependencies

- C++17 or later compiler (g++ / clang++)
- [Google Protocol Buffers](https://developers.google.com/protocol-buffers) (required if using the Protobuf protocol)

### Compilation

```bash
mkdir build
cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j4
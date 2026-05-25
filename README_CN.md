# dandelion - A Lightweight C++ RPC Framework

**dandelion** 是一个基于 C++17 的轻量级远程过程调用（RPC）框架，支持 Protobuf 和自定义结构体序列化。适用于高性能、低延迟的分布式系统通信场景。

---

## 📌 特性

- **轻量设计**：代码简洁，易于理解和二次开发。
- **多协议支持**：支持 Google Protocol Buffers（Protobuf）和自定义结构体（BinaryStruct）。
- **异步/同步调用**：灵活支持同步请求与异步回调模型，提供了同步风格的协程调用
- **支持协程调用**：提供了同步风格的协程调用
- **模块化架构**：组件清晰分离，便于扩展和维护。

---

## 🛠️ 构建方式

### 依赖项

- C++17 或以上版本编译器（g++ / clang++）
- [Google Protocol Buffers](https://developers.google.com/protocol-buffers)（如使用 pb 协议）


### 编译

mkdir build
cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j4


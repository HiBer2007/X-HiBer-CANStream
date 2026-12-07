# X-HiBer-CANStream

把 UART / 类 UART / 内部产生的字节流经 CAN 透传到对端设备，让远端串口"延伸"到另一块板。

```
源（UART 端口 / 内部回调）
  → 每块 chunk 字节打成一个 CANP 包
  → CANP：分片、重传、乱序重组（X-HiBer-CANP）
  → 对端 CANP 重组完成
  → 写入目标（UART 端口 / 内部回调）
```

## 特性

- **串口延伸**：A 板 UART6 ↔ CAN ↔ B 板 UART6，字符流透明
- **多管道**：最多 4 个独立会话，每个会话独立的 `type_id` 与重组状态
- **背压流控**：每 Poll 最多推进 `credit` 块；CANP 发送槽满时立即停手、数据留在源端缓冲，`paused_count` 记录被压次数
- **任意源/汇**：UART 端口、USB CDC，或你自己的回调（`src_fn` / `dst_fn`）
- **独立线程**：`cfg.thread.name` 非空时由 `XH_CANS_v1_StartThreads()` 建线程，与业务线程隔离
- 依赖 `X-HiBer-CANP`、`X-HiBer-UART`；可选 `X-HiBer-CCM`

## C++ 接口（权威）

```cpp
#include "xh_cans.hpp"

XH::CANS::Core::Init();

XH_CANS_Config cfg = {.name = "uart6",
                      .src_port = uart_port,      // 或 .src_fn = MySource
                      .dst_port = uart_port,      // 或 .dst_fn = MySink
                      .type_id = 5u,
                      .chunk = 32u,               // 每包载荷字节数
                      .credit = 4u,               // 每 Poll 最多推进几块
                      .thread = {"cans", 1024u, XH_OS_PRIO_NORMAL, false}};

XH::CANS::Session s;
XH::CANS::Session::Open(&cfg, &s);
XH::CANS::Core::Start();
XH_CANS_v1_StartThreads();          // RTOS 启动后调用一次
```

C 工程用 `xh_cans.h` 的 `XH_CANS_*`，与上面一一对应。

## 快速开始

```cmake
add_subdirectory(submodules/X-HiBer-OS)
add_subdirectory(submodules/X-HiBer-CAN)
add_subdirectory(submodules/X-HiBer-CANP)
add_subdirectory(submodules/X-HiBer-UART)
add_subdirectory(submodules/X-HiBer-CANStream)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE xhiber_canstream)
```

## 实测（两块 RM C 板，CAN1 互联）

```
cans_threads=0
CAN tx=6882 rx=6248 gaps=1756 bad=0 pkt=200/192 cs=0/201/2412 pbad=1 plen=100 cstx=13731 csdrop=1628 cboff=0
```

- `cs=` 依次是 `frames_sent / frames_received / bytes_out`；
- 板A 每 100 ms 产生一条 12 字节的 `S:xxxxxxxx\r\n`，板B 收到 **201 帧 / 2412 字节**（201 × 12，精确无损）；
- 同板并存的 CANP 自测流量投递率 96%，说明流式会话与业务共存无干扰。

## 注意事项

- **线程栈**：接入流式会话后调用链变深（`Poll → StepSession → PushSink → UART Write → PumpTx → HAL`），
  线程栈建议 **≥ 2 KB**。栈不够时表现为 HardFault 且捕获帧是乱码（`pc` 不是合法地址）——先查栈，别查指针。
- `XH_CANS_v1_Open` 内部注册 CANP 类型时要求显式 `max_size`，库已按 `chunk + 8` 自动给出。
- 带宽上限：CAN 1 Mbps 下 12 字节载荷需要 4 帧/包；与其它业务共享时要预留带宽。

## 文档

| 文档 | 内容 |
| --- | --- |
| [docs/quickstart.md](docs/quickstart.md) | 会话配置、流控、故障处理 |

## 状态

`0.1.0`：多管道、背压流控、会话线程已实现并通过双板联调。

## 许可

LGPL-3.0，见 [LICENSE](LICENSE)。

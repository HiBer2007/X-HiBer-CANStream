# X-HiBer-CANStream

**CAN 之上的字节流会话层**：把「源端字节流」（UART 端口 / USB CDC / 内部回调产生的数据）经 X-HiBer-CANP 透传到对端设备，再原样写入「目标端」（UART 端口或回调）——相当于把一块板子的串口延伸到另一块板子。在 CANP 的包语义之上提供流式会话、信用流控与两种成帧模式。

本文面向把本库集成进自己固件工程的嵌入式工程师，全部内容以仓库源码（`include/`、`src/module/`）为准。

## 数据通路

```
源（XH_UART 端口 / src_fn 回调）
  → 每次 Poll 取最多 credit 块（每块 chunk 字节）
  → 每块打成一个 CANP 包（X-HiBer-CANP 负责分片 / 重传 / 乱序重组）
  → CAN 总线
  → 对端 CANP 重组完成
  → 写入目标（XH_UART 端口 / dst_fn 回调）
```

## 定位

- 本库只做**流 / 会话**语义：一个会话一个方向，双向链路两端各开一条（`type_id` 不同）；包的分片、补发、协商全部由 X-HiBer-CANP 承担。
- 源与汇都是可插拔的：`XH_UART` 端口句柄，或者你自己的回调（`src_fn` / `dst_fn`）。回调路径下不需要 X-HiBer-UART。
- 本库不直接接触 CAN 驱动；CANP 层怎么接总线（X-HiBer-CAN 信道或外部 transport）与本层无关。

## 两种成帧模式

`XH_CANS_Config.record` 选择语义：

| | `XH_CANS_RECORD_STREAM`（默认） | `XH_CANS_RECORD_FIXED` |
| --- | --- | --- |
| 语义 | **字节流**：源端有多少发多少，每块最多 `chunk` 字节，尾块按实际长度发出 | **定长记录**：源端攒满 `record_len` 字节才发一包，每包恰好一条记录 |
| 不足一块的数据 | 立即发出 | 暂存在会话内部缓冲，凑满一条才交给 CAN |
| 接收端看到的 | 连续字节流，包边界不携带语义 | 每个到达的包 = 一条完整记录（边界即包边界） |
| 典型场景 | UART / USB CDC 透传、日志流等按「字节顺序」消费的数据 | SPI 事务等必须保边界的定长记录：一次 CS 拉高即一次事务结束，字节流模式会让对端无法判断事务边界；以及任何对端必须「整条」消费的定长采样帧 |
| 配置约束 | `record_len` 不使用 | `record_len` 须为 1..`chunk`（一条记录必须装得进一个 CANP 包），否则 `Open` 返回 `XH_STATUS_ARG_ERR` |

选型规则：对端按字节顺序解流用 STREAM；对端按记录消费且记录长度固定用 RECORD_FIXED。带帧头 / 分隔符的**变长**记录仍用 STREAM，由上层协议自行解帧。

## 特性

- **多会话**：最多 4 条并发会话，每条独立的 `type_id`、缓冲与统计。
- **信用流控（背压）**：每次推进最多从源端取 `credit` 块；CANP 发送槽满（`XH_STATUS_FULL`）立即停手，数据留在源端自身缓冲里，下一轮再取——对端或总线跟不上时不会持续从源端抽数据，`paused_count` 记录被压住的次数。
- **任意源 / 汇**：XH_UART 端口或用户回调（`src_fn` / `dst_fn`），可自由组合。
- **会话线程**：`thread.name` 非空时由 `XH_CANS_v1_StartThreads()` 创建独立线程，1 ms 周期推进，与业务线程隔离；也可不留线程、由应用线程统一泵。
- **定长记录保边界**：RECORD_FIXED 模式下每包恰一条记录，SPI 事务等边界敏感数据可安全跨板。
- 嵌入式约定：无虚函数、无异常、无 RTTI、无动态分配。

## 依赖与集成

| 依赖 | 用途 |
| --- | --- |
| X-HiBer-OS | 状态码、线程抽象 |
| X-HiBer-CAN | 总线信道（经 CANP 间接使用） |
| X-HiBer-CANP | 包层：分片 / 重传 / 乱序重组 / 能力协商 / 发送方标签 |
| X-HiBer-UART | `src_port` / `dst_port` 端口读写（纯回调路径可不链接使用其句柄） |

```cmake
add_subdirectory(submodules/X-HiBer-OS)
add_subdirectory(submodules/X-HiBer-CAN)
add_subdirectory(submodules/X-HiBer-CANP)
add_subdirectory(submodules/X-HiBer-UART)
add_subdirectory(submodules/X-HiBer-CANStream)
target_link_libraries(app PRIVATE xhiber_canstream)   # 目标别名 XH::canstream
```

CMake 缓存变量：

| 变量 | 取值 | 默认 | 说明 |
| --- | --- | --- | --- |
| `XH_CANS_LIB_TYPE` | `STATIC` / `OBJECT` | `STATIC` | 库目标类型 |
| `XH_CANS_USE_CCM` | BOOL | `OFF` | X-HiBer-CCM 加速缓冲开关 |

其他：`cmake_minimum_required` 3.20，C 23 / C++ 17，关闭位置无关代码；头文件目录 `include/` 随目标 PUBLIC 传播。

## 快速上手

C++（权威接口，`XH::CANS::v1` 为 inline namespace，可直接写 `XH::CANS::`）：

```cpp
#include "xh_canp.hpp"
#include "xh_cans.hpp"

static XH::CANS::Session g_uart6;

void App_Init(void *uart6_handle)
{
  /* 1) 先完成 X-HiBer-CANP 的 Init（信道注册），详见其 README */
  XH_CANP_Config canp = {};
  canp.bus_index = 0u;
  canp.device_id = 0x301u;        /* 对板填 0x302，两端 ID 互换 */
  canp.peer_device_id = 0x302u;
  canp.channel_id = -1;
  XH::CANP::Core::Init(&canp);

  /* 2) 流会话：本板 UART6 ↔ 对板 UART6 */
  XH::CANS::Core::Init();

  XH_CANS_Config cfg = {};
  cfg.name = "uart6";
  cfg.src_port = uart6_handle;    /* XH_UART 端口句柄；或 cfg.src_fn = MySource */
  cfg.dst_port = uart6_handle;    /* 或 cfg.dst_fn = MySink */
  cfg.bus_index = 0u;
  cfg.type_id = 5u;               /* 本会话专属的 CANP 类型号 */
  cfg.chunk = 32u;                /* 每包载荷字节数，两端必须一致 */
  cfg.credit = 4u;                /* 每次推进最多取的块数 */
  cfg.record = XH_CANS_RECORD_STREAM;
  XH::CANS::Session::Open(&cfg, &g_uart6);
}

/* RTOS 启动后调用一次：为配置了 thread.name 的会话创建线程 */
void App_Start(void)
{
  (void)XH::CANS::Core::Start();
  (void)XH_CANS_v1_StartThreads();
}
```

C 兼容层（`xh_cans.h`，与 C++ 一一对应）：

```c
#include "xh_cans.h"

static void *g_uart6;

void App_Init(void *uart6_port)
{
  (void)XH_CANS_v1_Init();

  XH_CANS_Config cfg = {
      .name = "uart6",
      .src_port = uart6_port,
      .dst_port = uart6_port,
      .bus_index = 0u,
      .type_id = 5u,
      .chunk = 32u,
      .credit = 4u,
      .use_ccm = true,
      .thread = {.name = "cans", .stack_size = 2048u,
                 .priority = XH_OS_PRIO_ABOVE_NORMAL},
  };
  (void)XH_CANS_v1_Open(&cfg, &g_uart6);
}
```

## 配置参考

### XH_CANS_Config（`XH::CANS::Session::Open` / `XH_CANS_v1_Open`）

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| `name` | `const char *` | 会话名（默认 `"stream"`）；用作 CANP 类型注册的命名，便于调试 |
| `src_port` | `void *` | 源端 XH_UART 端口句柄；与 `src_fn` 二选一（两者都为空时 `Open` 返回 `XH_STATUS_ARG_ERR`） |
| `src_fn` / `src_ctx` | `XH_CANS_SourceFn` / `void *` | 内部数据源回调，返回填充的字节数；0 表示暂无数据 |
| `dst_port` | `void *` | 目标端 XH_UART 端口句柄；与 `dst_fn` 二选一 |
| `dst_fn` / `dst_ctx` | `XH_CANS_SinkFn` / `void *` | 数据汇回调，接收解帧后的字节 |
| `bus_index` | `uint8_t` | 使用的 CAN 总线 |
| `type_id` | `uint8_t` | 本会话使用的 CANP 类型号；每条会话唯一，且不得与其他 CANP 业务冲突；两端一致 |
| `chunk` | `uint16_t` | 每块（每 CANP 包）载荷字节数；0 = 默认 6，> 128 截断为 128。**两端必须一致**：接收侧按本端 `chunk` 从 CANP 取包 |
| `credit` | `uint8_t` | 流控窗口：每次 Poll / 会话线程周期最多从源端取的块数；0 = 默认 8 |
| `use_ccm` | `bool` | 会话缓冲放入 CCM |
| `thread` | `XH_OS_ThreadCfg` | 可选会话线程；`name` 为 nullptr 表示不创建，改由应用线程泵 `Poll()` |
| `record` | `XH_CANS_Record` | 成帧模式：`XH_CANS_RECORD_STREAM`（默认）或 `XH_CANS_RECORD_FIXED` |
| `record_len` | `uint16_t` | 定长记录长度（字节）。FIXED 模式必须非 0 且 ≤ `chunk`（一条记录必须装得进一个包），否则 `Open` 返回 `XH_STATUS_ARG_ERR`；源端不足一条时先攒在会话缓冲里 |

### XH_CANS_Stats（`XH::CANS::Session::Stats` / `XH_CANS_v1_GetStats`）

| 字段 | 说明 |
| --- | --- |
| `bytes_in` / `bytes_out` | 从源端取入 / 写到目标端的字节数 |
| `frames_sent` / `frames_received` | 发出 / 收到的块数（按 CANP 包计） |
| `paused_count` | 背压停取次数：CANP 发送槽满，数据留在源端缓冲 |
| `dropped` | 目标端写不下而丢弃的字节数（`dst_port` 写入不足部分计入；未配置任何汇时全部计入） |

## 行为与约束

**前置条件**

- `Open` 之前必须已完成 `XH::CANP::Core::Init`：会话在 `Open` 时自动向 CANP 注册类型（`max_size = chunk + 8`、`rx_slots = 2`、`with_crc = false`），因此 `chunk` 改动不需要手工同步 CANP 类型配置。
- `Open` 之前必须先 `XH::CANS::Core::Init()`（未初始化时返回 `XH_STATUS_INIT_ERR`）。
- 源与汇必须各指定端口或回调之一。

**会话**

- 上限 4 条并发会话，超出 `Open` 返回 `XH_STATUS_NO_MEM`。
- `Close` 停用会话句柄：**不回收**已创建的会话线程（线程空转），也**不归还**会话槽——累计 `Open` 次数上限 4。需要反复开关的场景应保持会话常开、靠源端有无数据控制流量。
- 每次推进先「收」（把对端重组完成的所有包写到目标端），再「发」（最多 `credit` 块）。

**推进（泵）**

- 配置了 `thread.name` 的会话由 `XH_CANS_v1_StartThreads()` 建线程，**1 ms 周期**自动推进——会话的往返延迟主要由这个周期决定。
- 未配置线程的会话由应用线程周期调用 `XH::CANS::Core::Poll()`；`Poll` 按会话注册顺序推进所有会话。

**流控与背压**

- `credit` 限制单次推进的取数节奏；CANP 发送槽（2 个）满时立即停止取数，源端数据不被抽走，下轮再试，同时 `paused_count` 计数。
- 源端是 UART 端口时，未被取走的数据停留在 UART 驱动接收缓冲里——因此源端缓冲必须与 `credit`、总线带宽匹配，否则上游会丢数据。

**成帧与两端一致性**

- 每块 = 一个 CANP 包，对端按包收整后写目标端；STREAM 模式包边界不携带语义，FIXED 模式每包恰一条记录。
- 两端 `chunk`（以及 RECORD_FIXED 的 `record_len` 发送端取值）必须一致：接收侧按本端 `chunk` 截断接收缓冲，`chunk` 不一致会静默截包。

**多会话与多发送方**

- 每条会话在 CANP 层是一个独立类型：`type_id` 不得与其他会话 / 业务类型重复（CANP 最多 4 个类型）。
- CANP 层的 `sender_tag` / `peer_tag` / `secondary_device_id` / `tag_peer_id` 配置对流会话同样生效；多节点向同一接收端开流时遵循 X-HiBer-CANP 的多发送方规则（禁止共用标识符并发发送、副发送方打到独立接收 ID），详见其 README「多发送方模型」。

**线程栈**

- 会话线程 `stack_size` 为 0 时默认 512 字节；接入 UART 端口后调用链较深（收包 → `PushSink` → UART `Write` → HAL），建议显式给 ≥ 2 KB。

## API 一览

- **C ABI（`xh_cans.h`，8 个函数）**：`XH_CANS_v1_Init`、`XH_CANS_v1_Start`、`XH_CANS_v1_Open`、`XH_CANS_v1_Close`、`XH_CANS_v1_Poll`、`XH_CANS_v1_StartThreads`、`XH_CANS_v1_GetStats`、`XH_CANS_v1_Version`。
- **C++（`xh_cans.hpp`，权威接口）**：`XH::CANS::Core`（`Init` / `Start` / `Poll` / `Version`）、`XH::CANS::Session`（`Open` / `Close` / `Stats` / `Handle` / `operator bool`）。

## 文档

| 文档 | 内容 |
| --- | --- |
| [docs/quickstart.md](docs/quickstart.md) | 引入、初始化时序、串口延伸示例、定长记录示例、无 RTOS 用法、常见问题 |

## 性能与资源开销

链接期占用取自真实固件 Release 映像的逐库统计（`-Os`）：FLASH 926 B / SRAM 1065 B。

## 版本

- 库版本：`0.1.0`（`XH_CANS_v1_Version()`）。
- 数据面即 X-HiBer-CANP 的线上协议版本 3；本库不引入额外线上协议状态。
- API 版本：`v1`（C 层 `XH_CANS_v1_*`，C++ 层 `XH::CANS::v1`；将来加 v2 时切换 inline namespace 即可更换默认版本）。

## 许可

本项目采用 **OH IT'S HiBer'S SHIT 私有许可证（OIHS）版本 1.1**。OIHS 是私有、源码可用的许可证，不是开源许可证，不向公众授予使用许可。

除 OIHS 1.1 明确允许的情形外，任何使用均须取得单独的书面 OIHS-UAL；商业使用须取得明确允许商业使用的 UAL。官方发布的二进制发行文件可无需 UAL 用于非商业用途。贡献受 OIHS-CLA 管辖（参见 https://github.com/HiBer2007/OIHS）。

- 英文正式文本：[LICENSE](LICENSE)
- 中文译本：[LICENSE.CN](LICENSE.CN)

SPDX-License-Identifier: LicenseRef-OIHS-1.1

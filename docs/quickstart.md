# 快速开始

面向把 X-HiBer-CANStream 集成进自己固件工程的工程师。完整行为与配置逐字段说明见 [README](../README.md)。

## 1. 引入

```bash
git submodule add https://github.com/HiBer2007/X-HiBer-CANStream.git submodules/X-HiBer-CANStream
```

```cmake
add_subdirectory(submodules/X-HiBer-OS)
add_subdirectory(submodules/X-HiBer-CAN)
add_subdirectory(submodules/X-HiBer-CANP)
add_subdirectory(submodules/X-HiBer-UART)
add_subdirectory(submodules/X-HiBer-CANStream)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE xhiber_canstream)   # 别名 XH::canstream
```

CMake 缓存变量：`XH_CANS_LIB_TYPE`（`STATIC` / `OBJECT`，默认 `STATIC`）、`XH_CANS_USE_CCM`（BOOL，默认 `OFF`）。

## 2. 初始化时序

所有 X-HiBer 库遵守同一规则：

1. **Init**：在 `main()` 里、外设初始化之后、RTOS 启动之前完成，只做绑定与注册，不调用任何 RTOS API。
2. **Start / 建线程**：在 RTOS 启动阶段调用。

对本库的调用顺序：

```
XH_OS_v1_Init
  → X-HiBer-CAN 总线初始化（按其文档）
  → XH::CANP::Core::Init(&canp_cfg)        # 信道注册
  → XH::CANS::Core::Init()
  → XH::CANS::Session::Open(&cfg, &s)      # 每条会话一次；内部自动注册 CANP 类型
  → （RTOS 启动）
  → XH::CANS::Core::Start()
  → XH_CANS_v1_StartThreads()              # 仅 thread.name 非空的会话会建线程
```

规则：

- `Open` 依赖 CANP 已 `Init`（会话要向 CANP 注册类型），顺序不能颠倒。
- 未配置 `thread.name` 的会话不建线程，由应用线程周期调用 `XH::CANS::Core::Poll()` 推进。
- 无 RTOS 时不调用 `Start` / `StartThreads`，主循环周期调 `Poll()`。

## 3. 最小示例：串口跨板延伸（C++，`XH::CANS::v1`）

两块板各跑一份下面的代码，`device_id` 互换（0x301 / 0x302），本板 UART6 的数据出现在对板 UART6，反之亦然：

```cpp
#include "xh_canp.hpp"
#include "xh_cans.hpp"

static XH::UART::Port g_uart6;      /* 按 X-HiBer-UART 文档注册端口 */
static XH::CANS::Session g_bridge;

void App_Init(void)
{
  /* 1) CANP：两端 ID 互换 */
  XH_CANP_Config canp = {};
  canp.bus_index = 0u;
  canp.device_id = 0x301u;         /* 对板填 0x302 */
  canp.peer_device_id = 0x302u;     /* 对板填 0x301 */
  canp.channel_id = -1;
  XH::CANP::Core::Init(&canp);

  /* 2) CANP 泵线程（本库不代替应用驱动 CANP 的 Poll） */
  /*    CanpTask 里周期调用 XH::CANP::Core::Poll()，见 X-HiBer-CANP 快速开始 */

  /* 3) 流会话 */
  XH::CANS::Core::Init();

  XH_CANS_Config cfg = {};
  cfg.name = "uart6";
  cfg.src_port = g_uart6.Handle();   /* 从本板 UART6 读 */
  cfg.dst_port = g_uart6.Handle();   /* 对板来的数据写回本板 UART6 */
  cfg.bus_index = 0u;
  cfg.type_id = 5u;                  /* 两端一致；不与其他 CANP 业务冲突 */
  cfg.chunk = 32u;                   /* 每包载荷字节，两端必须一致 */
  cfg.credit = 8u;                   /* 每周期最多推进 8 块 */
  cfg.record = XH_CANS_RECORD_STREAM;
  cfg.thread = {};                   /* name = nullptr：不建会话线程 */
  (void)XH::CANS::Session::Open(&cfg, &g_bridge);
}

/* 应用线程统一泵（未配置会话线程时） */
void AppTask(void)
{
  for (;;) {
    XH::CANS::Core::Poll();
    XH_OS_v1_Delay(1u);
  }
}
```

配置了会话线程的写法（`RTOS 启动后`调用一次）：

```cpp
cfg.thread.name = "cans";
cfg.thread.stack_size = 2048u;               /* 0 = 默认 512，接 UART 时建议 ≥ 2 KB */
cfg.thread.priority = XH_OS_PRIO_ABOVE_NORMAL;

void App_Start(void)
{
  (void)XH::CANS::Core::Start();
  (void)XH_CANS_v1_StartThreads();           /* 1 ms 周期自动推进该会话 */
}
```

## 4. C 接口示例（`xh_cans.h`）

```c
#include "xh_cans.h"

static void *g_uart6 = nullptr;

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
      .credit = 8u,
      .use_ccm = true,
      .thread = {.name = "cans", .stack_size = 2048u,
                 .priority = XH_OS_PRIO_ABOVE_NORMAL},
  };
  (void)XH_CANS_v1_Open(&cfg, &g_uart6);
}

void App_StartThreads(void) { (void)XH_CANS_v1_StartThreads(); }

void App_Check(void)
{
  XH_CANS_Stats st;
  (void)XH_CANS_v1_GetStats(g_uart6, &st);
  /* st.paused_count 持续增长 → 总线或对端跟不上，见第 7 节 */
}
```

## 5. 定长记录模式（RECORD_FIXED）

SPI 事务等**必须保边界**的数据：一次 CS 拉高即一次事务结束，对端必须整条消费。此时用定长记录模式，每包恰好一条记录；不满一条的数据攒在会话缓冲里直到凑满：

```cpp
#include "xh_cans.hpp"

static XH::CANS::Session g_spi;

/* 源回调：从本板 SPI 从机缓冲弹出事务数据，一次最多 cap 字节 */
static uint32_t SpiSource(void *ctx, uint8_t *buf, uint32_t cap)
{
  (void)ctx;
  return SpiSlavePop(buf, cap);     /* 返回实际弹出的字节数，0 = 暂无 */
}

/* 汇回调：对端每条记录到达时被调用，len 恒等于 record_len */
static void SpiSink(void *ctx, const uint8_t *data, uint32_t len)
{
  (void)ctx;
  SpiHostPush(data, len);           /* 作为一条完整事务交给 SPI 主机 */
}

void App_Init(void)
{
  XH::CANS::Core::Init();

  XH_CANS_Config cfg = {};
  cfg.name = "spi1";
  cfg.src_fn = SpiSource;           /* 回调路径：不需要 XH_UART 端口 */
  cfg.dst_fn = SpiSink;
  cfg.bus_index = 0u;
  cfg.type_id = 6u;
  cfg.chunk = 64u;                  /* 每包载荷 64 字节 */
  cfg.credit = 4u;
  cfg.record = XH_CANS_RECORD_FIXED;
  cfg.record_len = 64u;             /* 一条事务 64 字节；须为 1..chunk */
  (void)XH::CANS::Session::Open(&cfg, &g_spi);
}
```

规则：

- `record_len` 必须为 1..`chunk`（一条记录装得进一个 CANP 包），否则 `Open` 返回 `XH_STATUS_ARG_ERR`。
- 对端 `chunk` 与本端一致；RECORD_FIXED 下对端每个到达包就是一条完整记录，边界由 CANP 包边界保证。
- 源端不足一条时数据不会发出——这是保边界的代价，延迟敏感的定长流应保证源端供给连续。

## 6. 无 RTOS 用法

```c
XH_OS_Config os_cfg = {.tick_fn = HAL_GetTick};
(void)XH_OS_v1_Init(&os_cfg);

/* X-HiBer-CAN / CANP Init（见 X-HiBer-CANP 快速开始），然后： */
(void)XH_CANS_v1_Init();
(void)XH_CANS_v1_Open(&cfg, &g_uart6);
/* 不调用 XH_CANS_v1_Start() / XH_CANS_v1_StartThreads() */

for (;;) {
  XH::CANS_v1_Poll();              /* 按会话注册顺序推进所有会话 */
  XH::CANP_v1_Poll();              /* CANP 的泵也要在同一循环里驱动 */
}
```

## 7. 常见问题

| 现象 | 原因 | 处理 |
| --- | --- | --- |
| 对端无输出 | 源 / 汇未配置（`Open` 会以 `XH_STATUS_ARG_ERR` 拒绝）、两端 `type_id` 不一致、或 CANP 未 `Init` | 核对 `src_port`/`src_fn`、`dst_port`/`dst_fn`、两端 `type_id`；确认 `Open` 前已完成 `XH::CANP::Core::Init` |
| 数据被截断 | 两端 `chunk` 不一致：接收侧按本端 `chunk` 截断 | 两端配同一 `chunk` |
| `Open` 返回 `XH_STATUS_NO_MEM` | 会话槽已用满（上限 4；`Close` 不归还槽位） | 复用常开会话，避免反复 Open/Close |
| `paused_count` 持续增长 | CANP 发送槽满：总线带宽不足或对端消费慢 | 降低源端速率、减小 `credit` 平滑突发，或提高总线占用预算；数据留在源端缓冲，不会丢在本层 |
| 上游 UART 丢数据 | 源端缓冲被压满（背压传导到 UART 驱动） | 增大 UART 接收缓冲；`credit` 与总线带宽要匹配源端平均速率 |
| FIXED 模式数据迟迟不发 | 源端不足一条 `record_len`，会话在攒包（设计行为） | 保证源端供给；若记录其实是变长的，改用 STREAM 并由上层协议解帧 |
| 延迟偏高 | 会话线程 1 ms 周期 + `credit` 限流 | 属固有节奏；提高 `credit` 可加大单周期吞吐 |
| 线程 HardFault（`pc` 非法） | 会话线程栈不足：调用链较深（收包 → UART Write → HAL） | 显式给 `stack_size ≥ 2 KB`（默认仅 512 字节） |

## 相关文档

| 文档 | 内容 |
| --- | --- |
| [README](../README.md) | 两种成帧模式、配置逐字段参考、行为与约束 |
| X-HiBer-CANP README | 帧格式、多发送方模型、REQ 补发与版本协商 |

/**
 * @file    xh_cans.h
 * @brief   X-HiBer-CANStream 的 C ABI 接口。
 *
 * 把"源端字节流"（UART/USB CDC/内部产生）经 CAN 透传到对端设备：
 *   源 → 分帧 → CANP → 对端 → 直接写入目标端口。
 * 提供 credit 流控，防止 CAN 带宽或对端缓冲被打爆。
 *
 * 依赖 X-HiBer-CANP、X-HiBer-UART。
 */
#ifndef XH_CANS_C_H
#define XH_CANS_C_H

#include "xh_def.h"
#include "xh_os.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 内部数据源回调：返回填充的字节数。 */
typedef uint32_t (*XH_CANS_SourceFn)(void *ctx, uint8_t *buf, uint32_t cap);

/** @brief 目标端回调：接收解帧后的字节。 */
typedef void (*XH_CANS_SinkFn)(void *ctx, const uint8_t *data, uint32_t len);

/**
 * @brief 成帧模式。
 *
 * STREAM  ：字节流，源端有多少发多少（UART 场景）。
 * RECORD  ：定长记录，**每包恰好一条记录**。SPI 事务必须保持边界
 *           （CS 拉高即一次事务结束），不能用字节流模式。
 */
typedef enum XH_CANS_Record : int32_t {
  XH_CANS_RECORD_STREAM = 0, /**< 字节流（默认） */
  XH_CANS_RECORD_FIXED = 1   /**< 定长记录，每包一条 */
} XH_CANS_Record;

/** @brief 一个流会话（双向各一条）。 */
typedef struct XH_CANS_Config {
  const char *name;         /**< 会话名，如 "uart6" */

  void *src_port;           /**< XH_UART 端口；与 src_fn 二选一 */
  XH_CANS_SourceFn src_fn;  /**< 内部数据源 */
  void *src_ctx;

  void *dst_port;           /**< XH_UART 端口；与 dst_fn 二选一 */
  XH_CANS_SinkFn dst_fn;    /**< 内部数据汇 */
  void *dst_ctx;

  uint8_t bus_index;        /**< 使用的 CAN 总线 */
  uint8_t type_id;          /**< CANP 类型号 */
  uint16_t chunk;           /**< 每帧载荷字节数（默认 6） */
  uint8_t credit;           /**< 流控窗口（返回默认 8） */
  bool use_ccm;             /**< 会话缓冲放入 CCM */
  XH_OS_ThreadCfg thread;   /**< 可选会话线程；name 为 nullptr 表示不创建 */

  /**
   * @brief 成帧模式；SPI 等事务型数据源必须用 XH_CANS_RECORD_FIXED。
   */
  XH_CANS_Record record;
  /**
   * @brief 记录长度（字节，1..chunk）。
   *        定长模式下每包恰好携带这么多字节；源端不足一条时会先攒着。
   */
  uint16_t record_len;

} XH_CANS_Config;

typedef struct XH_CANS_Stats {
  uint32_t bytes_in;
  uint32_t bytes_out;
  uint32_t frames_sent;
  uint32_t frames_received;
  uint32_t paused_count;
  uint32_t dropped;
} XH_CANS_Stats;

XH_Status XH_CANS_v1_Init(void);
XH_Status XH_CANS_v1_Start(void);

/** @brief 打开一个会话。 */
XH_Status XH_CANS_v1_Open(const XH_CANS_Config *cfg, void **out);

/** @brief 关闭会话。 */
XH_Status XH_CANS_v1_Close(void *session);

/** @brief 无 RTOS 时的泵（按会话顺序推进）。 */
void XH_CANS_v1_Poll(void);

/** @brief 为配置了 thread.name 的会话创建线程（在 RTOS 启动后调用一次）。 */
XH_Status XH_CANS_v1_StartThreads(void);

XH_Status XH_CANS_v1_GetStats(void *session, XH_CANS_Stats *out);

const char *XH_CANS_v1_Version(void);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* XH_CANS_C_H */
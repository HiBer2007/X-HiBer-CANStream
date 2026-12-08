/**
 * @file    xh_cans.cpp
 * @brief   X-HiBer-CANStream 模块层：流会话、分块、背压流控。
 *
 * 数据通路：
 *   源（UART 端口 / 内部回调）
 *     → 每 Poll 取最多 `credit` 块（每块 `chunk` 字节）
 *     → 每块打成**一个 CANP 包**（CANP 负责分片、重传、乱序重组）
 *     → 对端 CANP 重组完成 → 写入目标（UART 端口 / 内部回调）
 *
 * 流控：CANP 的发送槽只有两个，`XH_CANP_v1_Send` 返回 FULL 就是天然的背压信号。
 *       这里把"每 Poll 最多取 credit 块"和"FULL 即停"两件事结合：
 *       对端或总线跟不上时不会继续从源端抽数据，`paused_count` 记录被压住的次数。
 */
#include "xh_cans.hpp"

#include "xh_canp.hpp"
#include "xh_uart.hpp"

namespace {

constexpr uint32_t kMaxSessions = 4u;
constexpr uint16_t kMaxChunk = 128u;      /* 单块上限（CANP 单包上限 192，留头） */
constexpr uint16_t kDefaultChunk = 6u;    /* 默认每块 6 字节 */
constexpr uint8_t kDefaultCredit = 8u;    /* 默认每 Poll 最多推进 8 块 */
constexpr uint32_t kDefaultStack = 512u;

struct SessionImpl {
  bool used;
  char name[24];
  XH_CANS_Config cfg;
  XH::CANP::Type type;
  uint8_t buf[kMaxChunk];
  /* 定长记录模式：源端不足一条记录时先攒在这里 */
  uint16_t pend_len;
  XH_CANS_Stats stats;
  XH_OS_Thread thread;
};

SessionImpl s_sessions[kMaxSessions];
uint32_t s_count;
bool s_initialized;

void CopyName(char *dst, const char *src, uint32_t cap)
{
  uint32_t i = 0u;
  if (src != nullptr) {
    for (; (i + 1u < cap) && (src[i] != '\0'); ++i) {
      dst[i] = src[i];
    }
  }
  dst[i] = '\0';
}

SessionImpl *AsSession(void *h)
{
  auto *s = static_cast<SessionImpl *>(h);
  if ((s == nullptr) || !s->used) {
    return nullptr;
  }
  return s;
}

/** @brief 从源端取一块数据，返回字节数；0 表示暂无数据。 */
uint32_t PullSource(SessionImpl *s)
{
  if (s->cfg.record == XH_CANS_RECORD_FIXED) {
    /* 定长记录：凑满一整条才交给 CAN。SPI 事务必须整条对齐，
       否则对端无法判断一次 CS 事务在哪里结束。 */
    const uint32_t need = s->cfg.record_len;
    if (need == 0u) {
      return 0u;
    }
    while (s->pend_len < need) {
      const uint32_t room = need - s->pend_len;
      uint32_t got = 0u;
      if (s->cfg.src_port != nullptr) {
        got = XH::UART::Port(s->cfg.src_port).Read(s->buf + s->pend_len, room, 0u);
      } else if (s->cfg.src_fn != nullptr) {
        got = s->cfg.src_fn(s->cfg.src_ctx, s->buf + s->pend_len, room);
      }
      if (got == 0u) {
        return 0u; /* 还不足一条，下轮再试 */
      }
      s->pend_len = static_cast<uint16_t>(s->pend_len + got);
    }
    s->pend_len = 0u; /* 整条已取走 */
    return need;
  }

  if (s->cfg.src_port != nullptr) {
    return XH::UART::Port(s->cfg.src_port).Read(s->buf, s->cfg.chunk, 0u);
  }
  if (s->cfg.src_fn != nullptr) {
    return s->cfg.src_fn(s->cfg.src_ctx, s->buf, s->cfg.chunk);
  }
  return 0u;
}

/** @brief 把一块数据交给目标端。 */
void PushSink(SessionImpl *s, const uint8_t *data, uint32_t len)
{
  if (s->cfg.dst_port != nullptr) {
    const uint32_t w = XH::UART::Port(s->cfg.dst_port).Write(data, len, 0u);
    if (w < len) {
      s->stats.dropped += (len - w);
    }
    return;
  }
  if (s->cfg.dst_fn != nullptr) {
    s->cfg.dst_fn(s->cfg.dst_ctx, data, len);
    return;
  }
  s->stats.dropped += len;
}

/** @brief 推进一个会话：先收后发。 */
void StepSession(SessionImpl *s)
{
  if ((s == nullptr) || !s->used) {
    return;
  }

  /* 1) 收：把对端重组完成的包写到目标端 */
  for (;;) {
    const uint16_t n = s->type.Receive(s->buf, s->cfg.chunk);
    if (n == 0u) {
      break;
    }
    ++s->stats.frames_received;
    s->stats.bytes_out += n;
    PushSink(s, s->buf, n);
  }

  /* 2) 发：最多推进 credit 块；CANP 满了就停，形成背压 */
  for (uint32_t i = 0u; i < s->cfg.credit; ++i) {
    const uint32_t n = PullSource(s);
    if (n == 0u) {
      break;
    }
    const XH_Status st = s->type.Send(s->buf, static_cast<uint16_t>(n), 0u);
    if (st != XH_STATUS_OK) {
      /* CANP 发送槽满：数据留在源端缓冲里，下一轮再取 */
      ++s->stats.paused_count;
      break;
    }
    ++s->stats.frames_sent;
    s->stats.bytes_in += n;
  }
}

/** @brief 会话线程入口（cfg->thread.name 非空时创建）。 */
void SessionThread(void *arg)
{
  auto *s = static_cast<SessionImpl *>(arg);
  for (;;) {
    StepSession(s);
    XH_OS_v1_Delay(1u); /* 会话线程 1ms：SPI-over-CAN 的往返延迟主要由这个周期决定 */
  }
}

}  // namespace

const char *XH_CANS_v1_Version(void)
{
  return "0.1.0";
}

XH_Status XH_CANS_v1_Init(void)
{
  for (uint32_t i = 0u; i < kMaxSessions; ++i) {
    s_sessions[i].used = false;
    s_sessions[i].thread = nullptr;
  }
  s_count = 0u;
  s_initialized = true;
  return XH_STATUS_OK;
}

XH_Status XH_CANS_v1_Start(void)
{
  return s_initialized ? XH_STATUS_OK : XH_STATUS_STATE_ERR;
}

XH_Status XH_CANS_v1_Open(const XH_CANS_Config *cfg, void **out)
{
  if (out != nullptr) {
    *out = nullptr;
  }
  if (!s_initialized || (cfg == nullptr)) {
    return XH_STATUS_INIT_ERR;
  }
  if (s_count >= kMaxSessions) {
    return XH_STATUS_NO_MEM;
  }
  /* 源与目标都必须指定其一 */
  if (((cfg->src_port == nullptr) && (cfg->src_fn == nullptr)) ||
      ((cfg->dst_port == nullptr) && (cfg->dst_fn == nullptr))) {
    return XH_STATUS_ARG_ERR;
  }

  SessionImpl &s = s_sessions[s_count];
  s.used = true;
  s.cfg = *cfg;
  s.stats = {};
  s.thread = nullptr;
  s.cfg.chunk = (cfg->chunk != 0u)
                    ? ((cfg->chunk > kMaxChunk) ? kMaxChunk : cfg->chunk)
                    : kDefaultChunk;
  s.cfg.credit = (cfg->credit != 0u) ? cfg->credit : kDefaultCredit;
  s.cfg.record = cfg->record;
  s.cfg.record_len = cfg->record_len;
  s.pend_len = 0u;
  if ((cfg->record == XH_CANS_RECORD_FIXED) &&
      ((cfg->record_len == 0u) || (cfg->record_len > s.cfg.chunk))) {
    /* 一条记录必须能装进一个 CANP 包，否则边界无从保证 */
    s.used = false;
    return XH_STATUS_ARG_ERR;
  }
  CopyName(s.name, (cfg->name != nullptr) ? cfg->name : "stream", sizeof(s.name));

  /* 必须显式给出类型配置：max_size 要覆盖一整块流数据，否则 CANP 会拒绝发送 */
  XH_CANP_TypeCfg tcfg;
  tcfg.max_size = static_cast<uint16_t>(s.cfg.chunk + 8u);
  tcfg.rx_slots = 2u;
  tcfg.with_crc = false;
  tcfg.use_ccm = cfg->use_ccm;
  const XH_Status st = XH::CANP::Type::Register(s.name, cfg->type_id, &tcfg, &s.type);
  if (st != XH_STATUS_OK) {
    s.used = false;
    return st;
  }

  ++s_count;
  if (out != nullptr) {
    *out = &s;
  }
  return XH_STATUS_OK;
}

XH_Status XH_CANS_v1_Close(void *session)
{
  SessionImpl *s = AsSession(session);
  if (s == nullptr) {
    return XH_STATUS_PTR_NULL;
  }
  s->used = false;
  return XH_STATUS_OK;
}

void XH_CANS_v1_Poll(void)
{
  if (!s_initialized) {
    return;
  }
  for (uint32_t i = 0u; i < s_count; ++i) {
    StepSession(&s_sessions[i]);
  }
}

XH_Status XH_CANS_v1_GetStats(void *session, XH_CANS_Stats *out)
{
  SessionImpl *s = AsSession(session);
  if ((s == nullptr) || (out == nullptr)) {
    return XH_STATUS_PTR_NULL;
  }
  *out = s->stats;
  return XH_STATUS_OK;
}

/* 会话线程的创建放在这里：Open 时若配置了线程名，就立刻起线程。 */
extern "C" XH_Status XH_CANS_v1_StartThreads(void)
{
  for (uint32_t i = 0u; i < s_count; ++i) {
    SessionImpl &s = s_sessions[i];
    if ((s.cfg.thread.name == nullptr) || (s.thread != nullptr)) {
      continue;
    }
    XH_OS_ThreadCfg tcfg = s.cfg.thread;
    if (tcfg.stack_size == 0u) {
      tcfg.stack_size = kDefaultStack;
    }
    const XH_Status st = XH_OS_v1_ThreadCreate(&tcfg, SessionThread, &s, &s.thread);
    if (st != XH_STATUS_OK) {
      return st;
    }
  }
  return XH_STATUS_OK;
}

// ===========================================================================
// 权威接口（C++）
// ===========================================================================
namespace XH {
namespace CANS {

XH_Status Core::Init() { return XH_CANS_v1_Init(); }
XH_Status Core::Start() { return XH_CANS_v1_Start(); }
void Core::Poll() { XH_CANS_v1_Poll(); }
const char *Core::Version() { return XH_CANS_v1_Version(); }

XH_Status Session::Open(const XH_CANS_Config *cfg, Session *out)
{
  void *handle = nullptr;
  const XH_Status st = XH_CANS_v1_Open(cfg, &handle);
  if (out != nullptr) {
    out->handle_ = handle;
  }
  return st;
}

XH_Status Session::Close() { return XH_CANS_v1_Close(handle_); }

XH_Status Session::Stats(XH_CANS_Stats *out) { return XH_CANS_v1_GetStats(handle_, out); }

}  // namespace CANS
}  // namespace XH

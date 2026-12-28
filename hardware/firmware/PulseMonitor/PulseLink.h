#pragma once
#include <stdint.h>
#include <stddef.h>

namespace pulse {
// 仅在松开后重新计时，采集中按下不能延迟到停采后生效。
class ModeButton {
  bool held = false, consumed = false;
  uint64_t since = 0;
 public:
  bool update(bool down, bool allowed, uint64_t now) {
    if (!down) { held = consumed = false; return false; }
    if (!held) { since = now; held = true; consumed = !allowed; }
    if (consumed || now - since < 2000000) return false;
    consumed = true;
    return allowed;
  }
};

// 由传输适配器同步访问。只允许本次开放后第一个连接读写。
template<class Peer>
class Session {
  uint8_t bytes[512] = {};
  size_t head = 0, used = 0;
  Peer owner{};
  enum State { Closed, Waiting, Connected, Ending } state = Closed;
  uint64_t since = 0;
 public:
  void open(uint64_t now) {
    head = used = 0;
    since = now;
    state = Waiting;
  }
  void connect(const Peer &peer) {
    if (state != Waiting) return;
    owner = peer;
    state = Connected;
  }
  bool active() const { return state == Connected; }
  bool finished(uint64_t now) const {
    return state == Ending || (state == Waiting && now - since >= 120000000);
  }
  void close() { state = Closed; head = used = 0; }
  void disconnect(const Peer &peer) {
    if (active() && peer == owner) state = Ending;
  }
  bool target(Peer &peer) const {
    if (!active()) return false;
    peer = owner;
    return true;
  }
  void receive(const Peer &peer, const uint8_t *data, size_t count) {
    if (!active() || !(peer == owner)) return;
    // 缓冲溢出时中止整个会话，防止被截断的控制指令误执行。
    if (count > sizeof(bytes) - used) { state = Ending; return; }
    for (size_t i = 0; i < count; ++i)
      bytes[(head + used++) % sizeof(bytes)] = data[i];
  }
  int read() {
    if (!active() || !used) return -1;
    int value = bytes[head];
    head = (head + 1) % sizeof(bytes);
    --used;
    return value;
  }
};
}

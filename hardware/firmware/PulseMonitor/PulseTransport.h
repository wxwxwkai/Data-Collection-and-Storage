#pragma once
#include <Arduino.h>
#include <BluetoothSerial.h>
#include <mutex>
#include "PulseLink.h"
#include "PulseProtocol.h"

// 适配 Arduino-ESP32 4.0.0。蓝牙回调不操作采样器，也不在锁内调用蓝牙栈。
class PulseTransport {
  BluetoothSerial bt;
  std::mutex guard;
  pulse::Session<BTAddress> session;
  pulse::ModeButton button;
  bool wireless = false;
  static constexpr int modePin = 0;
  using Lock = std::lock_guard<std::mutex>;

  void discardUsb() {
    for (int i = 0; i < 256 && Serial.read() >= 0; ++i) {}
  }
 public:
  void begin() {
    Serial.begin(115200, SERIAL_8N1);
    pinMode(modePin, INPUT_PULLUP);
    bt.enableSSP();
    bt.onConnect([this](const BTAddress &peer) {
      Lock lock(guard);
      session.connect(peer);
    });
    bt.onDisconnect([this](const BTAddress &peer) {
      Lock lock(guard);
      session.disconnect(peer);
    });
    bt.onPeerData([this](const BTAddress &peer, const uint8_t *data, size_t count) {
      Lock lock(guard);
      session.receive(peer, data, count);
    });
  }

  template<class Monitor>
  bool poll(Monitor &monitor, const char *device, uint64_t now) {
    bool pressed = button.update(digitalRead(modePin) == LOW,
                                 wireless || monitor.idle(), now);
    if (!wireless) {
      if (!pressed || !pulse::validDevice(device)) return true;
      monitor.resetLink();
      {
        Lock lock(guard);
        session.open(now);
      }
      wireless = bool(bt.begin(String("Pulse-") + device));
      if (!wireless) {
        Lock lock(guard);
        session.close();
      }
      return !wireless;
    }
    discardUsb();
    {
      Lock lock(guard);
      if (!pressed && !session.finished(now)) return session.active();
      session.close();
    }
    monitor.resetLink();
    bt.end();
    wireless = false;
    discardUsb();
    return true;
  }

  int read() {
    if (!wireless) return Serial.read();
    Lock lock(guard);
    return session.read();
  }
  size_t send(const char *data, size_t count) {
    const uint8_t *bytes = reinterpret_cast<const uint8_t *>(data);
    if (!wireless) {
      int room = Serial.availableForWrite();
      if (room <= 0) return 0;
      return Serial.write(bytes, count > size_t(room) ? size_t(room) : count);
    }
    BTAddress peer;
    {
      Lock lock(guard);
      if (!session.target(peer)) return 0;
    }
    // 禁止广播；发送队列超时则结束本次会话，避免继续发送过期数据。
    size_t sent = bt.writeTo(peer, bytes, count);
    if (!sent) {
      Lock lock(guard);
      session.disconnect(peer);
    }
    return sent;
  }
};

#pragma once
#include "Arduino.h"
#include <functional>
using BTAddress = int;
struct BluetoothSerial {
  inline static std::function<void(int)> join, leave;
  inline static std::function<void(int,const uint8_t *,size_t)> receive;
  inline static bool fail = false, blocked = false, enabled = false;
  inline static int target = 0;
  inline static String output, name;
  void enableSSP() {}
  void onConnect(std::function<void(int)> f) { join = f; }
  void onDisconnect(std::function<void(int)> f) { leave = f; }
  void onPeerData(std::function<void(int,const uint8_t *,size_t)> f) { receive = f; }
  bool begin(const String &id) { name = id; return enabled = !fail; }
  void end() { enabled = false; }
  static void feed(int peer, const String &s) {
    receive(peer, reinterpret_cast<const uint8_t *>(s.data()), s.size());
  }
  size_t writeTo(int peer, const uint8_t *p, size_t n) {
    if (blocked) return 0;
    target = peer;
    output.append(reinterpret_cast<const char *>(p), n);
    return n;
  }
};

#pragma once
// 仅供电脑端传输层回归，不访问串口。
#include <stdint.h>
#include <string>
using String = std::string;
constexpr int LOW = 0, INPUT_PULLUP = 2, SERIAL_8N1 = 1;
inline int level = 1;
inline int digitalRead(int) { return level; }
inline void pinMode(int, int) {}
inline struct Usb {
  String input, output;
  void begin(int, int) {}
  int read() {
    if (input.empty()) return -1;
    int byte = input.front();
    input.erase(0, 1);
    return byte;
  }
  int availableForWrite() const { return 64; }
  size_t write(const uint8_t *p, size_t n) {
    output.append(reinterpret_cast<const char *>(p), n);
    return n;
  }
} Serial;

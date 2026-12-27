#pragma once
// 仅在电脑上运行。所有采样和时钟值均为合成输入。
#include <cassert>
#include <string>
#include "../firmware/PulseMonitor/PulseProtocol.h"

using std::string;

struct Sim {
  char device[9] = "PLS00001";
  uint64_t time = 0;
  int raw = 2048;
  size_t limit = 128;
  string output;
  uint64_t now() { return time; }
  int sample() { return raw; }
  size_t send(const char *p, size_t n) {
    if (n > limit) n = limit;
    output.append(p, n);
    return n;
  }
};

inline string frame(const string &body) {
  char tail[8];
  snprintf(tail, sizeof(tail), "*%04X\n", unsigned(pulse::crc(body.c_str())));
  return "@" + body + tail;
}

struct Rig {
  Sim io;
  pulse::Monitor<Sim> fw{io};
  Rig(bool identity = true, bool adc = true) { fw.begin(0x1234ABCD, identity, adc); }
  void feed(const string &wire) {
    for (char c : wire) {
      assert(fw.canReceive());
      fw.receive(c);
    }
  }
  string drain() {
    for (int i = 0; i < 1024; ++i) fw.flushOne();
    string result;
    result.swap(io.output);
    return result;
  }
  void expect(const string &body) {
    string actual = drain();
    string expected = body.empty() ? "" : frame(body);
    if (actual != expected) fprintf(stderr, "预期 %s，收到 %s\n", expected.c_str(), actual.c_str());
    assert(actual == expected);
  }
  void at(uint64_t t) { io.time = t; fw.tick(); }
  void request(const string &body, const string &reply) {
    feed(frame(body));
    expect(reply);
  }
};

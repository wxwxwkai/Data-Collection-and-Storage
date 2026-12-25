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

string frame(const string &body) {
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

int main() {
  assert(pulse::crc("123456789") == 0x29B1);
  assert(pulse::validDevice("PLS00001") && !pulse::validDevice("SIM00001"));
  Rig r;
  r.feed("noise@bad@C,1,1,HELLO*C470\n");
  r.expect("I,1,1,PLS00001,1234ABCD,1.1.0,100,0,0");
  r.feed("@C,1,2,RATE,50*B0DF\n@C,1,3,START*E052\n");
  assert(r.drain() == "@A,1,2,RATE,50,0,0*51B1\n@A,1,3,START,50,1,0*B0BB\n");
  r.at(19999);
  r.expect("");
  r.at(20000);
  r.expect("D,1,1234ABCD,0,20000,2048,0");
  r.at(30000);
  r.request("C,1,3,START","A,1,3,START,50,1,0");
  r.request("C,1,3,STOP","N,1,3,CONFLICT");
  r.request("C,1,4,START","A,1,4,START,50,1,1");
  r.io.raw = 0;
  r.at(40000);
  r.feed(frame("C,1,5,RATE,100"));
  r.io.raw = 4095;
  r.at(50000);
  r.io.limit = 3;
  assert(r.drain() == frame("D,1,1234ABCD,1,40000,0,1") +
         frame("A,1,5,RATE,100,1,2") + frame("D,1,1234ABCD,2,50000,4095,2"));
  r.request("C,1,6,RATE,99", "N,1,6,RANGE");
  r.io.raw = -1;
  r.at(60000);
  r.expect("S,1,1234ABCD,60000,100,1,4,1");
  r.io.raw = 99;
  r.at(90000);
  assert(r.drain() == frame("D,1,1234ABCD,6,90000,99,0") +
         frame("S,1,1234ABCD,90000,100,1,7,3"));
  r.request("C,1,7,STOP","A,1,7,STOP,100,0,7");
  r.at(1000000);
  r.expect("S,1,1234ABCD,1000000,100,0,7,3");
  r.at(1000001);
  r.expect("S,1,1234ABCD,1000001,100,0,7,0");
  r.at(2000000);
  r.expect("S,1,1234ABCD,2000000,100,0,7,0");
  r.request("C,1,8,START","A,1,8,START,100,1,7");

  Rig parser;
  parser.feed("@C,1,1,HELLO*0000\n@C,1,1,HELLO*C470\r\n@" + string(128,'X') + "\n");
  parser.feed("@C,1,1,");
  parser.at(500000);
  parser.feed("HELLO*C470\n");
  parser.expect("");
  assert(parser.fw.discarded == 4);
  parser.request("C,1,0,START","");
  parser.request("C,1,4294967296,START","");
  parser.request("C,2,1,START","N,1,1,VERSION");
  parser.request("C,1,2,OTHER","N,1,2,OP");
  parser.request("C,1,3,RATE,050","N,1,3,FORMAT");
  parser.request("C,1,4,RATE,50,","N,1,4,FORMAT");
  parser.request("C,1,5,RATE,","N,1,5,FORMAT");
  parser.request("C,1,4294967295,STOP","A,1,4294967295,STOP,100,0,0");
  Rig failure(false);
  failure.request("C,1,1,HELLO","N,1,1,DEVICE");
  Rig broken(true,false);
  broken.request("C,1,2,START","N,1,2,DEVICE");

  Rig pressure;
  pressure.request("C,1,1,START","A,1,1,START,100,1,0");
  pressure.io.limit = 0;
  for (int i = 1; i <= 20; ++i) {
    pressure.at(i * 10000);
    pressure.fw.flushOne();
  }
  pressure.feed(frame("C,1,2,STOP"));
  assert(!pressure.fw.canReceive());
  pressure.io.limit = 1;
  string stream = pressure.drain();
  assert(stream.find(frame("S,1,1234ABCD,70000,100,1,7,2")) != string::npos);
  assert(stream.find(frame("A,1,2,STOP,100,0,20")) != string::npos);
  pressure.at(210000);
  pressure.expect("");

  Rig busy;
  for (int i = 1; i <= 8; ++i)
    busy.feed(frame("C,1," + std::to_string(i) + ",START"));
  assert(busy.drain().find(frame("N,1,8,BUSY")) != string::npos);

  // 模拟两个完整的一分钟窗口，逐帧验证序号、原码、时间戳及心跳。
  Rig steady;
  steady.request("C,1,1,START", "A,1,1,START,100,1,0");
  unsigned seq = 0;
  uint64_t stamp = 0;
  for (unsigned hz : {100u, 50u}) {
    if (hz == 50) steady.request("C,1,2,RATE,50","A,1,2,RATE,50,1,6000");
    for (unsigned i = 0; i < 60 * hz; ++i) {
      stamp += 1000000 / hz;
      steady.at(stamp);
      string expected = frame("D,1,1234ABCD," + std::to_string(seq++) + "," +
                              std::to_string(stamp) + ",2048,0");
      if (stamp % 1000000 == 0)
        expected += frame("S,1,1234ABCD," + std::to_string(stamp) + "," +
                          std::to_string(hz) + ",1," + std::to_string(seq) + ",0");
      assert(steady.drain() == expected);
    }
  }
  // 绘图与正式采样共用定时器，绘图不消耗正式序号，也不混入状态帧。
  Rig plot;
  plot.io.limit = 1;
  plot.feed("@PLOT\n");
  for (int i = 1; i <= 105; ++i) {
    plot.at(i * 10000);
    assert(plot.drain() == "2048\n");
  }
  plot.feed("@NORMAL\n");
  plot.at(1050000);
  plot.expect("S,1,1234ABCD,1050000,100,0,0,0");
  plot.request("C,1,1,RATE,50","A,1,1,RATE,50,0,0");
  plot.feed("@PLOT\n");
  plot.at(1060000);
  plot.expect("");
  plot.at(1070000);
  assert(plot.drain() == "2048\n");
  plot.request("C,1,2,HELLO","I,1,2,PLS00001,1234ABCD,1.1.0,50,0,1070000");
  plot.request("C,1,3,START","A,1,3,START,50,1,0");
  plot.feed("@PLOT\n@NORMAL\n");
  plot.at(1090000);
  plot.expect("D,1,1234ABCD,0,1090000,2048,0");
  Rig wide;
  wide.at(4294960000ULL);
  wide.expect("S,1,1234ABCD,4294960000,100,0,0,0");
  wide.request("C,1,1,START","A,1,1,START,100,1,0");
  wide.at(4294970000ULL);
  wide.expect("D,1,1234ABCD,0,4294970000,2048,0");
  puts("SIMULATED / 协议、时序、故障与背压测试通过");
}

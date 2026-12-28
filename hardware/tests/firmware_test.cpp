#include "sim_rig.h"

int main() {
  assert(pulse::crc("123456789") == 0x29B1);
  assert(pulse::validDevice("PLS00001") && !pulse::validDevice("SIM00001"));
  Rig r;
  r.feed("noise@bad@C,1,1,HELLO*C470\n");
  r.expect("I,1,1,PLS00001,1234ABCD,1.2.0,100,0,0");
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

  // 两档分别模拟半小时，逐帧验证序号、原码、时间戳及心跳。
  constexpr unsigned seconds = 1800;
  Rig steady;
  steady.request("C,1,1,START", "A,1,1,START,100,1,0");
  unsigned seq = 0;
  uint64_t stamp = 0;
  for (unsigned hz : {100u, 50u}) {
    if (hz == 50) steady.request("C,1,2,RATE,50","A,1,2,RATE,50,1," + std::to_string(100 * seconds));
    for (unsigned i = 0; i < seconds * hz; ++i) {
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
  steady.request("C,1,3,STOP", "A,1,3,STOP,50,0," + std::to_string(150 * seconds));
  // 整个停发区间跨越序号上限，下一槽必须按无符号 32 位回绕。
  Rig wrap;
  wrap.request("C,1,1,START", "A,1,1,START,100,1,0");
  wrap.at(42949672960000ULL);
  assert(wrap.drain() == frame("D,1,1234ABCD,4294967295,42949672960000,2048,0") +
         frame("S,1,1234ABCD,42949672960000,100,1,0,2"));
  wrap.at(42949672970000ULL);
  assert(wrap.drain() == frame("D,1,1234ABCD,0,42949672970000,2048,0") +
         frame("S,1,1234ABCD,42949672970000,100,1,1,0"));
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
  plot.request("C,1,2,HELLO","I,1,2,PLS00001,1234ABCD,1.2.0,50,0,1070000");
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

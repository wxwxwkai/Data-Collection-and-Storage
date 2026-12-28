// 通过替身驱动正式传输层、协议解析器和调度器。
#include "sim_rig.h"
#include "../firmware/PulseMonitor/PulseTransport.h"
using BT = BluetoothSerial;
struct TestBoard : Sim {
  PulseTransport link;
  pulse::Monitor<TestBoard> monitor{*this};
  size_t send(const char *p, size_t n) { return link.send(p,n); }
  void step(uint64_t delta = 0) {
    time += delta;
    if (!link.poll(monitor, device, time)) return;
    monitor.tick();
    for (int i=0; i<32 && monitor.canReceive(); ++i) {
      int c=link.read();
      if (c<0) break;
      monitor.receive(char(c));
    }
    monitor.flushOne();
  }
  void press() {
    level = LOW;
    step();
    step(2000000);
    step();
    level = 1;
    step();
  }
};

int main() {
  TestBoard b;
  b.link.begin();
  b.monitor.begin(0x1234ABCD,true,true);
  const string start = frame("C,1,1,START");
  Serial.input = start;
  b.step();
  assert(Serial.output == frame("A,1,1,START,100,1,0"));
  b.press();
  assert(!BT::enabled);
  Serial.input = frame("C,1,2,STOP");
  for(int i=0;i<8;i++) b.step();
  assert(b.monitor.idle());
  Serial.output.clear();
  b.press();
  assert(BT::enabled && BT::name=="Pulse-PLS00001");
  BT::join(7);
  BT::join(8);
  BT::feed(8,start);
  BT::leave(8);
  Serial.input = start;
  b.step();
  assert(Serial.output.empty() && BT::output.empty());
  BT::feed(7,start.substr(0,6));
  b.step();
  BT::feed(7,start.substr(6));
  b.step();
  assert(BT::target==7 && BT::output==frame("A,1,1,START,100,1,200"));
  BT::output.clear();
  b.step(10000);
  assert(BT::output==frame("D,1,1234ABCD,200,4010000,2048,0"));
  BT::feed(7,"@C,1,2,");
  b.step();
  BT::leave(7);
  BT::join(9);
  b.step();
  assert(!BT::enabled && b.monitor.idle());
  Serial.input = frame("C,1,1,HELLO");
  b.step();
  assert(Serial.output==frame("I,1,1,PLS00001,1234ABCD,1.2.0,100,0,4010000"));
  b.press();
  b.step(120000000);
  assert(!BT::enabled);
  BT::fail=true;
  b.press();
  assert(!BT::enabled);
  BT::fail=false;
  b.press();
  BT::join(3);
  BT::feed(3,string(513,'x'));
  b.step();
  assert(!BT::enabled);
  b.press();
  BT::join(3);
  BT::blocked=true;
  BT::feed(3,start);
  b.step();
  b.step();
  assert(!BT::enabled && b.monitor.idle());
  b.press();
  BT::join(5);
  b.press();
  assert(!BT::enabled);
  puts("SIMULATED / USB 与蓝牙切换、隔离、断开和异常恢复通过");
}

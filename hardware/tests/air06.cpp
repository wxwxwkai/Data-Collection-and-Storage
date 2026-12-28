// 用正式固件状态机运行虚拟时钟，仅在导出时替换合成身份。
#include "sim_rig.h"

static void emit(char direction, const string &wire) {
  size_t start = 0;
  while (start < wire.size()) {
    size_t end = wire.find('\n', start);
    assert(end != string::npos && end - start < 128 && wire[start] == '@');
    string line = wire.substr(start, end - start);
    printf("%c%s\\n\n", direction, line.c_str());
    start = end + 1;
  }
}

int main(int argc, char **argv) {
  if (argc != 2 || (string(argv[1]) != "50" && string(argv[1]) != "100")) return 2;
  const string rate = argv[1];
  const unsigned hz = rate == "50" ? 50 : 100;
  const unsigned period = 1000000 / hz;
  Rig rig;
  puts("#SIMULATED replay=1 protocol=1.0-draft.2 firmware=0.0.0");
  auto command = [&](string request, string expected) {
    string wire = frame("C,1," + request);
    emit('>', wire);
    rig.feed(wire);
    string reply = rig.drain();
    assert(reply == frame(expected));
    if (expected[0] == 'I') {
      expected.replace(expected.find("PLS00001"), 8, "SIM00001");
      expected.replace(expected.find("1.1.0"), 5, "0.0.0");
      reply = frame(expected);
    }
    emit('<', reply);
  };
  command("1,HELLO", "I,1,1,PLS00001,1234ABCD,1.1.0,100,0,0");
  command("2,RATE," + rate, "A,1,2,RATE," + rate + ",0,0");
  command("3,START", "A,1,3,START," + rate + ",1,0");

  // 每段 20 秒。断开期间板端继续采样，主机无法收到这些帧。
  for (unsigned seq = 0; seq < 164 * hz; ++seq) {
    if (seq == 100 * hz) continue;
    if (seq == 140 * hz) puts("#DISCONNECT");
    if (seq == 144 * hz) {
      puts("#OPEN");
      command("4,HELLO", "I,1,4,PLS00001,1234ABCD,1.1.0," + rate + ",1,144000000");
    }
    unsigned second = seq / hz;
    // 每秒一个峰，作为恒值、削顶、缺口与重连前后的周期对照。
    int phase = (seq % hz) * 100 / hz;
    int raw = 1800 + (phase < 20 ? phase * 25 : (100 - phase) * 500 / 80);
    if (second >= 20 && second < 40) raw = 2048;
    if (second >= 40 && second < 60) raw = 0;
    if (second >= 60 && second < 80) raw = 4095;
    rig.io.raw = raw;
    unsigned stamp = (seq + 1) * period;
    rig.at(stamp);
    string actual = rig.drain();
    string data = frame("D,1,1234ABCD," + std::to_string(seq) + "," +
                        std::to_string(stamp) + "," + std::to_string(raw) + "," +
                        (raw == 0 ? "1" : raw == 4095 ? "2" : "0"));
    assert(actual.compare(0, data.size(), data) == 0);
    if (seq == 100 * hz + 1)
      assert(actual == data + frame("S,1,1234ABCD," + std::to_string(stamp) + "," +
                                    rate + ",1," + std::to_string(seq + 1) + ",2"));
    if (second < 140 || second >= 144) emit('<', actual);
  }
  command("5,STOP", "A,1,5,STOP," + rate + ",0," + std::to_string(164 * hz));
  return fflush(stdout) == 0 && !ferror(stdout) ? 0 : 1;
}

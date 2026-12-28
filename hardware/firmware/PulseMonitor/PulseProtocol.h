#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace pulse {

inline bool validDevice(const char *s) {
  return strlen(s) == 8 && !strncmp(s, "PLS", 3) &&
         strspn(s + 3, "0123456789") == 5;
}

inline uint16_t crc(const char *s) {
  uint16_t value = 0xFFFF;
  while (*s) {
    value ^= uint16_t(uint8_t(*s++)) << 8;
    for (int bit = 0; bit < 8; ++bit)
      value = (value & 0x8000) ? (value << 1) ^ 0x1021 : value << 1;
  }
  return value;
}

inline bool decimal(const char *s, uint32_t &value) {
  if (!*s || (s[0] == '0' && s[1])) return false;
  value = 0;
  while (*s) {
    unsigned digit = *s++ - '0';
    if (digit > 9 || value > (UINT32_MAX - digit) / 10) return false;
    value = value * 10 + digit;
  }
  return true;
}

template<class Hardware>
class Monitor {
  Hardware &io;
  static constexpr unsigned capacity = 8;
  struct Frame {
    char bytes[129];
    size_t size;
  } queue[capacity] = {};
  unsigned head = 0, used = 0;
  size_t offset = 0;
  char input[129] = {}, previous[129] = {}, response[96] = {};
  size_t length = 0;
  uint64_t lastByte = 0, due = 0, heartbeat = 0;
  uint32_t lastId = 0, seq = 0;
  unsigned hz = 100, boot = 0, fault = 0, announced = 0;
  bool running = false, identified = false, adcReady = false;

  bool plotting = false;

  bool enqueue(const char *body, bool numeric = false) {
    if (used == capacity) return false;
    Frame &frame = queue[(head + used) % capacity];
    int n = numeric ? snprintf(frame.bytes, sizeof(frame.bytes), "%s\n", body)
                    : snprintf(frame.bytes, sizeof(frame.bytes), "@%s*%04X\n",
                               body, unsigned(crc(body)));
    if (n <= 0 || n > 128) return false;
    frame.size = size_t(n);
    ++used;
    return true;
  }

  void reject(uint32_t id, const char *reason, bool remember = true) {
    char body[48];
    snprintf(body, sizeof(body), "N,1,%lu,%s", (unsigned long)id, reason);
    if (remember) strcpy(response, body);
    enqueue(body);
  }

  void command(char *body) {
    // 保留原文判断重试，手工分割以保留空参数。
    char copy[129];
    strcpy(copy, body);
    char *fields[6] = {copy};
    unsigned count = 1;
    for (char *p = copy; *p && count < 6; ++p) {
      if (*p == ',') {
        *p = 0;
        fields[count++] = p + 1;
      }
    }
    uint32_t id;
    if (count < 3 || strcmp(fields[0], "C") ||
        !decimal(fields[2], id) || !id) {
      ++discarded;
      return;
    }
    bool versionOk = !strcmp(fields[1], "1");
    if (id == lastId) {
      if (!strcmp(previous, body)) enqueue(response);
      else reject(id, versionOk ? "CONFLICT" : "VERSION", false);
      return;
    }
    lastId = id;
    strcpy(previous, body);
    if (!versionOk) return reject(id, "VERSION");
    if (count < 4 || !*fields[3]) return reject(id, "FORMAT");
    const char *op = fields[3];
    bool rate = !strcmp(op, "RATE"), start = !strcmp(op, "START");
    bool hello = !strcmp(op, "HELLO");
    if (!hello && !rate && !start && strcmp(op, "STOP")) return reject(id, "OP");
    uint32_t requested = hz;
    if (count != (rate ? 5u : 4u) || (rate && !decimal(fields[4], requested)))
      return reject(id, "FORMAT");
    if (requested != 50 && requested != 100) return reject(id, "RANGE");
    // 仅剩最后一个发送位置时优先允许停止，其他新命令明确拒绝。
    if (used == capacity - 1 && strcmp(op, "STOP")) return reject(id, "BUSY");
    if (!identified || (start && !adcReady)) return reject(id, "DEVICE");

    uint64_t now = io.now();
    if (hello) {
      snprintf(response, sizeof(response), "I,1,%lu,%s,%08X,1.2.0,%u,%u,%llu",
               (unsigned long)id, io.device, boot, hz, unsigned(running),
               (unsigned long long)now);
    } else {
      // 仅在真正启采或改变频率时重新定相。应答与数据共用先进先出队列。
      bool active = rate ? running : start;
      if (active && (!running || hz != requested)) due = now + 1000000 / requested;
      running = active;
      hz = requested;
      snprintf(response, sizeof(response), "A,1,%lu,%s,%u,%u,%lu",
               (unsigned long)id, op, hz, unsigned(running), (unsigned long)seq);
    }
    enqueue(response);
  }

 public:
  uint32_t discarded = 0;
  explicit Monitor(Hardware &hardware) : io(hardware) {}

  void begin(unsigned marker, bool identityOk, bool channelOk) {
    boot = marker;
    identified = identityOk;
    adcReady = channelOk;
    heartbeat = io.now() + 1000000;
  }

  bool canReceive() const { return used < capacity; }

  bool idle() const { return !running && !plotting && !used && !length; }

  // 换链路只清会话，不伪造重启，不复用旧链路的半帧、应答或控制请求。
  void resetLink() {
    running = plotting = false;
    head = used = offset = length = lastId = 0;
    fault = announced = 0;
    hz = 100;
    heartbeat = io.now() + 1000000;
  }

  void receive(char c) {
    uint64_t now = io.now();
    if (length && (c == '@' || now - lastByte >= 500000)) {
      length = 0;
      ++discarded;
    }
    if (!length && c != '@') return;
    lastByte = now;
    if ((c != '\n' && (c < 33 || c > 126)) || (length == 127 && c != '\n')) {
      ++discarded;
      length = 0;
      return;
    }
    if (c != '\n') {
      input[length++] = c;
      return;
    }
    input[length] = 0;
    length = 0;
    // 绘图器专用指令，正式采集期间不允许抢占。复位后默认回到协议模式。
    if (!strcmp(input, "@PLOT")) {
      if (!running && !plotting && identified && adcReady) {
        plotting = true;
        due = now + 1000000 / hz;
      }
      return;
    }
    if (!strcmp(input, "@NORMAL")) {
      if (plotting) {
        plotting = false;
        heartbeat = now;
      }
      return;
    }
    char *star = strchr(input + 1, '*');
    if (!star || strlen(star + 1) != 4) {
      ++discarded;
      return;
    }
    *star = 0;
    char check[5];
    snprintf(check, sizeof(check), "%04X", unsigned(crc(input + 1)));
    if (strcmp(check, star + 1)) {
      ++discarded;
      return;
    }
    // 上位机重新发送有效协议帧时自动恢复，避免绘图器关闭后无法握手。
    if (plotting && !strncmp(input + 1, "C,1,", 4)) {
      plotting = false;
      heartbeat = now + 1000000;
    }
    command(input + 1);
  }

  void tick() {
    uint64_t now = io.now();
    if (length && now - lastByte >= 500000) {
      ++discarded;
      length = 0;
    }
    char body[96];
    if (!adcReady) fault |= 1;
    if ((running || plotting) && now >= due) {
      const unsigned period = 1000000 / hz;
      // 跳过已经错过的时隙，绝不突发补发旧样本。
      uint64_t missed = (now - due) / period;
      if (missed) fault |= 2;
      due += (missed + 1) * period;
      uint32_t slot = seq + uint32_t(missed);
      if (!plotting) seq = slot + 1;
      uint64_t stamp = io.now();
      int raw = io.sample();
      if (raw < 0 || raw > 4095) fault |= 1;
      else if (used >= capacity - 2) fault |= 2;
      else if (plotting) {
        snprintf(body, sizeof(body), "%d", raw);
        enqueue(body, true);
      }
      else {
        unsigned flag = raw == 0 ? 1 : (raw == 4095 ? 2 : 0);
        snprintf(body, sizeof(body), "D,1,%08X,%lu,%llu,%d,%u", boot,
                 (unsigned long)slot, (unsigned long long)stamp, raw, flag);
        if (!enqueue(body)) fault |= 2;
      }
    }
    if (plotting) return;
    now = io.now();
    bool periodic = now >= heartbeat;
    if ((periodic || announced != fault) && used < capacity - 1) {
      snprintf(body, sizeof(body), "S,1,%08X,%llu,%u,%u,%lu,%u", boot,
               (unsigned long long)now, hz, unsigned(running), (unsigned long)seq, fault);
      if (enqueue(body)) {
        announced = fault;
        if (periodic) {
          heartbeat += ((now - heartbeat) / 1000000 + 1) * 1000000;
          fault = adcReady ? 0 : 1;
        }
      }
    }
  }

  void flushOne() {
    if (!used) return;
    Frame &frame = queue[head];
    offset += io.send(frame.bytes + offset, frame.size - offset);
    if (offset == frame.size) {
      head = (head + 1) % capacity;
      --used;
      offset = 0;
    }
  }
};
}  // 脉搏采集协议

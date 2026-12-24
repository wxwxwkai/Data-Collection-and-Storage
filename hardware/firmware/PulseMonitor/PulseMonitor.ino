// 经典 ESP32 开发板，接线见 hardware/docs/wiring.md。
#include <Arduino.h>
#include <Preferences.h>
#include <esp_adc/adc_oneshot.h>
#include <esp_random.h>
#include <esp_timer.h>
#include "PulseProtocol.h"

#if !defined(CONFIG_IDF_TARGET_ESP32)
#error "本工程只支持经典 ESP32，请选择 ESP32 Dev Module"
#endif

// 本组第一块板的预分配编号。新板首次烧录前必须改为独立编号。
constexpr char firstDevice[] = "PLS00001";
static_assert(sizeof(firstDevice) == 9, "编号长度应为八个字符");

class Board {
 public:
  adc_oneshot_unit_handle_t adc = nullptr;
  char device[9] = {};

  bool loadIdentity() {
    Preferences store;
    if (!store.begin("pulse", false)) return false;
    if (!store.isKey("dev") && pulse::validDevice(firstDevice)) {
      store.putString("dev", firstDevice);
    }
    const size_t size = store.getString("dev", device, sizeof(device));
    store.end();
    return size > 0 && pulse::validDevice(device);
  }

  bool setupAdc() {
    // GPIO34 固定对应 ADC1 通道 6，禁止与其他模拟读取接口争用。
    adc_oneshot_unit_init_cfg_t unit = {};
    unit.unit_id = ADC_UNIT_1;
    adc_oneshot_chan_cfg_t channel = {};
    channel.atten = ADC_ATTEN_DB_12;
    channel.bitwidth = ADC_BITWIDTH_12;
    return adc_oneshot_new_unit(&unit, &adc) == ESP_OK &&
           adc_oneshot_config_channel(adc, ADC_CHANNEL_6, &channel) == ESP_OK;
  }

  uint64_t now() { return esp_timer_get_time(); }
  int sample() {
    int raw;
    return adc_oneshot_read(adc, ADC_CHANNEL_6, &raw) == ESP_OK ? raw : -1;
  }
  size_t send(const char *data, size_t count) {
    // 唯一串口写入点，按当前可写容量分段发送。
    int room = Serial.availableForWrite();
    if (room <= 0) return 0;
    if (count > size_t(room)) count = size_t(room);
    return Serial.write(reinterpret_cast<const uint8_t *>(data), count);
  }
};

Board board;
pulse::Monitor<Board> monitor(board);

void setup() {
  Serial.begin(115200, SERIAL_8N1);
  bool identified = board.loadIdentity();
  bool ready = board.setupAdc();
  monitor.begin(esp_random(), identified, ready);
}

void loop() {
  monitor.tick();
  // 限制单轮接收量，避免连续输入饿死采样任务。
  for (int i = 0; i < 32 && monitor.canReceive(); ++i) {
    int c = Serial.read();
    if (c < 0) break;
    monitor.receive(char(c));
  }
  monitor.flushOne();
  delay(1);
}

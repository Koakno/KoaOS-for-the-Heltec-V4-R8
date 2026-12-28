// KoaOS link bridge for an ESP8266 (NodeMCU): passes link packets between USB serial and ESP-NOW. Use with koalink.py.
// Serial is 460800 baud, SLIP framed. A frame is one link packet, or {0, 'C', channel} to set the radio channel.
#include <ESP8266WiFi.h>
#include <espnow.h>

static uint8_t BCAST[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
static struct { uint8_t len; uint8_t d[250]; } ring[12];
static volatile uint8_t head = 0, tail = 0;
static uint8_t frame[260];
static int flen = 0;
static bool esc = false;

static void onRecv(uint8_t*, uint8_t* data, uint8_t len) {
  uint8_t next = (head + 1) % 12;
  if (next == tail || len > 250) return;           // full: the protocol resends
  ring[head].len = len; memcpy(ring[head].d, data, len);
  head = next;
}
static void setChannel(uint8_t ch) {
  esp_now_del_peer(BCAST);
  wifi_set_channel(ch);
  esp_now_add_peer(BCAST, ESP_NOW_ROLE_COMBO, ch, NULL, 0);
}
void setup() {
  Serial.setRxBufferSize(2048);
  Serial.begin(460800);
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  WiFi.setSleepMode(WIFI_NONE_SLEEP);
  esp_now_init();
  esp_now_set_self_role(ESP_NOW_ROLE_COMBO);
  esp_now_register_recv_cb(onRecv);
  setChannel(1);
}
void loop() {
  while (Serial.available()) {
    uint8_t c = Serial.read();
    if (c == 0xC0) {
      if (flen == 3 && frame[0] == 0 && frame[1] == 'C' && frame[2] >= 1 && frame[2] <= 13) setChannel(frame[2]);
      else if (flen >= 17 && flen <= 250 && frame[0] == 'K') { esp_now_send(BCAST, frame, flen); delay(2); }
      flen = 0; esc = false;
      continue;
    }
    if (c == 0xDB) { esc = true; continue; }
    if (esc) { c = c == 0xDC ? 0xC0 : 0xDB; esc = false; }
    if (flen < (int)sizeof(frame)) frame[flen++] = c;
  }
  while (tail != head) {
    Serial.write(0xC0);
    for (int i = 0; i < ring[tail].len; i++) {
      uint8_t c = ring[tail].d[i];
      if (c == 0xC0) { Serial.write(0xDB); Serial.write(0xDC); }
      else if (c == 0xDB) { Serial.write(0xDB); Serial.write(0xDD); }
      else Serial.write(c);
    }
    Serial.write(0xC0);
    tail = (tail + 1) % 12;
  }
}

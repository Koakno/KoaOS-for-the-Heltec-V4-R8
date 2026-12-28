// koa_net.h -- the KoaOS link on real radios: ESP-NOW, or UDP broadcast on Wi-Fi when ESP-NOW is turned off.
// The protocol is in koa_link.h. Settings live in /config/link.conf. Files arrive in /inbox, /share can be fetched.
#ifndef KOA_NET_H
#define KOA_NET_H

#define NET_CONF  "/config/link.conf"
#define NET_PORT  4210

static KoaLink netLink;
static SemaphoreHandle_t netMx = NULL;
static QueueHandle_t netRxQ = NULL;
static struct { bool boot, espnow, autoAccept; int ch; char name[LK_NAME]; } netCfg = { false, true, false, 1, "" };
static volatile bool netRun = false;
static bool netEspUp = false, netUdpUp = false;
static volatile uint32_t netHoldUntil = 0;       // leave the channel alone while Wi-Fi is scanning or joining
struct NetPkt { uint8_t len; uint8_t d[LK_MAX]; };
static const uint8_t NET_BCAST[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
static WiFiUDP netUdp;

static void netLock()   { xSemaphoreTake(netMx, portMAX_DELAY); }
static void netUnlock() { xSemaphoreGive(netMx); }
static bool netOn() { return netRun; }
void netHold(uint32_t ms) { netHoldUntil = millis() + ms; }
// NimBLE and Wi-Fi share the radio and require Wi-Fi modem sleep; call before the Bluetooth stack starts
void netBeforeBle() { if (netRun) esp_wifi_set_ps(WIFI_PS_MIN_MODEM); }

struct NetIO : LkIO {
  File rf, wf;
  void send(const uint8_t* p, int n) override {
    if (netCfg.espnow) { if (netEspUp) esp_now_send(NET_BCAST, p, n); }
    else if (netUdpUp && WiFi.status() == WL_CONNECTED) {
      netUdp.beginPacket(WiFi.broadcastIP(), NET_PORT); netUdp.write(p, n); netUdp.endPacket();
    }
  }
  bool openRead(const char* path, uint32_t* size) override {
    rf = LittleFS.open(path, "r");
    if (!rf || rf.isDirectory()) { rf = File(); return false; }
    *size = rf.size();
    return true;
  }
  int readAt(uint32_t off, uint8_t* b, int n) override { return rf && rf.seek(off) ? (int)rf.read(b, n) : -1; }
  void closeRead() override { rf = File(); }
  bool openWrite() override { LittleFS.mkdir("/inbox"); wf = LittleFS.open("/inbox/.part", "w"); return (bool)wf; }
  bool write(const uint8_t* b, int n) override { return wf && wf.write(b, n) == (size_t)n; }
  bool commit(const char* name, char* saved, int cap) override {
    if (!wf) return false;
    wf.close(); wf = File();
    char path[LK_FNAME + 16];
    snprintf(path, sizeof(path), "/inbox/%s", name);
    for (int k = 1; LittleFS.exists(path) && k < 100; k++) snprintf(path, sizeof(path), "/inbox/%d-%s", k, name);
    if (LittleFS.exists(path) || !LittleFS.rename("/inbox/.part", path)) return false;
    snprintf(saved, cap, "%s", path);
    return true;
  }
  void discard() override { if (wf) wf.close(); wf = File(); LittleFS.remove("/inbox/.part"); }
  uint32_t freeSpace() override { return LittleFS.totalBytes() - LittleFS.usedBytes(); }
  bool shareEntry(int i, char* name, int cap, uint32_t* size) override {
    File d = LittleFS.open("/share");
    if (!d || !d.isDirectory()) return false;
    int k = 0;
    for (File f = d.openNextFile(); f; f = d.openNextFile()) {
      const char* nm = strrchr(f.name(), '/'); nm = nm ? nm + 1 : f.name();
      if (f.isDirectory() || !lkSafeName(nm)) continue;
      if (k++ == i) { snprintf(name, cap, "%s", nm); *size = f.size(); return true; }
    }
    return false;
  }
  void event(const char* text) override { kprintf("[link] %s\n", text); }
};
static NetIO netIO;

static void netSave() {
  File f = LittleFS.open(NET_CONF, "w");
  if (!f) return;
  f.printf("name=%s\nboot=%d\nespnow=%d\nauto=%d\nch=%d\n", netCfg.name, netCfg.boot, netCfg.espnow, netCfg.autoAccept, netCfg.ch);
  f.close();
}
static void netLoad() {
  static bool loaded = false;
  if (loaded) return;
  loaded = true;
  uint8_t mac[6] = {};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(netCfg.name, sizeof(netCfg.name), "koa-%02x%02x", mac[4], mac[5]);
  File f = LittleFS.open(NET_CONF, "r");
  while (f && f.available()) {
    String l = f.readStringUntil('\n'); l.trim();
    int eq = l.indexOf('=');
    if (eq < 0) continue;
    String k = l.substring(0, eq), v = l.substring(eq + 1);
    if (k == "name" && v.length()) strlcpy(netCfg.name, v.c_str(), sizeof(netCfg.name));
    else if (k == "boot") netCfg.boot = v.toInt();
    else if (k == "espnow") netCfg.espnow = v.toInt();
    else if (k == "auto") netCfg.autoAccept = v.toInt();
    else if (k == "ch") netCfg.ch = constrain((int)v.toInt(), 1, 10);
  }
}
static uint32_t netId() {
  uint8_t mac[6] = {};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  uint32_t id = lkGet32(mac + 2);
  return (id == 0 || id == LK_ALL) ? 1 : id;
}

static void netRecv(const esp_now_recv_info_t*, const uint8_t* data, int len) {   // Wi-Fi task: only queue it
  if (len < 1 || len > LK_MAX || !netRxQ) return;
  NetPkt p; p.len = len; memcpy(p.d, data, len);
  xQueueSend(netRxQ, &p, 0);
}
static void netRadioDown() {
  if (netEspUp) { esp_now_deinit(); netEspUp = false; }
  if (netUdpUp) { netUdp.stop(); netUdpUp = false; }
}
static void netRadio() {        // bring the radio in line with the settings; safe to call often
  if (WiFi.getMode() == WIFI_OFF) { netRadioDown(); WiFi.mode(WIFI_STA); }
  if (netCfg.espnow && !netEspUp && esp_now_init() == ESP_OK) {
    esp_now_register_recv_cb(netRecv);
    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, NET_BCAST, 6);
    peer.ifidx = WIFI_IF_STA;
    esp_now_add_peer(&peer);
    netEspUp = true;
  }
  if (!netCfg.espnow && netEspUp) { esp_now_deinit(); netEspUp = false; }
  if (WiFi.status() == WL_CONNECTED) { if (!netUdpUp) netUdpUp = netUdp.begin(NET_PORT); }
  else {
    if (netUdpUp) { netUdp.stop(); netUdpUp = false; }
    uint8_t ch = 0; wifi_second_chan_t sec;
    if ((int32_t)(millis() - netHoldUntil) >= 0 && esp_wifi_get_channel(&ch, &sec) == ESP_OK && ch != netCfg.ch)
      esp_wifi_set_channel(netCfg.ch, WIFI_SECOND_CHAN_NONE);
  }
  bool ble = false;
#ifndef KOA_NO_BLE
  ble = bleInited;
#endif
  esp_wifi_set_ps(ble ? WIFI_PS_MIN_MODEM : WIFI_PS_NONE);      // asleep, we would miss other boards
}

static void netTask(void*) {
  uint32_t checked = 0;
  static NetPkt p;
  for (;;) {
    if (!netRun) {
      if (netEspUp || netUdpUp) { netLock(); netRadioDown(); netUnlock(); esp_wifi_set_ps(WIFI_PS_MIN_MODEM); }
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }
    bool got = xQueueReceive(netRxQ, &p, pdMS_TO_TICKS(10)) == pdTRUE;
    netLock();
    if (millis() - checked > 500) { netRadio(); checked = millis(); }
    for (int i = 0; got && i < 16; i++) { netLink.packet(p.d, p.len, millis()); got = xQueueReceive(netRxQ, &p, 0) == pdTRUE; }
    if (netUdpUp) {
      for (int i = 0; i < 8; i++) {
        int n = netUdp.parsePacket();
        if (n <= 0) break;
        uint8_t b[LK_MAX];
        if (n <= LK_MAX && netUdp.read(b, n) == n && !netCfg.espnow) netLink.packet(b, n, millis());
        netUdp.clear();
      }
    }
    netLink.tick(millis());
    netUnlock();
  }
}

static bool netStart() {
  netLoad();
  if (!netMx) netMx = xSemaphoreCreateMutex();
  if (!netRxQ) netRxQ = xQueueCreate(16, sizeof(NetPkt));
  if (!netMx || !netRxQ) return false;
  static TaskHandle_t task = NULL;
  netLock();
  netLink.begin(&netIO, netId(), netCfg.name, 0, esp_random());
  netLink.autoAccept = netCfg.autoAccept;
  netLink.ndev = 0;
  netRun = true;
  netUnlock();
  if (!task && xTaskCreatePinnedToCore(netTask, "link", 8192, NULL, 1, &task, 0) != pdPASS) { netRun = false; return false; }
  return true;
}
static void netStop() {
  if (!netRun) return;
  netLock(); netLink.cancel(); netRun = false; netUnlock();
}
static void netSetName(const char* n) {
  netLoad();
  lkText(netCfg.name, sizeof(netCfg.name), (const uint8_t*)n, strlen(n));
  for (char* c = netCfg.name; *c; c++) if (*c == ' ') *c = '-';
  netSave();
  if (netRun) { netLock(); netLink.setName(netCfg.name); netUnlock(); }
}

// ---------------- the `link` command ----------------
static int p_link(int argc, char** argv) {
  netLoad();
  const char* c = argc > 1 ? argv[1] : "status";
  const char* a = argc > 2 ? argv[2] : "";
  if (!strcmp(c, "on"))  { if (!netStart()) { pr("link: could not start\n"); return 1; } prf("link on as %s\n", netCfg.name); return 0; }
  if (!strcmp(c, "off")) { netStop(); pr("link off\n"); return 0; }
  if (!strcmp(c, "channel") && *a) { int n = atoi(a); if (n < 1 || n > 10) { pr("channel is 1 to 10\n"); return 1; } netCfg.ch = n; netSave(); return 0; }
  if (!strcmp(c, "name") && *a)    { netSetName(a); return 0; }
  if (!strcmp(c, "espnow") && *a)  { netCfg.espnow = !strcmp(a, "on"); netSave(); return 0; }
  if (!strcmp(c, "boot") && *a)    { netCfg.boot = !strcmp(a, "on"); netSave(); return 0; }
  if (!strcmp(c, "autoaccept") && *a) {
    netCfg.autoAccept = !strcmp(a, "on"); netSave();
    if (netRun) { netLock(); netLink.autoAccept = netCfg.autoAccept; netUnlock(); }
    return 0;
  }
  if (!strcmp(c, "status")) {
    prf("link:      %s\nname:      %s\ntransport: %s\nchannel:   %d%s\nautoaccept %s, start at boot %s\n",
        netRun ? "on" : "off", netCfg.name, netCfg.espnow ? "ESP-NOW" : "Wi-Fi (UDP)", netCfg.ch,
        WiFi.status() == WL_CONNECTED ? " (access point's channel is used while connected)" : "",
        netCfg.autoAccept ? "on" : "off", netCfg.boot ? "on" : "off");
    return 0;
  }
  if (!netRun) { pr("link is off (link on)\n"); return 1; }
  if (!strcmp(c, "devices")) {
    netLock();
    for (int i = 0; i < netLink.ndev; i++)
      prf("%08lx  %-15s %s\n", (unsigned long)netLink.dev[i].id, netLink.dev[i].name, netLink.dev[i].kind ? "computer" : "board");
    int n = netLink.ndev;
    netUnlock();
    if (!n) pr("nobody heard yet (same channel?)\n");
    return 0;
  }
  if (!strcmp(c, "accept") || !strcmp(c, "reject") || !strcmp(c, "cancel")) {
    netLock();
    if (c[0] == 'a') netLink.accept(); else if (c[0] == 'r') netLink.reject(); else netLink.cancel();
    netUnlock();
    return 0;
  }
  if (argc < 3) goto usage;
  {
    netLock(); uint32_t dst = netLink.lookup(a); netUnlock();
    if (!dst) { prf("link: no device '%s'\n", a); return 1; }
    if (!strcmp(c, "msg") && argc > 3) {
      char t[LK_TEXT] = "";
      for (int i = 3; i < argc; i++) { if (i > 3) strlcat(t, " ", sizeof(t)); strlcat(t, argv[i], sizeof(t)); }
      netLock(); bool ok = netLink.sendMsg(dst, t); netUnlock();
      return ok ? 0 : 1;
    }
    if (!strcmp(c, "send") && argc > 3) {
      char path[96];
      snprintf(path, sizeof(path), "%s%s", argv[3][0] == '/' ? "" : "/", argv[3]);
      netLock(); bool ok = netLink.sendFile(dst, path); netUnlock();
      if (!ok) pr("link: cannot send (no such file, a transfer is running, or 'all')\n");
      return ok ? 0 : 1;
    }
    if (!strcmp(c, "get") && argc > 3) { netLock(); netLink.get(dst, argv[3]); netUnlock(); return 0; }
    if (!strcmp(c, "ls")) {
      netLock(); netLink.list(dst); netUnlock();
      for (int i = 0; i < 100; i++) { sys_sleep(50); if (!netLink.ls.dev) break; }
      netLock();
      for (int i = 0; i < netLink.ls.n; i++) prf("%8lu  %s\n", (unsigned long)netLink.ls.e[i].size, netLink.ls.e[i].name);
      if (!netLink.ls.n) pr("nothing shared\n");
      netUnlock();
      return 0;
    }
  }
usage:
  pr("usage: link on|off|status|devices|accept|reject|cancel\n"
     "       link msg <dev|all> <text> | send <dev> <path> | ls <dev> | get <dev> <name>\n"
     "       link channel 1-10 | name <n> | espnow on|off | autoaccept on|off | boot on|off\n");
  return 1;
}
#endif
